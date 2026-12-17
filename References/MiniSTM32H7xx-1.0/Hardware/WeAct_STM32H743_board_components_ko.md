# WeAct STM32H743 보드 부품·데이터시트 종합 정리

출처: `References/MiniSTM32H7xx-1.0/Datatsheet/` 폴더 내 데이터시트 종합.

---

## 1. 메인 MCU
| 부품명 | 제조사 | 주요 사양 | 데이터시트 |
|---|---|---|---|
| **STM32H743VIT6** | STMicroelectronics | Arm Cortex-M7 (최대 480 MHz), **LQFP100**, 82 GPIO, 2 MB Flash, ~1 MB SRAM (AXI 512 KB + SRAM1~4 352 KB + ITCM 64 KB + DTCM 128 KB + Backup 4 KB), $V_{DD}$ 1.71 ~ 3.6 V | ST 공식 `STM32H743VI` 데이터시트 |

> 상세 사양은 [STM32H743_datasheet_ko.md](./STM32H743_datasheet_ko.md) 참조.

---

## 2. 외장 플래시 메모리 (SPI / QSPI)
| 부품명 | 용량 | 인터페이스 | 동작 전압 | 데이터시트 |
|---|---|---|---|---|
| **W25Q64JV-DTR** | 64 Mbit (8 MB) | Dual/Quad SPI, QPI, DTR | 3 V | `w25q64jv_dtr revj 03272018 plus.pdf` |
| **W25Q128JV-DTR** | 128 Mbit (16 MB) | Dual/Quad SPI, QPI, DTR | 3 V | `w25q128jv_dtr revc 03272018 plus.pdf` |

- 보드 리비전/구성에 따라 SPI 플래시 및 QSPI 부트/저장용 플래시로 사용됩니다.

---

## 3. 전원부 (DC-DC 강압 컨버터)
| 부품명 | 제조사 | 주요 사양 | 데이터시트 |
|---|---|---|---|
| **SY8088AAC** | Silergy | 1.5 MHz, 최대 1 A 동기식 스텝다운(Step-Down) 레귤레이터 | `SY8088AAC.PDF` (Rev 0.1) |
| **TLV62569DBVR** | Texas Instruments | $V_{IN}$ 2.5 ~ 5.5 V, 최대 2 A 고효율 스텝다운 컨버터 | `TLV62569DBVR.PDF` |
| **XT3410AFMR-G** | — | PWM/PFM 자동 전환 제어 DC-DC 강압 컨버터 (내장 파워 MOSFET) | `XT3410AFMR-G.PDF` (Rev 1.1) |

---

## 4. 통신 트랜시버 및 보호 소자
| 부품명 | 용도 | 주요 사양 | 데이터시트 |
|---|---|---|---|
| **MKESD0402MS05** | ESD 보호 다이오드 | 0402 패키지 1채널 양방향, 초저정전용량 0.05 pF(typ.), 누설전류 < 10 nA, 응답 < 1 ns | `MKESD0402MS05.PDF` (Rev 0.1) |

---

## 5. 디스플레이 및 카메라 모듈 (확장 커넥터 대응)
| 부품명 | 분류 | 주요 사양 | 데이터시트 |
|---|---|---|---|
| **ST7735S** | TFT LCD 드라이버 | 132RGB × 162 dot, 262K 컬러, 프레임 메모리 내장 단일 칩 컨트롤러 | `ST7735S_V1.5_20150303.pdf` (V1.5) |

---

## 6. ST 공식 기술 문서 (레퍼런스 폴더 내)
- **RM0433** (`RM0433_STM32H7x3和STM32H750单片机参考手册.pdf`): 레지스터·주변장치 레퍼런스 매뉴얼
- **PM0253** (`PM0253_STM32F7和 STM32H7单片机编程手册.pdf`): Cortex-M7 코어 프로그래밍 매뉴얼
- **DM00287603** (`DM00287603_ZHV2.pdf`): ST 애플리케이션 노트
