# cnc-controller-6x

> **Built on [grblHAL](https://github.com/grblHAL/core)**
>
> This project is proudly based on **grblHAL**, created and maintained by **Terje Io**, and inherits the foundational legacy of **Grbl** by **Sungeun K. Jeon** (Gnea Research LLC), **Simen Svale Skogsrud**, and **Jens Geisler**. We deeply respect and appreciate the tremendous engineering effort, dedication, and open-source spirit of the original authors and the grblHAL/Grbl community whose work made this project possible.
>
> While this repository operates as an independent fork that intentionally diverges from upstream to implement custom, non-standard features for a dedicated hardware platform, all original copyright notices are preserved and the project remains licensed under the **GNU General Public License v3.0 (GPL-3.0)**.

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
