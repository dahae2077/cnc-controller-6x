# 산업용 블랙박스 및 결정론적 Replay 아키텍처

## 1. 목적
"1시간 이상 운용 후 이유 없이 멈추거나 끊겼다"와 같은 현장 비정상 보고는 재현 자체가 어렵다.
본 문서는 **사용자 1회 보고만으로 개발환경에서 동일한 상태·입력 시퀀스를 모사(Replay)하거나 Fault 위치를 즉시 특정**하기 위한 펌웨어 블랙박스 및 진단 번들 체계를 정의한다.

## 2. 설계 원칙
1. **실시간 안전 무영향**: 스텝/모션 ISR 내 문자열 포맷팅·플래시 쓰기 금지. 고정 크기 바이너리 링 버퍼에만 원자적으로 기록한다.
2. **수집 동의 (Opt-in)**: 기본은 최소 안전 진단(리셋 사유, Fault 레지스터, 네트워크 카운터)만 유지한다. 상세 명령/G-code 로그 내보내기는 조작반(콘솔, `cnc-control-panel`)에서 사용자 동의 후 수행한다.
3. **안전 출력 우선**: Fault 핸들러는 반드시 `bsp_kill_outputs_isr()` 이후 최소 정보만 `.noinit`에 기록하고 `NVIC_SystemReset()`을 수행한다.
4. **버전 정확성**: 진단 번들에는 펌웨어 버전·타깃 정보·부팅 카운터가 포함되며, 개발환경의 `.elf` 심볼과 1:1로 매칭한다.

## 3. 데이터 레이어 (`.noinit` RAM 보존)

| 레이어 | 내용 | 보존 방식 |
|---|---|---|
| **Identity** | `FW 버전`, `BOARD`, `MCU`, `boot_count`, `uptime_ms`, `prev_uptime_ms` | `.noinit` + CRC32 |
| **Reset / Fault** | `RCC->RSR`, `iwdg_reset_count`, `fault_count`, `fault_type`, `PC/LR/PSR/CFSR/HFSR/BFAR/MMFAR` | `.noinit` + CRC32 |
| **Event Flight Recorder** | 최근 64건 (`uptime_ms`, `event_type`, `code`, `arg`) | 고정 링 버퍼 (`.noinit`) |
| **Command Trail** | 최근 16건 명령 라인 (최대 63바이트/줄, 동의 기반 내보내기) | 고정 링 버퍼 (`.noinit`) |
| **Runtime Metrics** | `sys.state`, `last_error`, `WIZDIAG(sr,ok,fail,drp,lsr,lv,lnk,tel)` | `$DIAG` 조회 시 실시간 합산 |

## 4. 명령 인터페이스
- **`$DIAG`**: 구조화된 진단 스냅샷을 텍스트 라인으로 출력한다.
  ```text
  [DIAG:VER=1|UP=...|BOOT=...|RST=...|IWDG=...|FAULT=...|PREV_UP=...]
  [DIAG:FAULT=none | type=...,pc=0x...,lr=0x...,psr=0x...,cfsr=0x...,hfsr=0x...,bfar=0x...,mmfar=0x...,up=...]
  [DIAG:STATE=state:...,err:...,net:sr=...,ok=...,fail=...,drp=...,lsr=0x..,lv=0x..,lnk=...,tel=...]
  [DIAG:EVT=t=...,code=...,a=...,b=...;...]
  [DIAG:CMD=...]
  ok
  ```
- **`$DIAG=CLR`**: 번들 수집 완료 후 카운터 및 링 버퍼를 초기화한다.

## 5. 개발환경 Replay 파이프라인
1. 현장 조작반(콘솔, `cnc-control-panel`)이 `$I`, `$$`, `$DIAG` 응답을 `diag_YYYYMMDD_HHMMSS.txt`로 저장한다.
2. `tools/replay_diag.py`가 진단 파일을 파싱하여:
   - Fault 레지스터가 있으면 `arm-none-eabi-addr2line`으로 정확한 소스 파일/줄 번호를 해석한다.
   - `CMD` / 이벤트 시퀀스가 있으면 `simulator/tests/run_tests.py` 호환 JSON 시나리오로 변환한다.
3. 개발환경에서 재현·수정 후 회귀 테스트에 편입하고 릴리즈한다.

## 6. 단계별 로드맵
- **1단계 (본 구현)**: `.noinit` 블랙박스 코어 + STM32H743 `RCC->RSR`/Fault 캡처 + `$DIAG`/`$DIAG=CLR` + 네트워크 이벤트 연동 + 단위 테스트 + `tools/replay_diag.py`
- **2단계**: `cnc-control-panel` 비정상 리셋 감지 알림 및 1클릭 번들 내보내기 UI
- **3단계**: 전원 완전 차단(POR/BOR) 대비 Idle 시점 QSPI LittleFS 크래시 스냅샷 저장
