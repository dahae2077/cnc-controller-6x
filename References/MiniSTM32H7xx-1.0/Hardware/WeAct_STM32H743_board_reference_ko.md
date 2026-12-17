# WeAct STM32H743 보드 레퍼런스 (에이전트용)

> **범위**: **WeAct STM32H743 (MiniSTM32H743)** 보드 자체의 하드웨어 구성, 온보드 주변장치, 핀 연결, 전원·부팅·플래싱 정보.
> **관련 문서**: [핀맵 요약](./WeAct_STM32H743_board_pinout_ko.md) · [부품 목록](./WeAct_STM32H743_board_components_ko.md) · [STM32H743 칩 레퍼런스](./STM32H743_chip_reference_ko.md)

---

## 1. 보드 전원 및 클록 소스

- **전원 입력**: USB-C (`J1`, 5 V) 또는 헤더 `5V` 핀 → 온보드 DC-DC(`TLV62569` / `SY8088`, 최대 1~2 A)로 `3V3` 생성.
- **I/O 전압**: 3.3 V.
- **온보드 클록 크리스탈** (헤더 미인출):
  - **HSE**: `PH0` (OSC_IN), `PH1` (OSC_OUT) — **25 MHz**
  - **LSE**: `PC14` (OSC32_IN), `PC15` (OSC32_OUT) — **32.768 kHz**

---

## 2. 온보드 기본 입출력 · 디버그 · USB

| 장치 | 핀 | 극성 / 사양 | 비고 |
|---|---|---|---|
| **사용자 LED** | `PE3` | **Active High** (High = ON) | 파란색 LED |
| **사용자 버튼 (`K1`)** | `PC13` | **Active High** (눌림 = High) | 내부 풀다운(`GPIO_PULLDOWN`) 권장 |
| **BOOT0 (`SW1`)** | `BOOT0` | 10 kΩ 풀다운 실장 | 누른 채 리셋 시 USB DFU 진입 |
| **리셋 (`SW3`)** | `NRST` | Active Low | 헤더에도 인출됨 |
| **SWD (`P3`)** | `PA13`(SWDIO), `PA14`(SWCLK) | 22 Ω 직렬 저항 | `3V3`, `GND` 포함 4핀 |
| **USB-C (`J1`)** | `PA11`(DM), `PA12`(DP) | `USB_OTG_FS` | VBUS 센싱 핀 미연결 → `vbus_sensing_enable = DISABLE` 설정 권장 |

---

## 3. 온보드 메모리 및 확장 주변장치

### 3.1 QSPI Flash (`U7`: W25Q64JV / W25Q128JV)
- **핀맵 (`QUADSPI`)**:
  - `PB2`: `CLK` | `PB6`: `BK1_NCS`
  - `PD11`: `BK1_IO0` | `PD12`: `BK1_IO1` | `PE2`: `BK1_IO2` | `PD13`: `BK1_IO3`
- **용량**: W25Q64JV = **8 MB** (64 Mbit, JEDEC ID `0xEF4017` / `0xEF7017`), W25Q128JV = **16 MB** (128 Mbit, `0xEF4018` / `0xEF7018`)
- **구조**: Page 256 B / Sector 4 KB / Block 32 KB·64 KB
- **주요 명령어**:
  - `0x9F`: Read JEDEC ID
  - `0x06`: Write Enable (쓰기/삭제 전 필수)
  - `0x05` / `0x35` / `0x15`: Read Status Register 1 / 2 / 3 (SR2 bit 1 = `QE` Quad Enable)
  - `0x02`: Page Program (최대 256 B) / `0x32`: Quad Input Page Program
  - `0x20`: Sector Erase (4 KB) / `0xD8`: Block Erase (64 KB) / `0xC7`: Chip Erase
  - `0xEB`: Fast Read Quad I/O (Memory-Mapped 모드 `0x9000 0000` 매핑 시 사용, Dummy 6 cycles)

### 3.2 SPI Flash (`U8`: W25Q64JV / W25Q128JV)
- **핀맵**: `PB3` (`SCK`), `PB4` (`MISO`), `PD7` (`MOSI`), `PD6` (`CS`, 솔더 브릿지 `SB3` 연결)
- **참고**: `PB3`/`PB4`/`PD7`은 `SPI1` 또는 `SPI3`에 매핑 가능 (`PD7`은 `SPI1_MOSI` AF5).

### 3.3 MicroSD 슬롯 (`U6`: SDMMC1)
- **핀맵 (`SDMMC1`, 4-bit)**:
  - `PC8`(D0), `PC9`(D1), `PC10`(D2), `PC11`(D3), `PC12`(CK), `PD2`(CMD)
  - `PD4`: 카드 감지 스위치 (`SW`, 솔더 브릿지 `SB2`)
- **참고**: `SDMMC1`은 내장 **IDMA**를 사용하므로 별도 DMA1/2 채널 설정이 필요 없으며, `AXI-SRAM`(`0x2400 0000`)과 직접 통신합니다.

### 3.4 0.96" TFT LCD (`J3`: ST7735S)
- **핀맵 (`SPI4`)**:
  - `PE12`: `SPI4_SCK` | `PE14`: `SPI4_MOSI`
  - `PE11`: `CS` (GPIO Output) | `PE13`: `DC`/`RS` (GPIO Output, Low=명령, High=데이터)
  - `PE10`: `LED` 백라이트 (GPIO Output 또는 `TIM1_CH2N` PWM)
  - `NRST`: 리셋 공유
- **패널 특성 (0.96" 160×80 IPS 기준)**:
  - 컨트롤러: `ST7735S` (내부 프레임 버퍼 132×162)
  - 오프셋: 보통 X=1 (또는 26), Y=26 (또는 1) 오프셋 및 `MADCTL`(0x36) BGR 비트 설정 필요 (패널 배치에 따라 상이).

### 3.5 I2C 및 카메라 (`J2`: DCMI)
- **I2C1**: `PB8` (`SCL`), `PB9` (`SDA`) — 보드에 **4.7 kΩ 풀업 저항** 기본 실장.
- **DCMI**: 카메라 모듈 미사용 시 해당 핀들(`PC6`, `PC7`, `PE0`, `PE1`, `PE4`, `PE5`, `PE6`, `PD3`, `PB7`, `PA4`, `PA6`, `PA8`)은 일반 GPIO/주변장치로 자유롭게 사용 가능.

---

## 4. 부팅 및 펌웨어 플래싱

1. **USB DFU 부트로더**:
   - `BOOT0`(`SW1`) 버튼을 누른 상태로 `NRST`(`SW3`)를 누르거나 USB-C 케이블 연결.
   - `STM32CubeProgrammer` 또는 `dfu-util`로 내장 Flash(`0x0800 0000`)에 직접 업로드 가능.
2. **SWD 디버거 (ST-Link / J-Link / CMSIS-DAP)**:
   - 상단 `P3` 헤더(`3V3`, `SWDIO`, `SWCLK`, `GND`) 연결.
   - 주의: SWD 핀(`PA13`, `PA14`)을 코드에서 일반 GPIO로 재설정하지 않도록 주의.

---

## 5. 산업용 어플리케이션 개발 시 고려사항

- **전원 및 절연**:
  - 보드 헤더 핀은 **3.3 V 비절연 I/O**이며 ESD 보호 소자(`MKESD0402MS05`)는 USB-C 라인에만 실장되어 있습니다. 산업용 24 V 입력/릴레이/모터 드라이버 연동 시 외부 **포토커플러·디지털 아이솔레이터·TVS 다이오드**를 반드시 구성하세요.
  - 온보드 DC-DC(`TLV62569` / `SY8088`)는 최대 1~2 A 한계이므로 외부 부하(릴레이, 센서 등)는 별도 전원으로 분리하는 것이 안전합니다.
- **산업용 통신**:
  - **RS-485 / Modbus**: STM32H743의 `USART` 하드웨어 `DE`(Driver Enable) 모드를 활용하면 방향 전환 타이밍 오차를 줄일 수 있습니다(외부 RS-485 트랜시버 필요).
  - **CAN / CAN-FD**: 내장 `FDCAN1`/`FDCAN2` 지원(외부 CAN 트랜시버 필요).
  - **이더넷**: WeAct H743 보드에는 Ethernet PHY/RJ45가 미실장되어 있으므로, 필요 시 RMII/MII 외장 PHY 모듈 또는 SPI 이더넷 모듈을 사용해야 합니다.
- **신뢰성 및 안전 펌웨어 기능**:
  - **워치독(IWDG / WWDG)**: 통신 두절·무한 루프 복구용으로 활성화 권장.
  - **전원 감시(BOR / PVD)**: 전압 강하 시 안전 정지 및 상태 저장.
  - **데이터 보존**: `VBAT` 핀에 배터리/슈퍼캡 연결 시 **Backup SRAM (4 KB)** 및 RTC 유지 가능.
  - **하드웨어 브레이크/데드타임**: 모터·인버터 제어 시 `TIM1`/`TIM8`의 `BKIN`(하드웨어 비상정지) 및 상보 PWM 데드타임 기능을 적극 활용하세요.
