# cnc-controller-6x

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![MCU](https://img.shields.io/badge/MCU-STM32H743VI-03234B.svg)](https://www.st.com/en/microcontrollers-microprocessors/stm32h743vi.html)
[![Axes](https://img.shields.io/badge/Axes-6--Axis-orange.svg)](#하드웨어-사양-요약)
[![Based on grblHAL](https://img.shields.io/badge/Based%20on-grblHAL-2ea44f.svg)](https://github.com/grblHAL/core)
[![Control Panel](https://img.shields.io/badge/Control%20Panel-cnc--control--panel-555555.svg)](https://github.com/dahae2077/cnc-control-panel)

> **Built on [grblHAL](https://github.com/grblHAL/core)**
>
> This project is proudly based on **grblHAL**, created and maintained by **Terje Io**, and inherits the foundational legacy of **Grbl** by **Sungeun K. Jeon** (Gnea Research LLC), **Simen Svale Skogsrud**, and **Jens Geisler**. We deeply respect and appreciate the tremendous engineering effort, dedication, and open-source spirit of the original authors and the grblHAL/Grbl community whose work made this project possible.
>
> While this repository operates as an independent fork that intentionally diverges from upstream to implement custom, non-standard features for a dedicated hardware platform, all original copyright notices are preserved and the project remains licensed under the **GNU General Public License v3.0 (GPL-3.0)**.
>
> grblHAL을 만든 **Terje Io**와 Grbl 원저작자(**Sungeun K. Jeon**, **Simen Svale Skogsrud**, **Jens Geisler**)분들 덕분에 이 프로젝트를 시작할 수 있었습니다. 고생해서 만든 좋은 오픈소스 잘 쓰고 있습니다. 감사합니다.
>
> 전용 하드웨어 때문에 업스트림과는 따로 가고 있지만, 원저작자 표기는 유지하며 **GPL-3.0**으로 공개합니다.

---

## 프로젝트 개요

`cnc-controller-6x`는 **STM32H7xx (STM32H743VI)** 기반의 **산업용 6축 CNC 컨트롤러 펌웨어** 프로젝트입니다.

grblHAL을 기반으로 출발했지만 업스트림과의 호환성 유지보다 **실사용에 필요한 비표준 확장 기능 추가**를 우선하며, 범용 멀티보드 지원이 아닌 **단일 사양(고정 핀맵, 모듈 구성 등)의 단일 컨트롤러 완성품**을 개발하는 것을 목표로 합니다.

- **연동 제어 프로그램**: [dahae2077/cnc-control-panel](https://github.com/dahae2077/cnc-control-panel.git) (ioSender 기반)

## 주요 구성

- **타깃 MCU/보드**: STM32H743VI (`weact_mini_h743_6axis`)
- **6축 모션 제어**: 산업용 6축 CNC 구동을 위한 고정 핀맵 및 보드 드라이버 (`src/bsp/`)
- **통신**: 이더넷(Telnet) 기본 통신 및 UDP 보드 탐색 (`tools/scan_grblhal.py`)
- **OTA 업데이트**: Dual-bank Fail-safe OTA 및 부트로더 지원
- **PC 검증 환경**: 펌웨어와 분리된 시뮬레이터, 단위 테스트 및 시나리오 테스트 (`simulator/`)

## 하드웨어 사양 요약

단일 확정 핀맵(`총 88핀`: 확정 기능 `42핀`, 공백/예비 `12핀`, 온보드 점유/예약 `22핀`, 전원/리셋 `12핀`) 기준 사양입니다. 상세 배치는 [전면 핀맵 문서](docs/hardware/grblhal_pinmap_6axis_front_ko.md)를 참고하세요.

| 항목 | 사양 |
| :--- | :--- |
| **코어보드 / MCU** | WeAct Studio MiniSTM32H7xx V1.0 (`STM32H743VIT6`, LQFP100, 2MB Flash, 1MB RAM, 25MHz HSE) |
| **축 구성** | 6축 (`X`, `Y`, `Z`, `A`, `B`, `C`) `STEP/DIR` 출력 (`12핀`, 차동 라인드라이버 연동 기준) |
| **서보 엔코더 Z상** | 6채널 (`A0`~`A3`, `A6`~`A7`, `FT` 5V 내성, 전용 `EXTI` + `TIM2/13/14` 입력 캡처 겸용) |
| **절연 입력** | `8핀` (PC817 포토커플러, Active-LOW): 리미트 `6` + 비상정지/리셋 `1` + 프로브 `1` |
| **릴레이 출력** | `4채널`: 스핀들 ON/OFF, 스핀들 정/역, 쿨런트(Flood+Mist 통합), 보조 릴레이 |
| **이더넷** | `W5500` (`SPI4` + 전용 `EXTI10`, 총 `6핀`) — Telnet 기본 통신 및 UDP 탐색 |
| **RS-485** | `2채널`: 스핀들 VFD Modbus RTU (`USART1`) / 분리형 MPG (`UART7` 하드웨어 자동 `DE` 제어) |
| **전원 설계** | 캐리어 `5V` → 쇼트키 다이오드 경유 → 코어보드 `5V` 입력 (`3V3` 역공급 금지, USB-C 동시 연결 가능) |
| **온보드/예비** | USB-C CDC, SWD `4핀`, MicroSD (`SDMMC1`), 8MB QSPI Flash (`W25Q64`) |

## 비표준 기능 및 로드맵

- [x] **Dual-bank Fail-safe OTA 및 부트로더**: 이더넷 기반 안전한 펌웨어 업데이트 및 자동 롤백 구조
- [x] **UDP 자동 보드 탐색**: 제어 프로그램(`cnc-control-panel`) 연동용 네트워크 탐색 프로토콜
- [ ] **6축 서보 Z상 고정밀 원점 복귀**: 타이머 입력 캡처(`TIM2/13/14`) 및 전용 인터럽트 기반 래치
- [ ] **분리형 MPG RS-485 제어**: `UART7` 하드웨어 자동 방향 전환 기반 전용 프로토콜
- [ ] **스핀들 VFD Modbus RTU 통합**: 단일 사양 기준 VFD 파라미터/상태 제어
- [ ] **제어 프로그램 전용 확장 명령**: `cnc-control-panel` 맞춤형 상태 리포트 및 제어 기능

> 컨트롤러 완성품 사진은 하드웨어 조립 완료 후 추가 예정입니다.

## 저장소 구조

```text
.
├── src/                # 컨트롤러 펌웨어 (PlatformIO)
│   ├── grbl/           # GrblHAL 코어 (코어, 모션, G-code, HAL, 통신, 주변장치 등)
│   ├── bsp/            # STM32H7xx MCU/보드 드라이버 및 핀맵
│   ├── middleware/     # 외부 미들웨어 (littlefs 등)
│   └── plugins/        # 확장 플러그인 구현체
├── simulator/          # PC 시뮬레이터 및 단위/시나리오 테스트
├── tools/              # 보드 탐색 등 보조 스크립트
├── docs/               # 하드웨어 핀맵 및 펌웨어 설계 문서
├── flash.ps1           # Windows 빌드/플래시 스크립트
├── LICENSE             # GNU GPL v3.0 라이선스 전문
└── README.md
```

## 빌드, 플래시 및 검증

### 펌웨어 빌드 및 플래시 (Windows)

기본 타깃 환경은 `weact_mini_h743_6axis`이며, 저장소 루트의 `flash.ps1`을 사용합니다.

```powershell
# 빌드만 수행
.\flash.ps1 -BuildOnly

# 플래시만 수행
.\flash.ps1 -FlashOnly

# 환경/속도 지정
.\flash.ps1 -Env weact_mini_h743_6axis -Speed 4000
```

또는 `src/` 디렉터리에서 PlatformIO(`pio` 또는 `python -m platformio`)로 직접 빌드할 수 있습니다.

### PC 시뮬레이터 테스트

```powershell
# 단위 테스트 (ctest)
ctest --test-dir simulator/build --output-on-failure

# 시나리오 테스트
python simulator/tests/run_tests.py
```

### 보드 IP 탐색

```powershell
python tools/scan_grblhal.py
```

## 문서

- 하드웨어 핀맵:
  - [grblhal_pinmap_6axis_front_ko.md](docs/hardware/grblhal_pinmap_6axis_front_ko.md)
  - [grblhal_pinmap_6axis_bottom_ko.md](docs/hardware/grblhal_pinmap_6axis_bottom_ko.md)
- 펌웨어 설계:
  - [firmware-ota-update-design.md](docs/firmware/firmware-ota-update-design.md)
  - [ota_protocol_spec.md](docs/firmware/ota_protocol_spec.md)
  - [udp_discovery_spec.md](docs/firmware/udp_discovery_spec.md)

## 기여자 (Contributors)

- **[@dahae2077](https://github.com/dahae2077)** — Project Maintainer & Developer

### 원저작자 감사 (Upstream Credits)

- **Terje Io** — grblHAL 코어 및 STM32H7xx 드라이버 원저작자
- **Sungeun K. Jeon (Gnea Research LLC)**, **Simen Svale Skogsrud**, **Jens Geisler** — Grbl 원저작자

## 라이선스

이 프로젝트는 **GNU General Public License v3.0 (GPL-3.0)**에 따라 배포됩니다.

- 라이선스 전문: [LICENSE](LICENSE)
- 원저작자 및 서드파티 저작권 고지: [src/COPYING](src/COPYING)
- 서드파티 미들웨어(예: `littlefs`)는 각 디렉터리의 개별 라이선스를 따릅니다.
