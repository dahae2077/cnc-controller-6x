# STM32H743 칩 레퍼런스 (에이전트용)

> **범위**: **STM32H743VIT6** MCU 자체의 아키텍처, 전원·클록 설정, 메모리 맵, D-Cache 및 DMA 일관성 규칙.
> **관련 문서**: [STM32H743 데이터시트 요약](./STM32H743_datasheet_ko.md) · [WeAct STM32H743 보드 레퍼런스](./WeAct_STM32H743_board_reference_ko.md)

---

## 1. 칩 개요 및 전원·클록

### 1.1 코어 및 실리콘 리비전 (`STM32H743VIT6`)
- **코어**: Arm Cortex-M7 (DP/SP FPU, DSP, MPU, I-Cache 16 KB, D-Cache 16 KB)
- **패키지**: **LQFP100** (82 GPIO)
- **최대 클록**:
  - **Rev V**: **480 MHz** (VOS0 오버드라이브 필요, `SYSCFG->PWRCR` ODEN=1)
  - **Rev Y**: **400 MHz** (VOS1)
  - *확인 방법*: `DBGMCU->IDCODE`의 `REV_ID` (`0x2003` = Rev V, `0x1003` = Rev Y).
- **전원 구성**:
  - STM32H743VI(LQFP100)는 SMPS 미지원 패키지이므로 `PWR_SUPPLY`는 반드시 **`PWR_LDO_SUPPLY`**로 설정.
  - I/O 내압: `FT` 핀은 5 V 톨러런트, 아날로그 `TT` 핀은 3.3 V 이하.

### 1.2 권장 PLL1 설정 (25 MHz HSE → 480 MHz SYSCLK, Rev V 기준)
- `PLLM = 5` (VCO 입력 = 5 MHz)
- `PLLN = 192` (VCO 출력 = 960 MHz)
- `PLLP = 2` (SYSCLK = **480 MHz**)
- `PLLQ = 4` (240 MHz, SPI/FDCAN 등) / `PLLR = 2`
- AHB 분주 `/2` → HCLK = **240 MHz**, APB1/2/3/4 분주 `/2` → PCLK = **120 MHz**
- Flash Wait States: `FLASH_LATENCY_4` (VOS0, 240 MHz AXI 기준)
- **USB 클록**: `HSI48` (내부 48 MHz RC) 또는 `PLL3Q` (48 MHz) 사용.

---

## 2. 메모리 맵 · 캐시(D-Cache) · DMA 규칙

STM32H743은 도메인(D1/D2/D3)과 버스 매트릭스가 분리되어 있어 **링커 스크립트와 DMA 버퍼 배치**가 매우 중요합니다.

### 2.1 내장 메모리 영역
| 영역 | 시작 주소 | 크기 | 도메인 | 용도 및 특징 |
|---|---|---|---|---|
| **ITCM-RAM** | `0x0000 0000` | 64 KB | CPU | 0-wait 명령어 실행 (실시간 ISR, 고속 루프) |
| **Internal Flash** | `0x0800 0000` | 2 MB (또는 128 KB*) | D1 (AXI) | Bank 1 + Bank 2 (섹터당 128 KB) |
| **DTCM-RAM** | `0x2000 0000` | 128 KB | CPU | 0-wait 데이터/스택/힙. **주의: 일반 DMA1/DMA2 접근 불가!** |
| **AXI-SRAM** | `0x2400 0000` | 512 KB | D1 | 메인 RAM, DMA1/DMA2/MDMA/SDMMC1/LTDC 접근 가능 |
| **SRAM1** | `0x3000 0000` | 128 KB | D2 | D2 주변장치(USB, SPI1~3, USART, ADC1/2, ETH) DMA 버퍼 최적 |
| **SRAM2** | `0x3002 0000` | 128 KB | D2 | D2 주변장치 DMA 버퍼 |
| **SRAM3** | `0x3004 0000` | 32 KB | D2 | USB/ETH 디스크립터 등 |
| **SRAM4** | `0x3800 0000` | 64 KB | D3 | **BDMA** 전용 접근 가능 영역 (LPUART, SPI6, I2C4, ADC3) |
| **Backup SRAM** | `0x3880 0000` | 4 KB | D3 | VBAT 유지 |
| **QSPI Memory-Mapped** | `0x9000 0000` | 최대 256 MB | D1 | QSPI XIP(Execute-In-Place) 매핑 주소 |

> \* `STM32H743VIT6`는 2 MB Flash (일부 리비전/문서 표기 주의).

### 2.2 D-Cache 및 DMA 일관성 규칙 (필수)
Cortex-M7에서 `SCB_EnableDCache()`를 켠 상태라면 다음 중 하나를 반드시 적용해야 DMA 데이터 깨짐을 방지할 수 있습니다:
1. **MPU로 DMA 버퍼 영역을 Non-Cacheable(또는 Write-Through)로 설정** (예: SRAM1/2/3 또는 AXI-SRAM 일부 섹션).
2. 또는 DMA 전송 전 `SCB_CleanDCache_by_Addr()` (TX), DMA 수신 후 `SCB_InvalidateDCache_by_Addr()` (RX) 호출 (주소와 크기는 **32-byte 정렬** 필수).
3. **DTCM(`0x2000 0000`)에 DMA 버퍼를 두지 말 것**: DMA1/DMA2는 DTCM에 접근할 수 없습니다 (MDMA만 가능).
