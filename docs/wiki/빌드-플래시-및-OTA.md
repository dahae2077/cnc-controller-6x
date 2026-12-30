# 빌드, 플래시 및 OTA

업스트림 grblHAL 위키의 범용 웹 빌더/멀티보드 가이드와 달리, `cnc-controller-6x`는 **PlatformIO(`src/platformio.ini`)와 루트 `flash.ps1`** 을 표준 빌드·플래시 도구로 사용합니다.

---

## 1. PlatformIO 빌드 타깃

| 환경 이름 | 용도 | 주요 빌드 플래그 |
| :--- | :--- | :--- |
| **`weact_mini_h743_6axis`** *(기본)* | 단일 이미지 6축 컨트롤러 펌웨어 | `N_AXIS=6`, `ETHERNET_ENABLE=1`, `_WIZCHIP_=5500`, `TELNET_ENABLE=1`, `NETWORK_TELNET_PORT=8887`, `MPG_ENABLE=2`, 안전 기본값 매크로 3종 |
| **`weact_mini_h743_6axis_ota`** | Dual-bank OTA 지원 앱 펌웨어 | 위 옵션 + `OTA_ENABLE=1`, `LINE_BUFFER_SIZE=769`, `STM32H743VITX_OTA_FLASH.ld` |
| **`weact_mini_h743_6axis_bootloader`** | OTA 부트로더 | `OTA_BOOTLOADER=1`, `STM32H743VITX_BOOTLOADER.ld` |

---

## 2. 빌드 및 플래시 (Windows)

저장소 루트의 `flash.ps1`을 사용합니다.

```powershell
# 빌드만 수행 (기본 환경: weact_mini_h743_6axis)
.\flash.ps1 -BuildOnly

# 플래시만 수행
.\flash.ps1 -FlashOnly

# 환경 및 SWD 속도 지정
.\flash.ps1 -Env weact_mini_h743_6axis -Speed 4000

# OTA 앱 / 부트로더 개별 빌드
.\flash.ps1 -BuildOnly -Env weact_mini_h743_6axis_ota
.\flash.ps1 -BuildOnly -Env weact_mini_h743_6axis_bootloader
```

> **프로브 안내**: CMSIS-DAP v2 / Picoprobe(`VID:PID=0x2e8a:0x000c`)로 플래시할 때는 `src/platformio.ini`의 `upload_protocol = stlink`를 변경하지 않고, PlatformIO의 `tool-openocd` 패키지로 직접 업로드합니다.

PlatformIO 직접 실행도 가능합니다.

```powershell
cd src
pio run -e weact_mini_h743_6axis
# 또는
python -m platformio run -e weact_mini_h743_6axis
```

---

## 3. Dual-bank Fail-safe OTA 업데이트

상세 프로토콜 계약은 [OTA 프로토콜 명세서](../firmware/ota_protocol_spec.md) 및 [OTA 현장 테스트 체크리스트](../firmware/ota_field_test_checklist.md)를 참고하세요.

### 핵심 사양

| 항목 | 값 |
| :--- | :--- |
| `boardId` / `mcu` | `"cnc-controller-6x"` / `"stm32h743"` |
| 슬롯 최대 크기 (`slotSizeBytes`) | `524288` bytes (`512 KB`) |
| Flash 정렬 (`flashWriteAlign`) | `32` bytes (STM32H7 Flashword) |
| 기본 청크 크기 (`maxChunkBytes`) | `512` bytes (Base64 인코딩 전) |
| `TRIAL_BOOT` 최대 시도 / IWDG | `3`회 / `8`초 (초과 시 자동 롤백) |
| 릴리즈 에셋 (4종) | `firmware-app.bin`, `firmware-factory.bin`, `manifest.json`, `manifest.json.sha256` |

### 업데이트 흐름 요약

```mermaid
flowchart LR
    A["$I+ / $OTA:STATUS 확인"] --> B["로컬 백업 ($$, $#, $N, $I+)"]
    B --> C["$OTA:BEGIN"]
    C --> D["$OTA:DATA (seq 0..N-1)"]
    D --> E["$OTA:END (SHA-256 검증)"]
    E --> F["$OTA:APPLY (리부트 -> TRIAL_BOOT)"]
    F --> G{"재연결 및 안정화 확인"}
    G -- 통과 --> H["$OTA:CONFIRM (IDLE 확정)"]
    G -- 실패/미응답 --> I["$OTA:ROLLBACK 또는 자동 롤백"]
```

### 안전 가드

- `$OTA:BEGIN` / `$OTA:ROLLBACK`은 `STATE == IDLE`(또는 `ROLLED_BACK`) · Grbl `Idle` · 스핀들 Off일 때만 허용합니다.
- Staging 영역(`0x08160000`–`0x081DFFFF`) 외 주소 쓰기 요청은 거부합니다.
- 모든 청크는 `CRC-32 (IEEE 802.3)`와 `Base64`로 검증하며, 전체 이미지는 `SHA-256` 검증을 통과해야 적용됩니다.
- `$OTA:CONFIRM`이 오지 않은 상태에서 재부팅이 `3`회를 초과하면 부트로더가 `Backup + NVS Backup`으로 자동 롤백합니다.
