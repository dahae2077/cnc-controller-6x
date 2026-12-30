# 펌웨어 업데이트(OTA), 빌드 및 플래시

> **안내**: 이 문서는 **컨트롤러 내부 프로그램을 새로 올리거나 개발할 때** 보는 후반부 문서입니다. 평소 가공 작업 시에는 보실 필요가 없습니다.

---

## 1. 쉬운 말로 이해하는 "안전한 업데이트(OTA)" 원리

보통 전자기기는 업데이트 도중 정전이 되거나 랜선이 빠지면 고장("벽돌")이 나기 쉽습니다.  
이 컨트롤러는 **방 2개(이중 저장: Dual-bank)** 를 두어 안전하게 바꿉니다.

1. 지금 잘 돌아가는 프로그램을 **원래 방(Active)** 에 그대로 두고,
2. 새 프로그램을 **빈 방(Staging)** 에 먼저 받아 **깨진 곳은 없는지 검사**합니다.
3. 검사가 끝나면 기존 프로그램을 **비상 보관 방(Backup)** 에 복사해 둔 뒤 새 프로그램으로 **시험 실행**합니다.
4. 새 프로그램이 **정상적으로 연결되고 안정적으로 켜진 것이 확인될 때만 최종 확정**합니다.
5. 만약 문제가 생겨 **3번 연속 제대로 못 켜지면, 부트로더가 알아서 예전 정상 프로그램으로 자동 복구**합니다.

---

## 2. [기술 상세] PlatformIO 빌드 타깃

| 환경 이름 | 용도 | 주요 빌드 플래그 |
| :--- | :--- | :--- |
| **`weact_mini_h743_6axis`** *(기본)* | 단일 이미지 6축 컨트롤러 펌웨어 | `N_AXIS=6`, `ETHERNET_ENABLE=1`, `_WIZCHIP_=5500`, `TELNET_ENABLE=1`, `NETWORK_TELNET_PORT=8887`, `MPG_ENABLE=2`, 안전 기본값 매크로 3종 |
| **`weact_mini_h743_6axis_ota`** | 이중 저장 OTA 지원 앱 펌웨어 | 위 옵션 + `OTA_ENABLE=1`, `LINE_BUFFER_SIZE=769`, `STM32H743VITX_OTA_FLASH.ld` |
| **`weact_mini_h743_6axis_bootloader`** | OTA 부트로더 | `OTA_BOOTLOADER=1`, `STM32H743VITX_BOOTLOADER.ld` |

---

## 3. [기술 상세] Windows 빌드 및 플래시 (`flash.ps1`)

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

> **프로브 안내**: CMSIS-DAP v2 / Picoprobe(`VID:PID=0x2e8a:0x000c`)로 플래시할 때는 `src/platformio.ini`의 `upload_protocol = stlink`를 바꾸지 않고, PlatformIO의 `tool-openocd`로 직접 수행합니다.

직접 PlatformIO로 빌드할 수도 있습니다.

```powershell
cd src
pio run -e weact_mini_h743_6axis
# 또는
python -m platformio run -e weact_mini_h743_6axis
```

---

## 4. [기술 상세] Dual-bank OTA 프로토콜 요약

상세 계약은 [OTA 프로토콜 명세서](../firmware/ota_protocol_spec.md) 및 [OTA 현장 테스트 체크리스트](../firmware/ota_field_test_checklist.md)를 참고하세요.

| 항목 | 값 |
| :--- | :--- |
| `boardId` / `mcu` | `"cnc-controller-6x"` / `"stm32h743"` |
| 슬롯 최대 크기 (`slotSizeBytes`) | `524288` bytes (`512 KB`) |
| Flash 정렬 (`flashWriteAlign`) | `32` bytes (STM32H7 Flashword) |
| 기본 청크 크기 (`maxChunkBytes`) | `512` bytes (Base64 인코딩 전) |
| `TRIAL_BOOT` 최대 시도 / IWDG | `3`회 / `8`초 (초과 시 자동 롤백) |
| 릴리즈 에셋 (4종) | `firmware-app.bin`, `firmware-factory.bin`, `manifest.json`, `manifest.json.sha256` |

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

- `$OTA:BEGIN` / `$OTA:ROLLBACK`은 `STATE == IDLE`(또는 `ROLLED_BACK`) · Grbl `Idle` · 스핀들 Off일 때만 허용합니다.
- Staging 영역(`0x08160000`–`0x081DFFFF`) 외 주소 쓰기 요청은 거부합니다.
- 모든 청크는 `CRC-32 (IEEE 802.3)`와 `Base64`로, 전체 이미지는 `SHA-256`으로 검증합니다.
