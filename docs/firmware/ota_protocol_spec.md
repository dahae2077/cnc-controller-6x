# GrblHAL STM32H743 OTA 프로토콜 명세서

<!-- spec-id: ota-protocol-v1 | canonical: cnc-controller-6x/docs/firmware/ota_protocol_spec.md -->

`cnc-controller-6x` (STM32H743VIT6 제어기 펌웨어)와 `GrblPilot` (`cnc-control-panel` 조작반/콘솔) 사이의 **유일한 OTA 프로토콜 계약서**입니다.  
두 저장소는 이 파일을 **동일한 내용(byte-for-byte)**으로 유지합니다.

| 항목 | 값 |
| --- | --- |
| `spec_version` | `1.1.0` |
| `ota_protocol_version` | `1` |
| `control_protocol_version` | `1` |
| 단일 원본(Canonical) | `cnc-controller-6x`: `docs/firmware/ota_protocol_spec.md` |
| 미러 사본(Mirror) | `cnc-control-panel`: `agent/specs/ota_protocol_spec.md` |
| 전송 계층 | Raw TCP(`:8887`) / UART (`hal.stream` 공통), 줄 끝 `\r\n` (수신은 `\n`도 허용) |

---

## 1. 기본 파라미터 및 타깃 상수

| 항목 | 값 | 비고 |
| --- | --- | --- |
| `boardId` | `"cnc-controller-6x"` | 소문자 kebab-case, 정확히 일치해야 함 |
| `mcu` | `"stm32h743"` | 소문자 |
| `slotSizeBytes` | `524288` (`512 * 1024`) | `firmware-app.bin` 최대 크기 (초과 시 거부) |
| `flashWriteAlign` | `32` bytes | STM32H7 Flashword 정렬, 마지막 블록은 `0xFF` 패딩 |
| `maxChunkBytes` | `512` (기본 협상값) | 원시 바이너리 기준 (Base64 인코딩 전), `32`의 배수 |
| `chunkRetries` | 최대 `5`회 | 동일 `seq` 재전송 허용 |
| `chunkAckTimeoutMs` | `3000` | 조작반 대기 타임아웃 |
| `trialBootMaxAttempts` | `3` | 초과 시 부트로더 자동 롤백 |
| `trialBootWatchdogSec` | `8` | 부트로더가 활성하는 IWDG 타임아웃 |
| `reconnectTimeoutSec` | `25` | `$OTA:APPLY` / `$OTA:ROLLBACK` 후 조작반 재연결 대기 |
| `postBootStabilizeMs` | `2000` | 재연결 후 `$OTA:CONFIRM` 전 안정화 대기 |

---

## 2. 식별·상태 응답 포맷

### 2.1 `$I+` 확장 줄 (하위 호환)

기존 `$I+` 출력에 아래 한 줄을 추가합니다.

```text
[FW:1.0.0|BOARD:cnc-controller-6x|MCU:stm32h743|HW:1|PROTO:1|OTA:1|SLOT:524288|CAPS:OTA,NVS_BKP]
```

| 키 | 타입/형식 | 설명 |
| --- | --- | --- |
| `FW` | SemVer (`X.Y.Z`) | 현재 실행 중인 펌웨어 버전 |
| `BOARD` | string | `boardId` (정확히 일치 검증) |
| `MCU` | string | `mcu` (정확히 일치 검증) |
| `HW` | integer (`>= 1`) | 하드웨어 리비전 |
| `PROTO` | integer (`>= 1`) | 일반 제어 프로토콜 버전 (`control_protocol_version`, 비호환 변경 시 증가) |
| `OTA` | integer (`>= 0`) | `ota_protocol_version` (`0` 또는 미출력 = OTA 미지원) |
| `SLOT` | integer | Staging/Active 슬롯 최대 바이트 (`524288`) |
| `CAPS` | CSV string (선택) | 지원 기능 플래그 (예: `OTA,NVS_BKP,NVS_DUMP`). 알 수 없는 플래그는 무시 |

- 클라이언트는 **알 수 없는 추가 `KEY:VAL` 쌍과 알 수 없는 `CAPS` 플래그를 무시**해야 합니다(하위 호환).
- 호환성 3단계 판정 기준:
  1. **`Compatible` (완전 호환)**: `BOARD`/`MCU` 일치 + `PROTO` 지원 범위 내 + 요구 `CAPS` 모두 존재 → 정상 동작.
  2. **`Degraded` (부분 호환)**: `BOARD`/`MCU` 일치 + `PROTO` 지원 범위 내 + 일부 선택 `CAPS` 누락(구형 펌웨어) → 기본 가공 허용, 미지원 기능은 버튼 위치에서 잠금(자물쇠) 및 원클릭 `[펌웨어 업데이트]` 안내.
  3. **`Incompatible` (비호환)**: `BOARD`/`MCU` 불일치 또는 `PROTO`가 앱의 최소/최대 지원 범위 밖 → 모션/가공 전면 차단(유지보수 전용 모드), `[펌웨어 업데이트]` 또는 `[조작반 업데이트]` 단일 버튼 안내.

### 2.2 `$OTA:STATUS` 응답

```text
[OTA:STATE=IDLE|ACT=1.0.0|BKP=0.9.5|BKP_OK=1|NVS_BKP_OK=1|RB_REASON=0|ATTEMPTS=0|SLOT=524288]
ok
```

| 키 | 값 범위 | 설명 |
| --- | --- | --- |
| `STATE` | 아래 상태 표 참조 | 현재 OTA 상태 머신 상태 |
| `ACT` | SemVer | 현재 Active 펌웨어 버전 |
| `BKP` | SemVer 또는 `NONE` | Backup 슬롯 펌웨어 버전 |
| `BKP_OK` | `0` / `1` | Backup 슬롯 SHA-256 유효 여부 |
| `NVS_BKP_OK` | `0` / `1` | NVS Backup(128 KB) SHA-256 유효 여부 |
| `RB_REASON` | integer (`0`~`4`) | 직전 롤백 사유 코드 |
| `ATTEMPTS` | integer (`0`~`3`) | 현재 `TRIAL_BOOT` 부팅 시도 횟수 |
| `SLOT` | integer | 슬롯 최대 크기(바이트) |

**`STATE` 열거값**: `IDLE`, `STAGED`, `BACKING_UP`, `APPLYING`, `TRIAL_BOOT`, `ROLLBACK_REQUESTED`, `ROLLED_BACK`

**`RB_REASON` 코드**:

| 코드 | 이름 | 의미 |
| ---: | --- | --- |
| `0` | `NONE` | 롤백 이력 없음 |
| `1` | `MANUAL` | 조작반의 `$OTA:ROLLBACK` 요청 |
| `2` | `BOOT_LIMIT` | `TRIAL_BOOT` 3회 초과 (크래시/워치독/미확정) |
| `3` | `ACTIVE_CORRUPT` | 복사 중 정전 등으로 Active SHA-256 불일치 |
| `4` | `STAGING_CORRUPT` | Staging SHA-256 검증 실패 |

---

## 3. 명령·응답 문법 (`hal.stream` 라인 기반)

모든 명령은 대문자 ASCII + 단일 공백 구분입니다. 실시간 명령(`0x18`, `?`, `!`, `~`)과 충돌을 막기 위해 **데이터는 Base64만 사용**합니다.

| 명령 (PC → 펌웨어) | 성공 응답 | 실패 응답 |
| --- | --- | --- |
| `$OTA:STATUS` | `[OTA:...]\r\nok\r\n` | `error:<n>\r\n` |
| `$OTA:BEGIN <size> <sha256> <ver>` | `ok OTA <max_chunk> <slot_size>\r\n` | `error:<n>\r\n` |
| `$OTA:DATA <seq> <crc32> <base64>` | `ok <seq>\r\n` | `error:<n>\r\n` |
| `$OTA:END` | `ok VERIFIED\r\n` | `error:<n>\r\n` |
| `$OTA:APPLY` | `ok REBOOTING\r\n` (이후 리셋) | `error:<n>\r\n` |
| `$OTA:CONFIRM` | `ok CONFIRMED\r\n` | `error:<n>\r\n` |
| `$OTA:ROLLBACK` | `ok REBOOTING\r\n` (이후 리셋) | `error:<n>\r\n` |
| `$OTA:ABORT` | `ok ABORT\r\n` | `error:<n>\r\n` |

(선택 확장, 미구현 시 일반 미지원 에러 반환): `$OTA:NVS_DUMP`

### 세부 규칙
1. `<size>`: 10진 정수, `1 <= size <= slotSizeBytes`.
2. `<sha256>`: **소문자 16진수 64자** (대문자 수신 시 소문자 정규화 허용).
3. `<ver>`: SemVer 문자열 (공백 없음, 최대 15자, 예: `1.0.1`).
4. `<seq>`: **0-based** 단조 증가 정수 (`0, 1, 2, ...`).
5. `<crc32>`: **CRC-32 / ISO-HDLC (IEEE 802.3, 다항식 `0xEDB88320`, init `0xFFFFFFFF`, xorout `0xFFFFFFFF`)**, **원시 디코딩된 바이트** 기준, **소문자 16진수 8자**(0패딩).
6. `<base64>`: 표준 RFC 4648 Base64 (`A-Za-z0-9+/=`), 줄바꿈 없음.
7. **재전송 멱등성**: 펌웨어가 이미 정상 기록한 직전 `seq`(= `last_written_seq`)를 다시 받으면 Flash를 다시 쓰지 않고 `ok <seq>\r\n`으로 응답합니다(ACK 유실 대비).
8. **범위 가드**: 펌웨어는 Staging 슬롯(`0x08160000`–`0x081DFFFF`) 외의 주소에 쓰는 요청을 무조건 거부합니다.
9. **실행 상태 가드**: `$OTA:BEGIN` / `$OTA:ROLLBACK`은 `STATE == IDLE`(또는 `ROLLED_BACK`) · Grbl `Idle` · 스핀들 Off일 때만 허용합니다.
10. **오류 진단 줄(선택)**: `error:<n>` 직전에 `[MSG:OTA:<REASON>]` 줄을 출력해 원인을 사람이/로그로 식별할 수 있게 합니다.

### 권장 `[MSG:OTA:...]` 사유 코드

| `[MSG:OTA:...]` | 의미 |
| --- | --- |
| `NOT_IDLE` | 기계가 `Idle`이 아니거나 스핀들 회전 중 |
| `SIZE_INVALID` | 이미지 크기가 `0` 또는 `slotSizeBytes` 초과 |
| `SESSION_MISSING` | `$OTA:BEGIN` 없이 `DATA`/`END`/`APPLY` 수신 |
| `SEQ_MISMATCH` | 기대 `seq`와 불일치 (재전송/누락) |
| `CRC_MISMATCH` | 청크 CRC32 검증 실패 |
| `BASE64_INVALID` | Base64 디코딩 실패 |
| `HASH_MISMATCH` | 전체 Staging SHA-256 불일치 |
| `NO_BACKUP` | 유효한 Backup 슬롯이 없어 롤백 불가 |
| `WRITE_FAILED` | Flash 쓰기/소거 오류 |
| `NOT_TRIAL_BOOT` | `TRIAL_BOOT`가 아닌 상태에서 `$OTA:CONFIRM` 수신 |

---

## 4. `manifest.json` 스키마 (GitHub Releases)

릴리즈 에셋은 반드시 아래 4종을 포함합니다: `firmware-app.bin`, `firmware-factory.bin`, `manifest.json`, `manifest.json.sha256`.

```json
{
  "schemaVersion": 1,
  "version": "1.0.0",
  "boardId": "cnc-controller-6x",
  "mcu": "stm32h743",
  "minHwRevision": 1,
  "minAppVersion": "0.2.0",
  "minOtaProtocolVersion": 1,
  "breakingNvsChange": false,
  "appBin": {
    "name": "firmware-app.bin",
    "sizeBytes": 288228,
    "sha256": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
  },
  "factoryBin": {
    "name": "firmware-factory.bin",
    "sizeBytes": 419300,
    "sha256": "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210"
  },
  "notes": "릴리즈 변경 요약"
}
```

- 모든 키는 **camelCase** 고정.
- 클라이언트는 **알 수 없는 추가 키를 무시**해야 합니다(하위 호환).
- `sha256`은 **소문자 64자 hex** 고정.

---

## 5. 정상 시퀀스 & Fail-Safe 확정 규칙

1. PC: `$I+`, `$OTA:STATUS`로 보드·MCU·`OTA` 버전·`SLOT`·`STATE=IDLE` 확인
2. PC: `$$`, `$#`, `$N`, `$I+` 의무 로컬 백업 완료 (실패 시 중단)
3. PC: `$OTA:BEGIN <size> <sha256> <ver>` → `ok OTA <max_chunk> <slot_size>`
4. PC: `$OTA:DATA <seq> <crc32> <base64>` 반복 (`0 .. N-1`) → 각 `ok <seq>`
5. PC: `$OTA:END` → `ok VERIFIED`
6. PC: `$OTA:APPLY` → `ok REBOOTING` → 부트로더가 `Active→Backup`, `NVS→NVS Backup`, `Staging→Active` 복사 및 해시 검증 후 `TRIAL_BOOT` 진입
7. PC: 재연결(최대 25초) → 2초 안정화 → `$I+` 버전 일치 · `?` `Idle` · `$$` 조회 성공 확인
8. PC: 통과 시 `$OTA:CONFIRM` → `ok CONFIRMED` (`TRIAL_BOOT` → `IDLE`)
9. PC: 실패 시 `$OTA:CONFIRM` 미전송 → 즉시 `$OTA:ROLLBACK` (또는 미연결 시 부트로더 IWDG 3회 초과 자동 롤백으로 `Backup + NVS Backup` 복원)

---

## 6. 상호운용성 골든 테스트 벡터 (양쪽 단위 테스트 필수)

양쪽 구현체는 아래 동일 입력에 대해 **정확히 같은 출력**을 내야 합니다.

- 입력 바이트(4 bytes, ASCII): `"1234"` (`0x31 0x32 0x33 0x34`)
  - Base64: `MTIzNA==`
  - CRC32 (IEEE 802.3): `9be3e0a3`
  - 청크 명령(`seq=0`): `$OTA:DATA 0 9be3e0a3 MTIzNA==`
- 입력 바이트(9 bytes, ASCII): `"123456789"`
  - CRC32 (IEEE 802.3): `cbf43926`
  - SHA-256: `15e2b0d3c33891ebb0f1ef609ec419420c20e320ce94c65fbc8c3312448eb225`

---

## 7. 프로토콜 변경 및 동기화 규칙

1. **호환 변경 (Minor, 예: `1.0` → `1.1`)**: 새 선택 키/`CAPS` 플래그 추가 등 기존 파서를 깨지 않는 변경만 허용. `PROTO`/`OTA` 유지.
2. **비호환 변경 (Major, 예: `1` → `2`)**: 명령/응답/스키마 변경 시 반드시 `PROTO` 또는 `OTA` 증가 + 양쪽 저장소 **동시 반영**.
3. **변경 순서**: 항상 단일 원본(`cnc-controller-6x/docs/firmware/ota_protocol_spec.md`)을 먼저 수정한 뒤, `GrblPilot/agent/specs/ota_protocol_spec.md`로 그대로 복사하고 양쪽 `SHA-256`이 일치하는지 확인한다.
4. **런타임 방어**: 조작반은 `$I+`의 `PROTO`/`OTA`/`CAPS`와 `manifest.json`의 `minOtaProtocolVersion`/`minAppVersion`을 비교해 불일치 시 3단계(`Compatible`/`Degraded`/`Incompatible`)로 즉시 분류한다.
5. **자동 감지**: 양쪽 단위 테스트(`ctest` / `xUnit`)는 6절의 골든 벡터와 `$I+`/`$OTA:STATUS` 파싱 계약을 검증하며, 검증 스크립트가 두 저장소 명세서의 `SHA-256` 일치를 확인한다.
