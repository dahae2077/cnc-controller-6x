# STM32H743 (`cnc-controller-6x`) 펌웨어 OTA 업데이트 설계서 (Fail-Safe)

> 대상 저장소: `cnc-controller-6x` (`GrblHAL Board Project`, `https://github.com/dahae2077/cnc-controller-6x.git`)  
> 연계 문서(조작반/콘솔 측): [`firmware-update-design.md`](file:///C:/Work/%5BCNC_Project%5D/GrblHAL%20Pilot/docs/firmware-update-design.md)  
> 작성일: 2026-12-29

---

## 1. 목적 및 Fail-Safe 불변 원칙

현장 산업용 6축 CNC 컨트롤러는 전원 차단, 통신 단절, 신규 펌웨어 크래시, NVS 파라미터 손상 등 어떤 상황에서도 **벽돌이 되지 않고 직전 정상 상태(펌웨어 + 설정)로 복귀**할 수 있어야 한다.

### 절대 불변 원칙 (Invariants)
1. **부트로더(128 KB, Bank 1 S0)는 OTA로 절대 덮어쓰지 않는다** (공장/SWD 전용).
2. **직전 정상 펌웨어(`Backup`, 512 KB) 검증 없이는 `Active`를 지우지 않는다.**
3. **직전 정상 NVS(`NVS Backup`, 128 KB) 검증 없이는 신규 펌웨어로 부팅하지 않는다.**
4. **어떤 단계에서 전원이 꺼져도** 부트로더가 메타데이터와 SHA-256으로 안전 상태를 복원한다.
5. **신규 펌웨어의 시험 부팅(`TRIAL_BOOT`)이 확정(`$OTA:CONFIRM`)되기 전 실패하면** PC 개입 없이 **펌웨어와 NVS를 동시에 자동 롤백**한다.

### 현재 코드베이스 실측 현황 (`weact_mini_h743_6axis`)
- **MCU / Flash**: **STM32H743VIT6**, **2 MB Dual-Bank Internal Flash** (Bank 1: 1 MB + Bank 2: 1 MB, **섹터당 128 KB × 16개**, 최소 쓰기 단위 **32 B `FLASH_TYPEPROGRAM_FLASHWORD`**)
- **현재 바이너리 크기** (`src/.pio/build/weact_mini_h743_6axis/`): `firmware.bin` **288,228 bytes (~281 KB)**
- **기존 링커/NVS** (`src/STM32H743VITX_FLASH.ld`, `src/bsp/Src/flash.c`):
  - `FLASH`: `0x08000000`, `2048K - 128K`
  - `EEPROM_EMUL`: `0x081E0000`, **128 KB** (**Bank 2 Sector 7**, 마지막 섹터)
- **빌드 도구**: PlatformIO (`src/platformio.ini`, `flash.ps1`)
- **통신 채널**: **W5500 이더넷 Raw TCP (Telnet 포트 `8887`) + UDP Discovery `:50000`** (`docs/firmware/udp_discovery_spec.md`)

---

## 2. STM32H743 2 MB Fail-Safe 파티션 맵 (3슬롯 + NVS 백업)

현재 `firmware.bin`이 **281 KB**이므로, STM32H743의 128 KB 섹터 16개(2,048 KB)를 **완전 연속(contiguous) 3슬롯(각 512 KB, 1.82배 여유) + NVS 백업(128 KB) + 메타데이터(128 KB)**로 배치한다. **기존 Bank 2 S7(`EEPROM_EMUL`, `0x081E0000`)은 1바이트도 변경하지 않는다.**

| Bank / Sector | 주소 범위 | 크기 | OTA 앱 쓰기 | 용도 |
|---------------|-----------|------|-------------|------|
| **Bank 1 S0** | `0x08000000`–`0x0801FFFF` | **128 KB** | **금지** | **Bootloader** (불변, 검증/복사/자동 롤백) |
| **Bank 1 S1–S4** | `0x08020000`–`0x0809FFFF` | **512 KB** | **금지** | **Active App Slot (A)** (`281 KB` 현재, 여유 231 KB) |
| **Bank 1 S5** | `0x080A0000`–`0x080BFFFF` | **128 KB** | 제한적 | **OTA Metadata Log** (32 B Flashword append-only, 약 4,096회) |
| **Bank 1 S6** | `0x080C0000`–`0x080DFFFF` | **128 KB** | **금지** | **NVS Backup** (Bank 2 S7 1:1 백업, 부트로더만 갱신) |
| **Bank 1 S7 – Bank 2 S2** | `0x080E0000`–`0x0815FFFF` | **512 KB** | **금지** | **Rollback Backup Slot (C)** (검증된 직전 정상 펌웨어) |
| **Bank 2 S3–S6** | `0x08160000`–`0x081DFFFF` | **512 KB** | **허용** | **OTA Staging Slot (B)** (전량 Bank 2 — **Read-While-Write 무중단 수신**) |
| **Bank 2 S7** | `0x081E0000`–`0x081FFFFF` | **128 KB** | 기존 `flash.c` | **NVS Primary (`EEPROM_EMUL`)** — **기존 그대로 유지** |

합계: `128 + 512 + 128 + 128 + 512 + 512 + 128 = 2,048 KB (16 × 128 KB)`

### STM32H7 Dual-Bank 설계 이점
- **Read-While-Write (RWW)**: Active App은 **Bank 1**, OTA Staging은 **Bank 2**에 있으므로, 펌웨어 청크를 기록하는 동안에도 CPU Fetch 정지 없이 실시간 모션 감시/TCP 통신이 매끄럽게 유지된다.
- **32-byte 정렬 Flashword**: STM32H743은 32바이트 단위로 기록하므로, Staging 수신 버퍼를 32 B 배수(예: 512 B 또는 1024 B)로 정렬하고 패딩은 `0xFF`로 채운다.
- **App `SCB->VTOR` 설정 필수**: Active App은 `0x08020000`에 링크되므로, 초기화 시 `SCB->VTOR = 0x08020000;` (L1 캐시 사용 시 I-Cache/D-Cache invalidate 포함)을 설정한다.

> **참고**: 향후 펌웨어 크기가 512 KB를 초과할 가능성이 생기면(예: 대규모 UI/기능 추가), ① 미사용 기능 분리/컴파일 최적화 또는 ② 외부 QSPI/SPI Flash(`spiflash.c`)에 Staging/Backup을 두고 내부 Bank 1/2를 확장한다.

---

## 3. Append-Only 32 B Flashword 메타데이터 (전원 차단 내성)

STM32H7은 최소 소거 단위가 **128 KB**이므로, 매번 섹터를 지우는 대신 **Bank 1 S5 (`0x080A0000`)에 32 B(또는 128 B = 4×Flashword) 레코드를 순차 append**한다.

- **전원 차단 내성**: 이전 레코드를 지우지 않고 **빈 영역(`0xFF`)에 새 레코드만 추가**하므로, 기록 도중 전원이 꺼져도 직전 유효 레코드(CRC32 통과)가 그대로 남아 있다.
- **수명**: 레코드 1개 = `128 B`(4 Flashword) 기준 **1,024회 전이**마다 1회 소거(수십~수백 회 OTA를 거뜬히 수용).
- **소거 안전 규칙**: 섹터 소거는 오직 `OTA_STATE_IDLE` 상태에서 최신 레코드를 RAM에 보존한 뒤 수행한다(소거 중 정전 시에도 Active/Backup/NVS가 모두 정상이므로 부트로더가 `Active`로 안전 부팅!).

```c
#define OTA_META_MAGIC     0x47504F54UL  // "GPOT"
#define OTA_META_VERSION   1
#define OTA_MAX_ATTEMPTS   3

typedef enum {
    OTA_STATE_IDLE               = 0,  // 정상 확정 상태
    OTA_STATE_STAGED             = 1,  // Staging 수신·SHA-256 완료 (Active 미접촉)
    OTA_STATE_BACKING_UP         = 2,  // Active→Backup, NVS→NVS Backup 복사 중
    OTA_STATE_APPLYING           = 3,  // Staging→Active 복사 중
    OTA_STATE_TRIAL_BOOT         = 4,  // 신규 앱 시험 부팅 중 ($OTA:CONFIRM 대기)
    OTA_STATE_ROLLBACK_REQUESTED = 5,  // Backup+NVS Backup → Active+NVS 복원 중
    OTA_STATE_ROLLED_BACK        = 6,  // 롤백 완료 후 정상 부팅 (사유 보고용)
} ota_state_t;

typedef enum {
    OTA_RB_NONE             = 0,
    OTA_RB_MANUAL           = 1,  // $OTA:ROLLBACK 요청
    OTA_RB_BOOT_LIMIT       = 2,  // TRIAL_BOOT 3회 초과 (크래시/워치독/미확정)
    OTA_RB_ACTIVE_CORRUPT   = 3,  // APPLYING 전원 차단 등 Active SHA-256 불일치
    OTA_RB_STAGING_CORRUPT  = 4,  // Staging 검증 실패
} ota_rollback_reason_t;

typedef struct __attribute__((aligned(32))) {
    uint32_t magic;
    uint16_t struct_version;
    uint16_t state;                  // ota_state_t
    uint32_t seq;                    // 단조 증가 시퀀스
    uint32_t rollback_reason;        // ota_rollback_reason_t

    uint32_t active_size;
    uint8_t  active_sha256[32];
    char     active_version[16];

    uint32_t staging_size;
    uint8_t  staging_sha256[32];
    char     staging_version[16];

    uint32_t backup_size;
    uint8_t  backup_sha256[32];
    char     backup_version[16];

    uint8_t  nvs_backup_valid;       // 0/1
    uint8_t  boot_attempts;          // TRIAL_BOOT 재부팅 카운터
    uint16_t reserved;
    uint8_t  nvs_backup_sha256[32];

    uint32_t meta_crc32;             // 위 모든 필드 CRC32
} ota_meta_t;
```

---

## 4. 부트로더 상태 머신 및 전원 차단 복구 매트릭스

### 4.1 부트로더 부팅 절차 (Bank 1 S0, `0x08000000`)

```text
1. Bank 1 S5(0x080A0000)에서 magic & meta_crc32가 유효하고 seq가 가장 큰 레코드 로드.
   (유효 레코드 없음: Active 벡터 테이블 유효 시 0x08020000 점프, 아니면 대기/복구 모드)

2. switch (meta.state):

   case OTA_STATE_IDLE:
   case OTA_STATE_ROLLED_BACK:
     - Active(0x08020000) 벡터 테이블(SP in RAM, Reset_Handler in Active 범위) 검증 후 점프

   case OTA_STATE_STAGED:
     - Staging(0x08160000) 크기(<= 512 KB), 벡터 테이블, SHA-256 검증
       실패 → state=IDLE, rollback_reason=STAGING_CORRUPT append 후 기존 Active 부팅
       성공 → state=BACKING_UP append 후 아래 계속

   case OTA_STATE_BACKING_UP:
     - Active(512 KB) → Backup(0x080E0000) 복사 & Backup SHA-256 검증
       (실패 시 Active 미접촉, IDLE 복귀!)
     - NVS Primary(0x081E0000, 128 KB) → NVS Backup(0x080C0000, 128 KB) 복사 & SHA-256 검증
       (실패 시 Active 미접촉, IDLE 복귀!)
     - backup_*, nvs_backup_valid=1, nvs_backup_sha256 기록
     - state=APPLYING append 후 아래 계속

   case OTA_STATE_APPLYING:
     - Active SHA-256이 이미 staging_sha256과 일치하면 → 즉시 TRIAL_BOOT 전환
     - 아니면 Staging → Active 복사 & Active SHA-256 검증
       실패 → state=ROLLBACK_REQUESTED, rollback_reason=ACTIVE_CORRUPT append 후 즉시 롤백
       성공 → active_*=staging_*, boot_attempts=0, state=TRIAL_BOOT append
              IWDG(독립 워치독, 8초) 활성 → D-Cache/I-Cache 정리 → 0x08020000 점프

   case OTA_STATE_TRIAL_BOOT:
     - boot_attempts++
     - if (boot_attempts > OTA_MAX_ATTEMPTS):
         state=ROLLBACK_REQUESTED, rollback_reason=BOOT_LIMIT append 후 즉시 롤백
     - else:
         레코드 append → IWDG(8초) 활성 → 0x08020000 점프

   case OTA_STATE_ROLLBACK_REQUESTED:
     - Backup SHA-256 검증
     - Backup → Active 복사 & Active SHA-256 검증
     - nvs_backup_valid == 1 && NVS Backup SHA-256 검증 시:
         NVS Backup(128 KB) → NVS Primary(128 KB) 복사 & SHA-256 검증
     - active_*=backup_*, boot_attempts=0, state=ROLLED_BACK append
     - 0x08020000 점프
```

### 4.2 전원 차단(Power-Loss) 복구 표

| 전원 차단 시점 | 재부팅 시 상태 | 부트로더 동작 | 결과 |
|----------------|----------------|---------------|------|
| Staging 수신 중 | `IDLE` | 기존 Active 그대로 부팅 | **무영향** |
| `Active→Backup` 중 | `BACKING_UP` | 처음부터 재복사 (Active 미손상) | **안전 복구** |
| `NVS→NVS Backup` 중 | `BACKING_UP` | NVS 재복사 (Primary NVS 미손상) | **안전 복구** |
| `Staging→Active` 중 | `APPLYING` | Staging 재검증 후 복사 재개 (실패 시 Backup 복원) | **적용 또는 복원** |
| 신규 앱 크래시/무응답 | `TRIAL_BOOT` | IWDG 리셋 → 3회 초과 시 `Backup + NVS Backup` 복원 | **자동 롤백 완료** |
| 롤백 복사 중 정전 | `ROLLBACK_REQUESTED` | 재부팅 즉시 롤백 처음부터 재실행 | **복원 완료** |

---

## 5. 버전·식별·OTA 상태 보고 (`$I+`, `$OTA:STATUS`)

### 5.1 `$I+` 확장 응답 (하위 호환)

```text
[FW:1.0.0|BOARD:cnc-controller-6x|MCU:stm32h743|HW:1|PROTO:1|OTA:1|SLOT:524288|CAPS:OTA,NVS_BKP]
```

(`SLOT:524288` = `512 * 1024` bytes, 상세 계약은 `docs/firmware/ota_protocol_spec.md` 단일 원본 참조)

### 5.2 `$OTA:STATUS` 응답

```text
[OTA:STATE=IDLE|ACT=1.0.0|BKP=0.9.5|BKP_OK=1|NVS_BKP_OK=1|RB_REASON=0|ATTEMPTS=0|SLOT=524288]
```

---

## 6. OTA 프로토콜 (W5500 Raw TCP `:8887` / 시리얼 공통)

실시간 명령(`0x18`, `?`, `!`, `~`) 충돌 방지를 위해 **ASCII + Base64 라인 기반** 프로토콜을 사용한다.

| 명령 (조작반 → 펌웨어) | 응답 | 동작 |
|------------------------|------|------|
| `$OTA:STATUS` | `[OTA:...]` + `ok` | 현재 상태·백업 슬롯·롤백 사유 |
| `$OTA:NVS_DUMP` | `[NVS:DATA ...]` + `ok` | (선택) Primary NVS 128 KB 중 사용 영역을 Base64+CRC32로 PC에 덤프 |
| `$OTA:BEGIN <size> <sha256> <ver>` | `ok OTA <max_chunk> <slot_size>` | `STATE_IDLE`·스핀들 Off·크기(`<= 512 KB`) 검증 |
| `$OTA:DATA <seq> <crc32_hex> <base64>` | `ok <seq>` / `error:OTA_CRC <seq>` | Base64 디코드 → CRC32 → **범위 가드** → 32 B Flashword 기록 |
| `$OTA:ABORT` | `ok ABORT` | Staging 세션 정리 (Active/Backup/NVS 무영향) |
| `$OTA:END` | `ok VERIFIED` / `error:OTA_HASH` | Staging `[0..size)` SHA-256 검증 |
| `$OTA:APPLY` | `ok REBOOTING` | Meta에 `OTA_STATE_STAGED` append → `NVIC_SystemReset()` |
| `$OTA:CONFIRM` | `ok CONFIRMED` | `TRIAL_BOOT` → `IDLE`, IWDG 확정 |
| `$OTA:ROLLBACK` | `ok REBOOTING` | Backup 유효성 확인 → `OTA_STATE_ROLLBACK_REQUESTED` append → 리셋 |

### 6.1 Flash 쓰기 범위 가드 (앱 내부 강제)

```c
#define OTA_STAGING_ADDR  0x08160000UL
#define OTA_SLOT_SIZE     (512UL * 1024UL)

static inline bool ota_is_staging_addr_valid(uint32_t addr, uint32_t len)
{
    return (addr >= OTA_STAGING_ADDR) &&
           (len > 0) &&
           ((addr + len) <= (OTA_STAGING_ADDR + OTA_SLOT_SIZE)) &&
           ((addr + len) > addr);
}
```

- Bootloader(`0x08000000`), Active(`0x08020000`), Backup(`0x080E0000`), NVS Backup(`0x080C0000`), NVS Primary(`0x081E0000`)에 대한 OTA 쓰기 요청은 **무조건 거부**.

---

## 7. `TRIAL_BOOT` 자체 점검 및 IWDG 정책

1. 클럭/GPIO/타이머/W5500 이더넷/NVS CRC 점검 통과 후 메인 루프 진입.
2. `TRIAL_BOOT` 상태에서는 **모션·스핀들 명령을 잠그고** 조회/`$OTA:*` 명령만 허용(미검증 펌웨어에 의한 오동작 방지).
3. 조작반이 `$OTA:CONFIRM`을 보내기 전 통신이 끊기거나 이상이 생기면, **IWDG(8초) 리셋 → 부트 카운터 초과 → 자동 롤백**으로 수렴한다.

---

## 8. GitHub Releases CI/CD (`cnc-controller-6x`)

`.github/workflows/release.yml`에서 `v*` 태그 푸시 시 `weact_mini_h743_6axis` 빌드 후 발행:

1. `firmware-app.bin` — `0x08020000` 링크, **크기 `<= 512 KB (524,288 B)` CI 가드 필수**
2. `firmware-factory.bin` / `.elf` — Bootloader(`0x08000000`) + App(`0x08020000`) 초기 SWD 플래시용 통합 이미지
3. `manifest.json` — `version`, `boardId` (`"cnc-controller-6x"`), `mcu` (`"stm32h743"`), `minHwRevision`, `minAppVersion`, `minOtaProtocolVersion`, `breakingNvsChange`, 각 파일 크기/SHA-256
4. `manifest.json.sha256`

---

## 9. PC 시뮬레이터 구현 및 장애 주입 테스트 (`simulator/`)

기존 `simulator/`는 `../src/grbl`을 직접 컴파일하며 `driver.c`/`mcu.c`/`eeprom.c`/`serial.c`로 하드웨어만 스텁 처리한다. OTA/Fail-Safe 검증도 별도 저장소나 재구현 없이 **3가지 구성**만 추가한다.

1. **가상 2 MB Flash (`simulator/src/ota_sim_flash.c`)**:
   - 로컬 파일(`sim_flash_2mb.bin`, 초기값 `0xFF`)을 STM32H743과 동일한 **16 × 128 KB 섹터 맵**으로 분할.
   - 실제 보드와 동일한 **32 B Flashword 정렬** 및 **Staging 범위 밖 쓰기 거부 가드** 강제.
2. **공통 C 코드 재사용 + 부트로더 루프 (`simulator/src/ota_sim_boot.c`)**:
   - `$OTA:*` 파서, CRC32, SHA-256, `ota_meta` 상태 머신은 **펌웨어 실제 C 소스를 그대로 공유**.
   - `hal.reboot()` 호출 시 프로세스 종료 대신 부트로더 전이 함수(`STAGED`→`BACKING_UP`→`APPLYING`→`TRIAL_BOOT`/`ROLLBACK_REQUESTED`→`ROLLED_BACK`) 실행.
3. **장애 주입 플래그 (실보드에서 위험한 케이스 자동 검증)**:
   - `--ota-powerloss-at=BACKING_UP` / `APPLYING` (복사 중 정전 재현)
   - `--ota-crash-on-trial-boot` (3회 실패 초과 → 자동 롤백 재현)
   - `--ota-corrupt-nvs` (신규 앱 NVS 손상 → `NVS Backup` 동시 복원 재현)

---

## 10. 구현 단계 및 Fail-Safe 검증 매트릭스

| 단계 | 내용 | 필수 통과 테스트 |
|------|------|------------------|
| 1 | `STM32H743VITX_OTA_FLASH.ld` (`0x08020000`, `512K`) + `SCB->VTOR` + Bootloader(128K) | SWD 플래싱 → 정상 부팅 |
| 2 | Append-only Flashword Meta + SHA-256 + `Backup`/`NVS Backup` 복사 | 복사 중 강제 리셋 → 무손상 복구 |
| 3 | `TRIAL_BOOT` + IWDG(8s) + 3회 초과 자동 롤백 | 크래시/무응답 이미지 주입 → **직전 펌웨어 + NVS 자동 복원** |
| 4 | `$OTA:*` 핸들러 + 범위 가드 + `TRIAL_BOOT` 모션 잠금 | 범위 밖 쓰기 거부, `IDLE` 외 거부, 미확정 중 모션 거부 |
| 5 | `simulator/` 가상 2 MB Flash + 장애 주입 시나리오 | `ctest` 골든 벡터 + `run_tests.py` 롤백/정전/NVS 복원 통과 |
| 6 | W5500 TCP `:8887` 실전 전송 + 수동 `$OTA:ROLLBACK` | 281 KB 전송 → 적용 → 확정 → 수동 롤백 → NVS 일치 확인 |
| 7 | GitHub Actions `release.yml` + 512 KB 크기 가드 | 태그 푸시로 에셋 4종 자동 발행 |

---

## 11. 미결 결정 사항

- `firmware.bin`(현재 281 KB)이 향후 512 KB를 넘을 가능성에 대비해 외부 SPI Flash(`spiflash.c`) 활용 여부
- `$OTA:NVS_DUMP` 1차 포함 여부 (텍스트 `$$`/`$#`/`$N` 백업은 조작반 측에서 1차 필수)
- `TRIAL_BOOT` 중 모션 완전 잠금 정책 최종 확인
