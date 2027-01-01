# 산업용 Fail-Safe & Safety 전수조사 보고서

- **조사 일자**: 2026-12-30
- **대상 저장소**: `cnc-controller-6x` (GrblHAL 기반 독자 포크)
- **주요 대상 타깃**: `weact_mini_h743_6axis` (및 `_ota`, `_bootloader`)
- **하드웨어 전제**:
  - STM32H743VI (25MHz HSE), 6축 (`X, Y, Z, A, B, C`)
  - WIZnet W5500 이더넷 (`_WIZCHIP_=5500`, `TELNET_ENABLE=1`, 포트 `8887`)
  - `MPG_ENABLE=2` (UART7 RS-485), VFD Modbus RTU (USART1 RS-485), 디버그 UART3
  - 핀맵(`weact_h743_map.h`):
    - 물리 `STEPPERS_ENABLE_PIN` **미정의**
    - 물리 `SAFETY_DOOR` / `FEED_HOLD` / `CYCLE_START` / `MOTOR_FAULT` **미정의**
    - `RESET/E-STOP`(`PD5`, EXTI5), `PROBE`(`PA15`, EXTI15), 리미트 6개(Active-LOW)
    - 릴레이 4채널: `PB1`(`SPINDLE_ENABLE`/TIM3_CH4 PWM), `PB0`(`SPINDLE_DIR`), `PC4`(`COOLANT_FLOOD` 단일 통합), `PC5`(`AUX_RELAY`)
  - `HTTP_ENABLE`, `FTP_ENABLE`, `WEBDAV_ENABLE`, `WEBSOCKET_ENABLE`, `SSDP_ENABLE`는 `weact_mini_h743_6axis`에서 비활성

---

## 1. 심각도별 요약

중복 발견(IWDG, `stream_disconnect`, OTA 무서명 등)을 교차 검증 후 통합 집계한 결과이다.

| 영역 | Critical | High | Medium | Low | 합계 |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **BSP / 하드웨어 / 워치독 / 부트로더** | 3 | 5 | 4 | 1 | 13 |
| **코어 / 상태머신 / 모션** | 4 | 3 | 5 | 4 | 16 |
| **통신 / 네트워크 / 스트림 / Modbus** | 2 | 4 | 7 | 2 | 15 |
| **주변장치 / 설정 / OTA / VFD** | 2 | 4 | 5 | 3 | 14 |
| **합계 (중복 통합)** | **11** | **16** | **21** | **10** | **58** |

> **가장 시급한 구조적 위험 Top 5**
> 1. **하드웨어 워치독(IWDG) 부재 / 무력화**: 비-OTA 빌드 완전 비활성, OTA 빌드 `TRIAL_BOOT`에서 `static bool iwdg_started = false`로 인해 앱 피딩이 no-op.
> 2. **Fault 핸들러 및 `mc_reset()` ISR 안전 출력 차단 누락**: HardFault/BusFault/NMI/`Error_Handler`가 출력을 끄지 않고 `while(1){}` 정지, `mc_reset()`도 스핀들/쿨런트를 즉시 끄지 않음.
> 3. **Telnet RX 백프레셔 시 RT 명령 드롭 + `pbuf` 누수 및 `telnet_accept()` NULL 역참조 HardFault**.
> 4. **통신 단절(`stream_disconnect`) 시 `STATE_JOG`만 취소**하고 `STATE_CYCLE`·호밍·스핀들·쿨런트는 계속 가동 + 코어 레벨 조그 데드맨 워치독 부재 + `CMD_JOG_CANCEL`이 `KINEMATICS_API` 없으면 무시됨.
> 5. **물리 안전 기본값 전면 `Off`** (부팅 시 `STATE_IDLE`, 리미트/호밍/조그 리미트/E-Stop 잠금 해제 금지 모두 `Off`), **OTA 무인증/무서명 및 스테이징 벡터 검증 버그**.

---

## 2. Critical (즉시 조치 필수)

### C-01. 하드웨어 워치독(IWDG/WWDG) 미동작 (비-OTA 비활성 + OTA 앱 피딩 no-op)
- **영역**: BSP / OTA / 워치독
- **위치**:
  - `src/bsp/Inc/stm32h7xx_hal_conf.h:63-67, 85`
  - `src/bsp/Src/ota_flash_stm32.c:114-144`
  - `src/plugins/ota/ota_meta.c:373-374`
  - `src/plugins/ota/ota_plugin.c:76-78, 107-111`
  - `src/bsp/Src/main.c:48-75`
- **위험 시나리오**: MCU가 무한 루프·SPI 스핀락 데드락·태스크 큐 손상 등으로 행(hang)에 빠지면 하드웨어 리셋이 발생하지 않아, `TIM5` 스텝 펄스·스핀들 PWM/릴레이·쿨런트 릴레이가 마지막 위험 상태로 무한 유지된다.
- **근본 원인**:
  - 비-OTA(`weact_mini_h743_6axis`)에서 `HAL_IWDG_MODULE_ENABLED`와 `HAL_WWDG_MODULE_ENABLED`가 모두 비활성.
  - OTA 빌드에서도 `stm32_enable_iwdg()`는 부트로더 `TRIAL_BOOT` 시점에만 호출되며, `ota_flash_stm32.c:116`의 `static bool iwdg_started = false;`가 바이너리별 RAM에 분리 존재하므로 앱으로 점프한 뒤 `stm32_feed_iwdg()`가 **no-op**이 된다(8초 내 `$OTA:CONFIRM`이 오지 않으면 무한 재부팅/롤백 루프).
- **권장 조치**:
  - 모든 산업용 빌드에서 `HAL_IWDG_MODULE_ENABLED`를 무조건 활성화하고 `main.c` 초기에 `IWDG1` 시작(일반 운용 1~2초, 플래시 소거/부트로더 복사 구간 별도 여유).
  - 워치독 피딩은 **메인 포그라운드 루프에서만** 수행(ISR/SysTick 금지).
  - `stm32_feed_iwdg()`는 프로세스 로컬 `iwdg_started` 플래그에 의존하지 않고 하드웨어 `IWDG1`을 직접 리프레시.

### C-02. Fault 핸들러 및 `Error_Handler`가 안전 출력 차단 없이 무한 정지
- **영역**: BSP / 예외 처리
- **위치**:
  - `src/bsp/Src/stm32h7xx_it.c:73-147` (`NMI_Handler`, `HardFault_Handler`, `MemManage_Handler`, `BusFault_Handler`, `UsageFault_Handler`)
  - `src/bsp/Src/main.c:330-335` (`Error_Handler`)
  - `src/bsp/Src/bootloader_main.c:71-75` (`Error_Handler`)
- **위험 시나리오**: HardFault·BusFault·MemManageFault·UsageFault·NMI·클럭 초기화 오류 발생 시 빈 `while(1){}`에 갇힌다. Cortex-M7 Fault 핸들러에서는 인터럽트조차 마스킹되지 않아 `SPINDLE_ENABLE`(PB1), `SPINDLE_DIR`(PB0), `COOLANT`(PC4), `AUX`(PC5), `TIM3` PWM, `TIM5` 스텝 타이머가 계속 활성 상태로 남을 수 있다.
- **권장 조치**: 모든 Fault 핸들러와 `Error_Handler` 진입 직후 실행할 공용 `bsp_force_safe_outputs()`(ITCMRAM/인라인)를 구현:
  1. `__disable_irq()`
  2. `STEPPER_TIMER` `CR1`/`DIER` 및 `TIM3` `BDTR`/`CCER`/`CCR4`/`CR1` 즉시 차단
  3. 릴레이 4채널(극성 반영) 및 모든 `STEP` 핀을 비활성 안전 상태로 강제 출력
  4. Fault 원인을 백업 SRAM/RTC BKP 레지스터에 기록 후 `NVIC_SystemReset()`.

### C-03. W5500 크리티컬 섹션의 비원자적·무제한 스핀락(데드락 위험)
- **영역**: BSP / W5500 드라이버
- **위치**: `src/bsp/Src/w5x00_ll_driver.c:39, 61-71`
- **위험 시나리오**: `while(spin_lock); spin_lock = true;`에 타임아웃도 IRQ 차단도 없다. 메인 루프가 락을 잡은 상태에서 인터럽트(`EXTI15_10` `SPI_IRQ` PD10 등)가 W5500 코드로 재진입하면 영구 데드락이 발생한다.
- **권장 조치**: `__get_PRIMASK()` / `__disable_irq()` / `__set_PRIMASK()` 기반 임계영역으로 교체하거나 ISR 내 W5500 SPI 재진입을 제거.

### C-04. Telnet RX 백프레셔 시 RT 안전 명령 드롭 및 lwIP `pbuf` 풀 고갈
- **영역**: 통신 / Telnet
- **위치**: `src/plugins/networking/telnetd.c:329-379` (`:342`), `src/plugins/networking/wiznet/lwipopts.h:57`
- **위험 시나리오**: RX 버퍼가 차서 `session->packet.p != NULL`인 상태에서 후속 TCP 패킷이 도착하면 `telnet_recv()`가 `else if(session->packet.p == NULL)`을 건너뛰고 `ERR_OK`를 반환한다. 이때 `pbuf_free(p)`도 `tcp_recved()`도 RT 명령 추출도 하지 않으므로, `PBUF_POOL_SIZE = 24`가 24패킷 만에 고갈되어 **`CMD_RESET`, `CMD_FEED_HOLD`, `CMD_JOG_CANCEL` 및 Keepalive까지 전면 마비**된다.
- **권장 조치**: `session->packet.p != NULL`일 때도 수신 `pbuf`에서 RT 명령(`0x18`, `!`, `0x85` 등)을 즉시 스캔·처리하고, 버퍼 공간이 없으면 `ERR_MEM`을 반환(또는 상한 내 `pbuf_cat()`)하여 누수를 차단.

### C-05. `telnet_accept()` 확정적 NULL 역참조(`tcp_abort(NULL)`) HardFault
- **영역**: 통신 / Telnet
- **위치**: `src/plugins/networking/telnetd.c:418-429` (`:424`)
- **위험 시나리오**: `:418`에서 `if(session->pcb) return ERR_CONN;` 이후에 도달하므로 `:424` 시점에 `session->pcb`는 항상 `NULL`이다. 링크 블립 등으로 `telnet_server.link_lost == true`인 상태에서 클라이언트가 접속하면 `tcp_abort(NULL)`로 HardFault가 발생한다.
- **권장 조치**: `if(telnet_server.link_lost)` 분기에서 `if(session->pcb) tcp_abort(session->pcb);`로 보호하고 `pcb` 정리 순서를 바로잡는다.

### C-06. 활성 스트림 단절(`stream_disconnect`) 시 `STATE_JOG`만 취소하고 본가공/스핀들 유지
- **영역**: 코어 / 스트림 (교차 확인)
- **위치**: `src/grbl/stream/stream.c:353, 385, 531-535`
- **위험 시나리오**: 이더넷 케이블 분리·TCP Keepalive 만료·RST·호스트 PC 크래시로 활성 Telnet 스트림이 끊겨도 `stream_select()`는 `protocol_cancel_jog()`만 호출한다. `STATE_CYCLE` 모션, 호밍, 스핀들, 쿨런트는 제어 PC 없이 무인으로 계속 가동된다.
- **권장 조치**: 의도적 SD 카드 무인 실행(`stream_is_file()`)을 제외한 활성 호스트 스트림 단절 시 즉시 안전 정지(정책 선택: `EXEC_FEED_HOLD` + 스핀들 정지, 또는 `mc_reset()` + 통신 단절 알람) 수행.

### C-07. 코어 레벨 조그 데드맨 워치독(`STATE_JOG`) 부재
- **영역**: 코어 / 조그 안전
- **위치**: `src/grbl/core/protocol.c`, `src/grbl/core/grbllib.c`
- **참고**: 현재 `TELNETD_JOG_RX_TIMEOUT_MS = 1500U`(`telnetd.c:59-61, 479-485`)가 Telnet 플러그인에만 존재한다. UART/MPG 등 다른 스트림이나 `telnetd` RX 병목(C-04) 상황에서는 코어 단의 최후 방어선이 없다.
- **위험 시나리오**: 호스트가 TCP 연결을 유지한 채 프리징(FIN/RST 없음)되면 연속 조그(`$J=`)가 기계 충돌까지 계속 이동할 수 있다.
- **권장 조치**: 코어(`protocol_exec_rt_system()` 또는 systick 태스크)에 clock-wrap 안전한 `STATE_JOG` RX 데드맨 타이머를 추가해 만료 시 무조건 `protocol_cancel_jog()` 호출.

### C-08. `CMD_JOG_CANCEL` (0x85)이 `KINEMATICS_API` 미정의 시 활성 조그를 취소하지 못함
- **영역**: 코어 / 조그 안전
- **위치**: `src/grbl/core/protocol.c:934-945`
- **위험 시나리오**: `weact_mini_h743_6axis`에는 `KINEMATICS_API`가 정의되어 있지 않다. `#ifdef KINEMATICS_API`로 감싸진 `if(state_get() & STATE_JOG) system_set_exec_state_flag(EXEC_MOTION_CANCEL);`가 컴파일에서 제외되어, 스트림의 `cancel_read_buffer()` 구현에 따라 이미 큐잉/실행 중인 조그가 목표 지점까지 그대로 이동할 수 있다.
- **권장 조치**: `#ifdef KINEMATICS_API` 가드를 제거하고 `CMD_JOG_CANCEL` 수신 시 `STATE_JOG`에서 무조건 `EXEC_MOTION_CANCEL`을 설정(또는 `protocol_cancel_jog()` 직접 호출).

### C-09. `mc_reset()` (ISR 경로)에서 스핀들·쿨런트 즉시 차단 누락
- **영역**: 코어 / 모션 / 비상정지
- **위치**: `src/grbl/motion/motion_control.c:1165-1197` (비교: `src/grbl/core/protocol.c:474-480, 530-535`)
- **위험 시나리오**: `PD5` E-Stop, `CMD_RESET`(`0x18`), 하드 리미트 발생 시 `mc_reset()`은 `st_go_idle()`로 스텝만 멈추고 스핀들/쿨런트 정지는 포그라운드 `protocol_exec_rt_system()`으로 미룬다. 포그라운드가 W5500 SPI·Modbus 대기 등으로 블로킹된 상태라면 스핀들과 쿨런트가 계속 켜져 있다.
- **권장 조치**: `mc_reset()` 내부에 ISR-safe 하드웨어 즉시 차단 훅(예: `hal.emergency_stop()`으로 PB1/PB0/PC4/PC5 및 TIM3 PWM 즉시 비활성화)을 추가하고, Modbus/상태 정리는 포그라운드에서 후속 처리.

### C-10. 핵심 안전 설정 기본값이 전면 `Off` (부팅 즉시 `STATE_IDLE`)
- **영역**: 코어 / 기본 설정
- **위치**:
  - `src/grbl/core/config.h:425` (`HARD_LIMIT_FORCE_STATE_CHECK Off`)
  - `src/grbl/core/config.h:879` (`DEFAULT_FORCE_INITIALIZATION_ALARM Off`)
  - `src/grbl/core/config.h:1049` (`DEFAULT_SOFT_LIMIT_ENABLE Off`)
  - `src/grbl/core/config.h:1064` (`DEFAULT_HARD_LIMIT_ENABLE Off`)
  - `src/grbl/core/config.h:1067` (`DEFAULT_CHECK_LIMITS_AT_INIT Off`)
  - `src/grbl/core/config.h:1539` (`DEFAULT_HOMING_ENABLE Off`)
  - `src/grbl/core/config.h:1561` (`DEFAULT_HOMING_INIT_LOCK Off`)
  - `src/grbl/core/config.h:1607` (`DEFAULT_HOMING_OVERRIDE_LOCKS Off`)
  - `src/grbl/core/config.h:1808` (`DEFAULT_SOFT_LIMIT_PROBE_CYCLES Off`)
  - `src/grbl/core/config.h:1947` (`DEFAULT_JOG_LIMIT_ENABLE Off`)
  - `src/grbl/core/config.h:2170` (`DEFAULT_NO_UNLOCK_AFTER_ESTOP Off`)
- **위험 시나리오**: 초기 보드나 `$RST=*` 이후 전원 투입 시 리미트·호밍·초기 알람 잠금·E-Stop 잠금 해제 금지 없이 바로 `STATE_IDLE`로 진입한다.
- **권장 조치**: 산업용 기본값으로 오버라이드(`DEFAULT_FORCE_INITIALIZATION_ALARM On`, `DEFAULT_CHECK_LIMITS_AT_INIT On`, `DEFAULT_NO_UNLOCK_AFTER_ESTOP On`, `DEFAULT_HARD_LIMIT_ENABLE On` 등).

### C-11. OTA 무인증/무서명/다운그레이드 허용 + 스테이징 벡터 검증 주소 버그
- **영역**: OTA / 보안 / 부트로더
- **위치**:
  - `src/plugins/ota/ota_protocol.c:178-323`
  - `src/bsp/Src/ota_flash_stm32.c:148-159`
  - `src/plugins/ota/ota_meta.c:273`
- **위험 시나리오**:
  1. 인증 없는 LAN 클라이언트가 Telnet 8887로 `$OTA:BEGIN`/`DATA`/`APPLY`를 보내 임의 펌웨어 플래시 또는 구버전 다운그레이드가 가능하다(SHA-256/CRC-32는 전송자 제공 해시 대비 무결성만 확인).
  2. `stm32_validate_app_vector(OTA_STAGING_ADDR)`가 벡터 읽기 주소(`0x08160000`)와 `Reset_Handler` 링크 주소 범위(`OTA_ACTIVE_ADDR` = `0x08020000..0x080A0000`)를 혼동해 **정상 스테이징 이미지도 거부**한다.
- **권장 조치**: Ed25519/ECDSA 서명 검증(부트로더 내 공개키 고정), 물리 아밍/인증 세션, 버전 다운그레이드 방지 추가. `stm32_validate_app_vector()`에서 벡터 읽기 주소와 링크 기준 주소를 분리.

---

## 3. High (단기 조치 필수)

| ID | 영역 | 위치 | 요약 및 위험 | 권장 조치 |
| :--- | :--- | :--- | :--- | :--- |
| **H-01** | BSP | `main.c:167-325`, `system_stm32h7xx.c:200` | **CSS/PVD/BOR 감시 부재**: 25MHz HSE 크리스탈 고장(`HAL_RCC_EnableCSS()` 미호출) 및 전원 드롭(PVD/BOR 미확인) 시 안전 정지 없음. | `HAL_RCC_EnableCSS()` 활성화 + `NMI_Handler` 안전 차단, PVD 인터럽트 및 BOR 옵션바이트 검증. |
| **H-02** | BSP | `driver.c:2365-2387`, `weact_h743_map.h:106-114` | **릴레이/스텝 GPIO 초기화 글리치 및 극성 위험**: 부트로더/`main()`/`delay_ms(100)` 동안 핀이 Hi-Z 플로팅. `PinGroup_AuxOutput`, `StepperStep/Dir`은 `HAL_GPIO_Init()` 전 `ODR`/`BSRR` 안전 프리로드 없음(Active-LOW 릴레이 시 순간 ON). | 부트로더·`main()`·`driver_setup()`에서 `HAL_GPIO_Init()` 전 비활성 `BSRR` 선적재 + 하드웨어 풀업/풀다운 명시. |
| **H-03** | BSP | `weact_h743_map.h`, `driver.c:482-531, 1058-1066` | **`STEPPERS_ENABLE_PIN` 미정의 및 `stepperGoIdle()` 미완전**: SW로 드라이브 전기를 끊을 수 없음. `stepperGoIdle()`이 `TIM_DIER_CC1IE/CC2IE`와 `CR1 CEN`을 끄지 않음. | 하드와이어드 안전 릴레이로 드라이브 Enable/전원 차단 확인 + `stepperGoIdle()`에서 `CC1IE/CC2IE`, `CEN`, pending 플래그 정리. |
| **H-04** | BSP | `driver.c:2112-2142, 2393, 2777, 3097-3100` | **모든 EXTI 우선순위 `0` (SysTick `15` 고갈 위험) + 리미트 디바운스 비활성**: 노이즈/채터링 시 `SysTick`/`HAL_GetTick()`과 메인 루프 기아. | 우선순위 계층화(`STEPPER_TIMER=0`, E-Stop/Limit=`1`, 기타/SPI_IRQ=`2`), PC817 특성에 맞는 디바운스/RC 필터 검증. |
| **H-05** | BSP | `driver.c:2734-2735`, `i2c.c:171-178`, `spiflash.c:152-177` | **무제한 블로킹 루프**: 시리얼 연결 실패 시 `while(true);`, `i2c.c` `HAL_I2C_ErrorCallback` 부재로 `await_rx` 영구 대기 가능, `spiflash.c` 틱 롤오버 버그 및 반환값 무시. | `HAL_I2C_ErrorCallback`+타임아웃 추가, `(uint32_t)(now - start) >= timeout` 수정, `driver.c` 무한 대기 대신 안전 출력+리셋. |
| **H-06** | 코어 | `system.c:450-492`, `grbllib.c:490-491` | **`$X`가 위험 상태에서 잠금 해제 허용**: `STATE_ESTOP`을 `STATE_ALARM`으로 강등, `disable_lock()`이 `no_unlock_after_estop`에도 `STATE_ESTOP` 해제 가능, `motor_fault`/리미트(`check_at_init=Off` 시)/프로브 보호 체크 누락. | `no_unlock_after_estop` 시 `$X` 차단, `motor_fault`·활성 리미트·`probe_triggered` 상시 검증. |
| **H-07** | 코어 | `system.c:767-796` | **`$N0=`/`$N1=`가 `STATE_ALARM`/`STATE_ESTOP`에서 임의 G-code 실행**: `gc_execute_block(block)` 직접 호출로 프로토콜 잠금(`protocol.c:280`) 우회. | `STATE_ALARM`/`STATE_ESTOP`에서는 `gc_execute_block()` 실행 금지(문법 검사만 허용 또는 `STATE_IDLE`/`CHECK_MODE`로 제한). |
| **H-08** | 코어 | `machine_limits.c:612-624`, `state_machine.c:314-323` | **`feed_hold_disable` 시 `limits_soft_check()` 무한 루프**: 내부 소프트 리미트 정지 요청(`EXEC_FEED_HOLD`)이 `M49` 등에 막혀 `while(state_get() != STATE_IDLE)` 대기. | `sys.flags.soft_limit` 시 `feed_hold_disable` 무시(또는 즉시 `EXEC_MOTION_CANCEL_FAST`/`mc_reset()`). |
| **H-09** | 통신 | `wiznet/port/w5x00_lwip.c:174-201` | **W5500 `tx_frame[1542]` 바운드 체크 누락 및 `send_lwip()` 에러 무시**: pbuf 체인 복사 오버플로 및 송신 실패 시 `ERR_OK` 반환. | `tot_len + q->len > sizeof(tx_frame)` 시 `ERR_BUF`, 송신 실패 시 `ERR_IF` 반환. |
| **H-10** | 통신 | `stream_file.c:52-75` | **파일 읽기 오류를 정상 EOF로 오인**: `vfs_read() != 1` 시 가짜 `ASCII_LF`+`ASCII_EOF`를 방출해 **잘린 불완전 G-code 라인이 실행**되고 정상 완료 처리됨. | `vfs_eof()`/`vfs_errno` 확인 후 읽기 실패 시 부분 라인 폐기 + 즉시 알람/Feed Hold. |
| **H-11** | 통신 | `telnetd.c:394-459`, `discovery.c:33-89` | **무인증 원격 제어(Telnet 8887) 및 UDP Discovery 정보 노출**: LAN 내 누구든 모션/스핀들/`$X`/설정 변경 가능. | 산업용 망 분리 권고, 선택적 IP/CIDR 허용목록 추가, 운영 빌드에서 `DISCOVERY_ENABLE` 비활성 또는 서브넷 제한 검토. |
| **H-12** | 통신 | `modbus_rtu.c:165-179, 240-264, 302-347` | **Modbus RTU 블로킹이 `EXEC_RESET`/E-Stop 무시 & `ModBus_TX` 타임아웃 없음 & 비동기 큐 가득 참 시 스핀들 OFF 유실 가능**. | `ModBus_TX` 타임아웃 및 `EXEC_RESET` 즉시 탈출 추가, 스핀들 정지 명령 우선 슬롯/플러시 경로 확보, 연속 타임아웃 알람 연동. |
| **H-13** | 스핀들 | `spindle_control.c:811-824` | **비램핑 스핀들 CW↔CCW 직결 역회전**: `ramp_up == false`일 때 `M3`→`M4` 직접 명령 시 정지/감속 대기 없이 방향 핀 즉시 반전. | 비레이저 모드에서 회전 중 방향 전환 시 강제 정지+`off_delay` 또는 인터록 알람 발생. |
| **H-14** | OTA | `ota_plugin.c:35-46, 98-100`, `ota_protocol.c:105-114, 309-330` | **OTA 사전 안전 조건 불완전**: 활성 스핀들 1개만 확인(`spindle_is_on()` 미사용), 쿨런트 상태 미확인, 재부팅 전 강제 스핀들/쿨런트 OFF 미수행. | `is_ready_for_ota()`에서 `spindle_is_on() == false` 및 `coolant == 0` 확인, 재부팅 직전 전체 스핀들/쿨런트/스텝 강제 OFF. |
| **H-15** | 설정 | `settings.c:722-729, 2187-2251, 2331-2332, 2385-2388` | **핵심 모션/스핀들 설정 바운드 미검증 & `sanity_check()` 0 나누기**: `steps_per_mm`, `max_rate`, `accel`, `max_travel`, `rpm_min/max`에 min/max 없음, `validate_pulse_width()` 주석 처리됨. | 유한 양수 min/max 바운드 지정, `rpm_max >= rpm_min`, `steps_per_mm > 0 && isfinite()` 검증, `validate_pulse_width()` 복원. |
| **H-16** | 툴체인 | `tool_change.c:113-114, 326, 614-628` | **툴체인지 프로브 초기화 순서 버그 & 리트랙트 클램프 누락**: `plan_data.condition.probing_toolsetter` 설정 후 `plan_data_init()`이 0으로 덮어씀. 2차 프로브 타깃이 `work_envelope.min` 미클램프, 도어 체크 주석 처리. | `plan_data_init()` 선행 호출, 타깃 클램프 추가, 도어 체크 복원. |

---

## 4. Medium (계획 조치 권장)

| ID | 영역 | 위치 | 요약 | 권장 조치 |
| :--- | :--- | :--- | :--- | :--- |
| **M-01** | BSP | `spi.c:151-161, 386, 395, 428, 496` | 비-DMA SPI 1000ms 블로킹 타임아웃 및 `HAL_StatusTypeDef` 반환값 무시. | 타임아웃 단축(10~50ms) 및 실패 시 W5500 복구/링크다운 처리. |
| **M-02** | BSP | `pwm.c:76-78, 202-233`, `driver_spindles.c:130-183` | `TIM3` 비-BDTR 환경에서 `spindle_off()` 호출 시 일부 경로(`spindleSetSpeed`, `spindleSetStateVariable` rpm=0)에서 `pwm_off()` 미호출. | `spindle_off()` 호출 경로에서 `pwm_off()` 일괄 보장(오버드라이브 예외 제외). |
| **M-03** | BSP | `flash.c:42-98` | `memcpy_to_flash()` 섹터 경계 검증 누락, D-Cache invalidate 누락, 32바이트 미정렬 버퍼. | 32바이트 정렬, 섹터 경계 검증, `SCB_InvalidateDCache_by_Addr()` 추가. |
| **M-04** | BSP | `bootloader_main.c:14-65` | 부트로더 구간 GPIO 안전 상태 미설정, 초기 IWDG 미기동, `NO_VALID_APP` 시 진단 출력 없음. | 부트로더 시작 즉시 안전 GPIO 설정 및 IWDG 활성화. |
| **M-05** | 코어 | `machine_limits.c:662-672` | 미호밍 축은 소프트 리미트 체크를 조용히 건너뜀(6축 중 일부만 호밍 시 A/B/C 무방비). | 전체 설정 축 호밍 완료 전 모션 제한 또는 미호밍 알람 정책 검토. |
| **M-06** | 코어 | `protocol.c:557`, `machine_limits.c:292, 444` | `STATE_HOMING` 및 `limits_pull_off()`에서 `EXEC_STOP` 무시. | `rt_exec_states`에 `EXEC_STOP` 포함 및 `mc_reset()`+알람. |
| **M-07** | 코어 | `machine_limits.c:575-601` | `limits_go_home()` 오토스퀘어 조기 에러 반환 시 하드 리미트 비활성 상태 유지(상위 호출자에 의존). | 에러 반환 경로에서도 `hal.limits.enable()` 복원. |
| **M-08** | 코어 | `stepper.c:1380-1415` | `st_prep_buffer()`의 `cycles` 계산 시 `inv_rate <= 0`/`NaN`/최소 주기 하한 클램프 누락(타이머 인터럽트 스톰 위험). | `isnan`/비양수 차단 및 `[min_cycles, max_cycles]` 클램프. |
| **M-09** | 코어 | `stepper.c:468, 499-500, 588, 733` | 스텝 ISR 내부 `static uint32_t cycles_per_tick` 캐시가 `st_reset()`에서 초기화되지 않음. | 모듈 스코프로 이동 후 `st_reset()`에서 `0`으로 초기화. |
| **M-10** | 통신 | `telnetd.c:333-340` | `telnet_recv()`에서 `session == NULL`일 때 `telnet_close_conn(NULL, pcb)` 호출로 NULL 역참조. | `if(session)` 가드, else `tcp_abort(pcb)`. |
| **M-11** | 통신 | `telnetd.c:464-465` | `tx_len`/`txbuf`가 static이라 세션 종료/재연결 시 이전 세션 잔여 바이트 누출. | `sessiondata_t` 멤버로 이동하고 종료/수락 시 초기화. |
| **M-12** | 통신 | `telnetd.c:566-569, 597-603` | `telnetd_close_connections()`가 PCB를 닫지 않음; 링크다운 시 `tcp_close()`(FIN 대기) 사용. | PCB 동시 종료 및 링크다운 시 `tcp_abort()` 사용. |
| **M-13** | 통신 | `modbus_rtu.c:165-179` | RS-485 DE/RE 해제 시 SW 버퍼 기준 체크(하드웨어 `TC` 전 마지막 바이트/CRC 절단 가능). | UART 드라이버 `TC` 완료 보장 후 방향 전환. |
| **M-14** | 통신 | `stream.c:220-226` | `stream_await_tx_clear()`에 타임아웃 및 `EXEC_RESET` 탈출 없음. | 유한 타임아웃 + `EXEC_RESET` 시 중단. |
| **M-15** | 통신 | `stream.c:423-427, 683-699, 818-869` | MPG 모드 해제/새 클라이언트 강제 전환 시 활성 조그 미취소; MPG `$` 명령 버퍼 128B 랩핑 절단. | 모드 해제/전환 시 `STATE_JOG` 취소, 오버플로 시 버퍼 폐기/거부. |
| **M-16** | 통신 | `modbus_rtu.c:254, 282-289, 317, 492`, `modbus.c:189-248` | `callbacks` NULL 역참조, `tx_length < 2` 언더플로, `STATE_IDLE` 열거형 오사용, `stats.no_rx` `&=` 버그, `adu[2]` 미검증, 전역 콜백 비재진입. | NULL/길이 검증, `ModBus_Idle` 사용, `stats.no_rx` 수정, 재진입 방지. |
| **M-17** | 스핀들 | `spindle_control.c:900-916, 981 vs 1003` | `spindle_set_state_wait()` `uint16_t delay` 오버플로(`>65335ms` 무한 대기); `spindle_is_on()`이 `N_ENA_SPINDLE` 대신 `N_SYS_SPINDLE` 순회. | `uint32_t delay` 및 `N_ENA_SPINDLE` 통일. |
| **M-18** | OTA | `ota_meta.c:83, 136-148` | 메타데이터 512슬롯 가득 참 시 전체 섹터 소거 후 기록(정전 시 롤백 해시 영구 유실), `seq` 32비트 랩 미처리. | 듀얼 핑퐁 섹터(copy-before-erase) 및 wrap-safe 시퀀스 비교. |
| **M-19** | 주변장치 | `sleep.c:77` | `sys.flags.auto_reporting` 활성 시 슬립 타임아웃 비활성 + 스핀들 0번만 체크. | `auto_reporting`과 분리, `spindle_is_on()` 사용. |
| **M-20** | 설정 | `nvs_buffer.c:274`, `settings.c:2255-2263` | 부팅 시 버전 바이트만 체크; CRC 실패 복구 후 하드 알람 없이 보드 기본값으로 복귀. | CRC 복구 직후 안전 확인 알람(`Alarm_HomingRequired`/`Alarm_Boot`) 강제. |
| **M-21** | VFD | `modvfd.c:71, 178, 183`, `huanyang.c:202-231` | `in_divider`/`out_divider` 0 나누기 미검증; `vfd_failed()` 시 하드웨어 릴레이/Enable 차단 없음. | 분모 `> 0` 검증 및 `Alarm_ModbusException` 시 하드웨어 차단 연동. |

---

## 5. Low (코드 위생 / 잠재 결함)

| ID | 영역 | 위치 | 요약 |
| :--- | :--- | :--- | :--- |
| **L-01** | BSP | `ioports.c:45-55`, `ioports_analog.c:199-213` | Aux PWM off 시 `TIM_BDTR_MOE` 해제 대신 세트하고 `always_on` 양 분기가 동일하게 `*pwm->ccr = 0`. |
| **L-02** | 코어 | `protocol.c:486, 975-978`, `grbllib.c:457-460` | `CMD_SOFT_ESTOP`이 물리 핀처럼 래치되지 않고 단일 `CMD_RESET`으로 해제됨(정책 명시 필요). |
| **L-03** | 코어 | `motion_control.c:996-997` | `mc_line()` 중단 시 `hal.probe.configure(false, false)` 및 `on_probe_completed()` 누락. |
| **L-04** | 코어 | `stepper2.c:88-100` | `st2_reset()`이 `step_inject_timer`를 즉시 정지하지 않고 다음 IRQ 대기. |
| **L-05** | 코어 | `motion_control.c:803-818` | `mc_jog_execute()`가 `target_validated = target_valid = On`을 무조건 설정(신규 경로 추가 시 취약). |
| **L-06** | 통신 | `networking.h:59-61`, `telnetd.c:295-305` | `SOCKET_TIMEOUT = 0` (TCP Keepalive에만 의존). |
| **L-07** | 통신 | `stream.c:537`, `ssdp.c:150-175` | `stream_close()` NULL 체크 누락; 비활성 `ssdp.c`의 무제한 `sprintf`. |
| **L-08** | 주변장치 | `pid.c:65-78` | (코어 미참조) `sample_rate == 0` 0 나누기 및 `i_max_error == 0` 시 적분 와인드업 무제한. |
| **L-09** | 프로브 | `probe.c:51, 75-92` | IRQ 등록 실패 시 `probe_state.triggered = Off`로 조용히 초기화. |
| **L-10** | 보드 | `weact_h743_map.h:132-136`, `driver.c:1768-1792` | `COOLANT_MIST`(`M7`) 물리 출력 미할당(단일 Flood 릴레이 통합). UI/인터록 명시 필요. |

---

## 6. 확인된 기존 안전장치 (Verified Good)

- **E-Stop 물리 핀 기본 활성**: `COMPATIBILITY_LEVEL=0` → `ESTOP_ENABLE=1` (`config.h:104`, `driver_opts.h:272-274`). `PD5` E-Stop/HardLimit/SoftLimit/MotorFault 시 `sys.blocking_event` 래치 및 핀 해제 전 재개 차단(`protocol.c:484-518`).
- **W5500 링크다운/Keepalive/조그 타임아웃**: 200ms PHY 링크 폴링(`enet.c:309-344`), `LWIP_TCP_KEEPALIVE=1` (~3초 감지, `lwipopts.h:69-80`), `TELNETD_JOG_RX_TIMEOUT_MS = 1500U`(`telnetd.c:59-61`), 단일 클라이언트 잠금(`telnetd.c:418-419`).
- **W5500 송수신 보호**: `send_lwip()` 100ms 타임아웃, `recv_lwip()` 손상 패킷 헤더 드롭/플러시(`w5x00_lwip.c:45-163`), `spi_wait_dma_ready()` 100ms 타임아웃+Abort(`spi.c:147-161`).
- **OTA 플래시 영역 격리**: 앱 런타임에서 부트로더/Active/Backup/NVS 백업 섹터 쓰기·소거 차단(`ota_flash_stm32.c:46-52, 76-82`), D-Cache 유지보수, 청크별 CRC-32·RFC 4648 Base64·전체 슬롯 SHA-256 및 `OTA_MAX_ATTEMPTS = 3` 롤백.
- **EXTI 라인 충돌 컴파일 타임 방지**: `driver.c:83-85` `#error` 및 `weact_h743_map.h`의 전 핀 고유 EXTI 할당.
- **모션/오버라이드/설정 기본 잠금**: 오버라이드 범위 클램프(`planner.c:308-328, 769-785`), 호밍 후 풀오프 실패 감지(`machine_limits.c:452-454`), `spindle_all_off(true)` 즉시 정지(`spindle_control.c:975-994`), RPM 클램프(`spindle_control.c:955-968`), 실행 중 `$x=val` 변경 차단(`system.c:1200`).
- **원자적 비트/플래그 연산**: `driver.c:1810-1848` (`PRIMASK` 저장/복구), `system.h:349-350`.

---

## 7. 권장 조치 로드맵

1. **Phase 1 — 즉시(Hard Fail-Safe / 크래시 차단)**
   - `C-01` IWDG 전 빌드 상시 활성화 + `ota_flash_stm32.c` 앱 피딩 수정
   - `C-02` `bsp_force_safe_outputs()` Fault/`Error_Handler` 적용
   - `C-03` `w5x00_ll_driver.c` 스핀락 → IRQ 마스크 임계영역 교체
   - `C-04`, `C-05` `telnetd.c` `pbuf` 누수/RT 드롭 및 `tcp_abort(NULL)` 수정
   - `C-08` `CMD_JOG_CANCEL`의 `#ifdef KINEMATICS_API` 제거
   - `C-09` `mc_reset()` 내 ISR-safe 스핀들/쿨런트 즉시 차단 훅 추가
   - `C-11` `stm32_validate_app_vector()` 스테이징 주소 검증 버그 수정
2. **Phase 2 — 단기(운용 안전 / 인터록 강화)**
   - `C-06`, `C-07` `stream_disconnect` 안전 정지 정책 + 코어 `STATE_JOG` 데드맨 워치독
   - `C-10` 산업용 안전 기본값(`FORCE_INITIALIZATION_ALARM`, `NO_UNLOCK_AFTER_ESTOP`, `CHECK_LIMITS_AT_INIT` 등) 적용
   - `H-02`, `H-03`, `H-04` 릴레이 프리로드, `stepperGoIdle()` 완전 정지, EXTI 우선순위 계층화
   - `H-06`, `H-07`, `H-08` `$X`·`$N`·소프트리미트 우회/무한루프 차단
   - `H-09`, `H-10`, `H-12` W5500 TX 바운드 체크, 파일 읽기 오류 알람, Modbus 타임아웃/우선 정지
   - `H-13`, `H-14`, `H-15`, `H-16` 스핀들 역회전 인터록, OTA 사전 조건, 설정 바운드/`validate_pulse_width()`, 툴체인지 버그
3. **Phase 3 — 중기(보안 / 고신뢰성)**
   - `C-11`(서명/인증/다운그레이드 방지), `H-11`(네트워크 인증/ACL)
   - `H-01`(CSS/PVD/BOR), `M-18`(OTA 듀얼 핑퐁 메타데이터)
   - 나머지 `M-*` / `L-*` 항목 순차 정리 및 실보드 Fail-Safe 재현 테스트(단선·프리징·리셋·E-Stop·HardFault 주입)

---

## 8. 조치 완료 이력 (2026-12-30)

| 단계 | 커밋 | 반영 항목 | 검증 |
| :--- | :--- | :--- | :--- |
| **Phase 1** | `aa43e41` | `C-01`, `C-02`, `C-03`, `C-04`, `C-05`, `C-08`, `C-09`, `C-11`(벡터 검증 버그), `M-10` | `ctest` 3/3, 시나리오 4/4, 펌웨어 3종 빌드 성공 |
| **Phase 2** | `5ff97f7` | `C-06`, `C-07`, `H-02`, `H-04`, `H-06`, `H-07`, `H-08`, `H-09`, `H-10`, `H-12`, `H-13`, `H-14`, `H-15`, `H-16` | `ctest` 3/3, 시나리오 4/4, 펌웨어 3종 빌드 성공 |
| **Phase 3** | `a4c4bf6` | `C-10`(타깃 한정 기본값 3종), `H-01`(CSS), `M-01`, `M-04`, `M-06`, `M-08`, `M-09`, `M-12`, `M-14`, `M-17`, `M-19`, `M-21` | `ctest` / 시나리오 / 펌웨어 3종 빌드 성공 |
| **Phase 4** | (본 커밋) | `H-05`(I2C 에러콜백·타임아웃, SPIFlash 틱 롤오버), `H-11`(선택적 IPv4 CIDR 허용목록 `TELNETD_ALLOW_IP/MASK`), `M-02`(`pwm_off` 일괄 보장), `M-03`(NVS 플래시 경계·32B 정렬·D-Cache 무효화), `M-07`(오토스퀘어 조기 에러 시 리미트 복원), `M-15`(MPG 해제 시 조그 취소), `M-18`(메타데이터 32비트 시퀀스 wrap-safe 비교) | `ctest` 5/5, 시나리오 6/6, 펌웨어 빌드 성공 |

> **남은 하드웨어 / 현장 시운전 항목**:
> - `H-03` 공용 `STEPPERS_ENABLE`(`PE6`) 할당 및 `bsp_kill_outputs_isr()` 즉시 차단 완료 — 실기계 배선 시 하드와이어드 안전 릴레이(E-Stop → 컨택터/STO) 연동 확인
> - `C-10` 잔여 현장 시운전 설정(`$20` 소프트 리미트, `$21` 하드 리미트, `$22` 호밍) *(실기계 배선 완료 후 확정)*
>
> *(결정 완료/종결)*:
> - `C-11`: GPLv3 라이선스 원칙 및 사용자 롤백 권리 보장을 위해 서명·다운그레이드 차단 제외 *(스테이징 벡터 검증 버그 수정, SHA-256/CRC-32 무결성 검증, 안전 인터락 유지)*
> - `H-11`: 기본 비활성 유지 *(로컬/직결 LAN 환경은 네트워크/VLAN 책임; 필요 시 `TELNETD_ALLOW_IP`/`TELNETD_ALLOW_MASK` 빌드 플래그 사용)*
> - `M-18`: 현행 단일 128 KB 섹터 + `IDLE` 선제 컴팩션 + 32비트 wrap-safe 시퀀스 비교 유지 *(STM32H743 2 MB 내부 16섹터 모두 할당 완료)*
> - `H-01`: CSS 활성화 완료 + `FLASH->OPTSR_CUR` BOR 레벨 읽기 전용 `$DIAG` 출력 추가 *(옵션바이트 쓰기/PVD 오탐 리셋 방지)*
