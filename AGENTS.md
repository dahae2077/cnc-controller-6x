# AGENTS.md

이 문서는 `GrblHAL Board Project` 작업 시 에이전트가 자동으로 참고해야 할 프로젝트 규칙과 컨벤션입니다.

- **프로젝트 성격**: 산업용 CNC 컨트롤러 개발 프로젝트
- **전용 제어 프로그램**: `C:\Work\GrblHAL Pilot`에서 함께 개발 중

## 1. 프로젝트 구조 및 단일 저장소 원칙
- **프로젝트 루트(`.`)를 단일 Git 저장소로 관리한다.** (`src/`, `simulator/`, `docs/`, `tools/`, `flash.ps1` 모두 루트 `.git` 하나에서 추적한다.)
- **`src/`** (컨트롤러 펌웨어):
  - `src/grbl/`: GrblHAL 코어 (코어, 모션, G-code, HAL, 통신, 스트림, 주변장치, 유틸리티)
  - `src/bsp/`: STM32H7xx MCU/보드 드라이버 및 핀맵
  - `src/middleware/`: 외부 미들웨어 (예: `littlefs`)
  - `src/plugins/`: 확장 플러그인 구현체 (`src/grbl/plugins/`는 코어 측 인터페이스·초기화·템플릿)
- **`simulator/`** (PC 검증 환경): 펌웨어 빌드(`src/`)와 분리 유지하며, `simulator/CMakeLists.txt`에서 `../src/grbl`을 직접 참조한다.
- **문서/라이선스 통합**: `src/COPYING`과 `src/README.md`를 단일 기준으로 관리하며, 하위 폴더에 중복 `COPYING`이나 장황한 `README.md`를 두지 않는다.

## 2. GrblHAL 아키텍처 규칙
- 코어(`src/grbl/`)는 `hal` 구조체를 통해 하드웨어와 분리되어 있다. 보드/핀 종속 코드는 `src/bsp/`에, 확장 기능은 `src/plugins/`에 작성한다.
- 쿨런트·스핀들 등 주변장치(`src/grbl/peripherals/`)는 단순 I/O가 아니라 **모션 버퍼 동기화, 켜짐 지연(`on_delay`), 상태 복구, 실시간 리포트**와 연동되므로 코어 프로토콜 흐름을 깨지 않도록 주의한다.

## 3. 빌드 및 검증
- **펌웨어 빌드**: `src/platformio.ini` 또는 STM32CubeIDE 설정을 사용한다. 기본 타깃 환경은 `weact_mini_h743_6axis`.
- **빌드/플래시 스크립트**: 프로젝트 루트의 `.\flash.ps1`을 사용한다 (`-BuildOnly`, `-FlashOnly`, `-Env <name>`, `-Speed <kHz>` 지원).
  - 이 PC의 PlatformIO는 `PATH`가 아니라 `C:\Python315\python.exe -m platformio`로 설치되어 있다.
  - 피코프로브(CMSIS-DAP v2, `VID:PID=0x2e8a:0x000c`) 플래시는 `src/platformio.ini`의 `upload_protocol = stlink`를 수정하지 않고 `%USERPROFILE%\.platformio\packages\tool-openocd\bin\openocd.exe`로 직접 수행한다.
- **PC 검증**: G-code 파싱·플래너·상태 머신 검증 시 `simulator/` 및 Check Mode(`$C`)를 활용한다.
- **실보드 통신 기본 채널**: G-code 기반 테스트는 **이더넷(Telnet, `tools/scan_grblhal.py`로 IP 탐색)**을 기본으로 사용한다. 펌웨어 자체 진단은 시리얼/SWD를 허용한다.

## 4. 작업 및 응답 스타일 (바이브코딩 환경 / 독자 개발 노선)
- 이 프로젝트는 **AI 에이전트 기반 바이브코딩 환경**이며, 업스트림(`grblHAL/core`) 동기화가 필요 없는 **독자 개발 포크**이다.
- 에이전트가 컨텍스트를 잃지 않고 안전하게 수정할 수 있도록, 대형 코어 파일은 책임 단위로 자유롭게 분할·리팩터링할 수 있다.
- 대형 코어 파일 분할 시 `simulator/tests/unit/`(`ctest`)에 추출 모듈의 단위 유닛테스트를 함께 추가하고, 변경 전후로 `simulator/tests/run_tests.py` 시나리오 테스트 및 `platformio.ini` 빌드로 회귀 여부를 반드시 검증한다.
- **자동 커밋 / 수동 푸시**: 작업 단위별로 검증이 끝나면 별도 요청 없이 로컬에 자동으로 커밋한다. 단, 원격 저장소(`https://github.com/dahae2077/cnc-controller-6x.git`, **public**)로의 `git push`는 **사용자가 명시적으로 지시할 때만** 수행한다.
- 한국어로 간결하고 핵심 위주로 응답하며, 불필요하게 장황한 설명이나 문서화를 피한다.
