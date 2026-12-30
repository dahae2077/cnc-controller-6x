# 실보드 OTA 신뢰성 테스트 체크리스트

> 대상: `cnc-controller-6x` (`weact_mini_h743_6axis`, STM32H743VIT6)  
> 도구: `tools/test_ota_local.py` (이더넷 TCP `:8887`) / `tools/scan_grblhal.py` (보드 IP 탐색)

## 사전 준비
1. 보드 IP 확인: `python tools/scan_grblhal.py`
2. 기계 정지(`Idle`) 및 스핀들/쿨런트 정지 확인
3. SWD 디버거 대기 (부트로더/복구용 비상 수단)
4. 로컬 테스트 패키지 준비 (`manifest.json` + `firmware-app.bin`)

## 검증 항목

| # | 시나리오 | 실행 명령 / 방법 | 통과 기준 |
| :-: | :--- | :--- | :--- |
| 1 | 상태 및 호환성 조회 | `python tools/test_ota_local.py status --host <IP>` | `$I+`에 `BOARD:cnc-controller-6x`, `MCU:stm32h743`, `OTA:1`, `SLOT:524288` 및 `STATE=IDLE` |
| 2 | 드라이런(검증만) | `python tools/test_ota_local.py update --host <IP> --package <DIR> --dry-run` | `ok VERIFIED` 후 `ok ABORT`, 기존 펌웨어 버전 유지 |
| 3 | 정상 업데이트 | `python tools/test_ota_local.py update --host <IP> --package <DIR>` | 재부팅 → 재연결 → `ok CONFIRMED`, `ACT` 버전 갱신, `BKP_OK=1`, `NVS_BKP_OK=1` |
| 4 | 수동 롤백 | `python tools/test_ota_local.py rollback --host <IP>` | `STATE=ROLLED_BACK`, 직전 펌웨어 및 NVS 파라미터 동시 복원 |
| 5 | 자동 롤백(미확정) | `python tools/test_ota_local.py update --host <IP> --package <DIR> --no-confirm` | IWDG 8초×3회 초과 후 자동 롤백, `RB_REASON=2`, 직전 펌웨어+NVS 복원 |
| 6 | 전송 중 LAN 단선 | `update` 진행 중(10~80%) LAN 케이블 분리 → 재연결 | `Active` 기존 버전 정상 동작, 재시도 시 처음부터 정상 업데이트 가능 |
| 7 | 전송 중 전원 차단 | `update` 진행 중 전원 OFF → ON | `Active` 무손상 부팅, `STATE=IDLE` |
| 8 | 적용 중 전원 차단 | `ok REBOOTING` 직후 1~2초 내 전원 OFF → ON | 부트로더가 자동 복구 또는 직전 `Backup`+`NVS`로 롤백 부팅 (벽돌 없음) |
| 9 | 안전 인터락 | 조그/가동 또는 스핀들 ON 상태에서 `$OTA:BEGIN` 전송 | `NOT_IDLE`로 거부, 모션·출력 영향 없음 |
| 10 | 손상 바이너리 | `firmware-app.bin` 1바이트 수정 후 `update` | 전송 전 SHA-256 불일치로 차단 |

## 자동화 회귀 테스트 (PC, 보드 불필요)
- C 부트로더/프로토콜/전원 차단: `ctest --test-dir simulator/build --output-on-failure`
- TCP 통신 장애 주입: `python tools/test_ota_reliability.py`
