# AGENTS.md

이 문서는 `cnc-controller-6x` (GrblHAL 기반 산업용 6축 CNC 컨트롤러) 저장소에서 작업하는 AI 에이전트와 개발자가 공통으로 따라야 할 규칙과 컨벤션입니다.

- **프로젝트 성격**: 산업용 6축 CNC 컨트롤러 펌웨어 (독자 개발 포크, public 저장소)
- **원격 저장소**: `https://github.com/dahae2077/cnc-controller-6x.git` (**public**)
- **연동 제어 프로그램**: `https://github.com/dahae2077/cnc-control-panel.git` (ioSender 기반)

## 0. 최우선 원칙: 산업용 안전 (Fail-safe First)
모든 기능 설계·수정·리팩터링 시 **안전(기계 파손 및 인명 사고 방지)을 1순위로 둔다.**
- **통신 단절/프리징 시 즉시 정지**: 연결 해제(`stream_disconnect`), 링크 다운, TCP Keepalive 타임아웃, `STATE_JOG` 중 RX 데드맨 워치독 만료 시 활성 조그 및 대기 모션을 즉시 취소한다.
- **업스트림 기본값을 맹신하지 않음**: GrblHAL 기본값은 취미용 USB 직결 기준인 경우가 많으므로, 이더넷·장거리 조그·스핀들/쿨런트·E-Stop·리미트·워치독(IWDG) 등은 항상 fail-safe 관점으로 재검토한다.
- **비정상 상태의 안전한 기본값**: 리셋·알람·통신 두절·MCU 행(hang) 상황에서 축 이동·스핀들·출력은 **정지/차단** 방향으로 수렴하도록 설계한다.
- **안전 관련 동작은 실측 검증**: 조그 취소·워치독·리미트 등 안전 경로를 수정하면 단위 테스트뿐 아니라 가능한 범위에서 실보드 재현 테스트로 정지 여부를 확인한다.

## 1. 프로젝트 구조 및 단일 저장소 원칙
- **저장소 루트(`.`)를 단일 Git 저장소로 관리한다.** (`src/`, `simulator/`, `docs/`, `tools/`, `flash.ps1` 등 모두 루트 `.git` 하나에서 추적한다.)
- **`src/`** (컨트롤러 펌웨어):
  - `src/grbl/`: GrblHAL 코어 (코어, 모션, G-code, HAL, 통신, 스트림, 주변장치, 유틸리티)
  - `src/bsp/`: STM32H7xx MCU/보드 드라이버 및 핀맵
  - `src/middleware/`: 외부 미들웨어 (예: `littlefs`)
  - `src/plugins/`: 확장 플러그인 구현체 (`src/grbl/plugins/`는 코어 측 인터페이스·초기화·템플릿)
- **`simulator/`** (PC 검증 환경): 펌웨어 빌드(`src/`)와 분리 유지하며, `simulator/CMakeLists.txt`에서 `../src/grbl`을 직접 참조한다.
- **`tools/`**: 보드 탐색 및 보조 스크립트 (예: `tools/scan_grblhal.py`).
- **문서/라이선스 통합**: 루트 `README.md`, 루트 `LICENSE`, `src/COPYING`(원저작자 및 서드파티 저작권 고지)를 단일 기준으로 관리하며, 하위 폴더에 중복 `COPYING`이나 장황한 `README.md`를 두지 않는다.

## 2. GrblHAL 아키텍처 규칙
- 코어(`src/grbl/`)는 `hal` 구조체를 통해 하드웨어와 분리되어 있다. 보드/핀 종속 코드는 `src/bsp/`에, 확장 기능은 `src/plugins/`에 작성한다.
- 쿨런트·스핀들 등 주변장치(`src/grbl/peripherals/`)는 단순 I/O가 아니라 **모션 버퍼 동기화, 켜짐 지연(`on_delay`), 상태 복구, 실시간 리포트**와 연동되므로 코어 프로토콜 흐름을 깨지 않도록 주의한다.

## 3. 빌드, 플래시 및 검증
- **펌웨어 빌드**: `src/platformio.ini` (또는 STM32CubeIDE 설정)를 사용한다. 기본 타깃 환경은 `weact_mini_h743_6axis`.
  - PlatformIO는 환경에 따라 `pio` 또는 `python -m platformio`로 실행한다.
- **빌드/플래시 스크립트 (Windows)**: 저장소 루트의 `.\flash.ps1`을 사용한다 (`-BuildOnly`, `-FlashOnly`, `-Env <name>`, `-Speed <kHz>` 지원).
  - CMSIS-DAP v2 / Picoprobe(`VID:PID=0x2e8a:0x000c`)로 플래시할 때는 `src/platformio.ini`의 `upload_protocol = stlink`를 수정하지 않고, PlatformIO의 `tool-openocd` 패키지에 포함된 `openocd`로 직접 수행한다.
- **PC 검증**: G-code 파싱·플래너·상태 머신 검증 시 `simulator/` 및 Check Mode(`$C`)를 활용한다.
  - 단위 테스트: `simulator/tests/unit/` (`ctest`)
  - 시나리오 테스트: `python simulator/tests/run_tests.py`
- **실보드 통신 기본 채널**: G-code 기반 테스트는 **이더넷(Telnet, `tools/scan_grblhal.py`로 IP 탐색)**을 기본으로 사용한다. 펌웨어 자체 진단은 시리얼/SWD를 허용한다.

## 4. 리팩터링 및 개발 원칙
- 이 프로젝트는 업스트림(`grblHAL/core`) 동기화가 필요 없는 **독자 개발 포크**이다.
- AI 에이전트가 컨텍스트를 잃지 않고 안전하게 수정할 수 있도록, 대형 코어 파일은 책임 단위로 분할·리팩터링할 수 있다.
- **대형 코어 파일 분할 시 필수 검증**:
  1. `simulator/tests/unit/`(`ctest`)에 추출 모듈의 단위 테스트를 함께 추가한다.
  2. 변경 전후로 `simulator/tests/run_tests.py` 시나리오 테스트를 실행해 회귀 여부를 확인한다.
  3. `src/platformio.ini` (`weact_mini_h743_6axis`) 빌드로 펌웨어 빌드 회귀 여부를 확인한다.

## 5. Git 운영 및 보안 규칙
- **자동 커밋 / 수동 푸시**: 작업 단위별로 검증이 끝나면 별도 요청 없이 **로컬에 자동 커밋**한다. 단, **public 원격 저장소로의 `git push`는 사용자가 명시적으로 지시할 때만** 수행한다.
- **언어 규칙**: **커밋 메시지, GitHub 릴리즈 노트(릴리즈 내역), 문서 등 모든 작성물은 한글**로 작성한다.
- **릴리즈 본문 자동 요약**: 릴리즈할 때는 에이전트가 직전 태그 이후 변경 사항을 분석해 **기능 추가 / 버그 수정 / 개선** 등의 요약본을 릴리즈 본문에 한글로 자동 작성한다 (2026-12-30 사용자 지시).
- **민감/환경 종속 정보 커밋 금지**: 개인 로컬 절대 경로, 비밀번호/토큰/자격 증명, 임시 로그 파일 등이 저장소에 포함되지 않도록 주의한다.

## 6. 응답 스타일
- 한국어로 간결하고 핵심 위주로 응답하며, 불필요하게 장황한 설명이나 문서화를 피한다.
