# STM32H743 데이터시트 핵심 요약 (DS12556 Rev 4)

출처: `References/MiniSTM32H7xx-1.0/Datatsheet/STM32H743_Datasheet.pdf` (DS12556 Rev 4, 총 323페이지).

---

## 1. 칩 개요 및 패키지

| 항목 | 사양 | 비고 |
|---|---|---|
| 코어 | Arm® Cortex®-M7 32-bit RISC (DP/SP FPU, DSP, MPU) | 최대 480 MHz (Rev V) / 400 MHz (Rev Y) |
| 패키지 | **LQFP100** | 100핀 (`STM32H743VIT6`) |
| GPIO 수 | **82개** | IB(140), XB(168)와 구분 |
| 동작 전압 ($V_{DD}$) | **1.71 ~ 3.6 V** | LQFP100은 내장 PVD 사용으로 1.71 V 하한 (1.62 V는 IB/XB 전용) |
| 동작 온도 | 주변 온도 -40 ~ +85 °C / 접합 온도 -40 ~ +125 °C | |

> [!NOTE]
> `grblhal_pinmap_6axis_ko.md` 6행에 `LQFP176`으로 표기되어 있으나, 데이터시트 Table 1(p.19) 기준 `STM32H743`는 **LQFP100** 패키지입니다.

---

## 2. 메모리 구성

### 2.1 내장 Flash 및 SRAM
| 메모리 영역 | 크기 | 도메인 / 인터페이스 | 비고 |
|---|---|---|---|
| Embedded Flash | **128 KB** | AXI | 섹터 1개(128 KB), 외부 QSPI 부트 병행 가능 |
| AXI-SRAM | **512 KB** | D1 도메인 (AXI) | 64-bit, ECC 지원 (8-bit/64-bit) |
| SRAM1 | **128 KB** | D2 도메인 | 32-bit, ECC 지원 |
| SRAM2 | **128 KB** | D2 도메인 | 32-bit, ECC 지원 |
| SRAM3 | **32 KB** | D2 도메인 | 32-bit, ECC 지원 |
| SRAM4 | **64 KB** | D3 도메인 | 32-bit, ECC 지원 |
| ITCM-RAM | **64 KB** | CPU ITCM 64-bit | 0-wait state, 실시간 명령어 실행 |
| DTCM-RAM | **128 KB** | CPU DTCM (2×64 KB, 2×32-bit) | 0-wait state, ISR/스택/힙용 |
| Backup SRAM | **4 KB** | VBAT / Standby 유지 | |

### 2.2 부트 모드 (Section 3.4, p.24)
- 부팅 시 `BOOT` 핀 및 `BOOT_ADDx` 옵션 바이트를 통해 `0x0000 0000 ~ 0x3FFF FFFF` 범위의 임의 주소로 부팅 가능:
  - 내장 Flash 주소 공간
  - 모든 RAM 공간 (ITCM, DTCM, SRAM)
  - System memory 부트로더 (ISP)

---

## 3. 내장 주변장치 (Table 1, p.18–19)

| 분류 | 주변장치 | 수량 / 지원 여부 |
|---|---|---|
| **타이머** | High-resolution timer (`HRTIM1`) | 1 |
| | Advanced-control PWM (`TIM1`, `TIM8`) | 2 |
| | General-purpose (`TIMx`) | 10 |
| | Basic (`TIM6`, `TIM7`) | 2 |
| | Low-power (`LPTIM1`~`LPTIM5`) | 5 |
| **통신** | SPI / I2S | 6 / 3 (Half-duplex) |
| | I2C | 4 |
| | USART / UART / LPUART | 4 / 4 / 1 |
| | FDCAN / TT-FDCAN | 1 / 1 |
| | SDMMC | 2 |
| | USB OTG_FS / OTG_HS | 지원 / 지원 (ULPI) |
| | Ethernet MAC | 지원 |
| | SAI / SPDIFRX / SWPMI / MDIO | 4 / 4 inputs / 지원 / 지원 |
| **메모리/영상** | Quad-SPI (`QUADSPI`) | 지원 |
| | FMC | 지원 |
| | DCMI (카메라) / LCD-TFT / JPEG / DMA2D | 모두 지원 |
| **아날로그/보안** | 16-bit ADC | 3개 (최대 36채널) |
| | 12-bit DAC | 2채널 |
| | Comparator / OPAMP | 2 / 2 |
| | DFSDM / RNG / Crypto | 지원 / 지원 / 지원 |

---

## 4. 데이터시트 주요 섹션 인덱스 (참조용)

- **Section 2 Description / Table 1** (p.17–19): 패키지별 주변장치 수량 및 동작 조건
- **Section 3 Functional overview** (p.22–51): 메모리, 부트, 전원, 클록, 타이머, 통신 블록 상세
- **Section 5 Pin descriptions** (p.53–90): LQFP100 핀 배치도, 핀별 I/O 구조(FT/TT 등), Alternate Function(AF0~AF15) 매핑표
- **Section 6 Electrical characteristics (rev Y)** (p.91–196): 절대 최대 정격, I/O 포트 특성(p.126–132), QSPI/ADC/타이머/통신 타이밍
- **Section 7 Electrical characteristics (rev V)** (p.197–308): Rev V 실리콘 기준 전기적 특성
- **Section 8.1 LQFP100 package information** (p.309–312): LQFP100 외형 치수 및 풋프린트
