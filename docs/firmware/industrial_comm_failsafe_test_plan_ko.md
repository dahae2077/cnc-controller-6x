# 산업용 통신 Fail-Safe 테스트 계획서

- **작성 일자**: 2026-12-30
- **대상 저장소**: `cnc-controller-6x` (`weact_mini_h743_6axis`)
- **관련 문서**: [`industrial_safety_audit_ko.md`](industrial_safety_audit_ko.md)
- **목적**: 실제 가공 현장에서 발생하는 이더넷·TCP·직렬(RS-485/UART)·스트림·프로토콜 이상 상황에서 컨트롤러가 **기계 파손 및 인명 사고 없이 안전 상태(축 정지·스핀들/쿨런트 차단·알람 유지)로 수렴**하는지 검증한다.

## 0. 대상 시스템 통신 파라미터 (기준선)

| 항목 | 현재 구현 값 | 근거 위치 |
| :--- | :--- | :--- |
| 이더넷 제어 포트 | W5500 `MACRAW` + lwIP (`NO_SYS=1`), Telnet `8887` (단일 세션) | `src/plugins/networking/telnetd.c`, `lwipopts.h` |
| PHY 링크 폴링 | `200 ms` 주기 (`LINK_CHECK_INTERVAL`) | `src/plugins/networking/wiznet/enet.c` |
| TCP Keepalive | Idle `1500 ms` / Interval `500 ms` / Count `3` (≈ `3.0 s` 감지) | `src/plugins/networking/wiznet/lwipopts.h` |
| Telnet 조그 RX 데드맨 | `1500 ms` (`TELNETD_JOG_RX_TIMEOUT_MS`) | `src/plugins/networking/telnetd.c` |
| 코어 조그 RX 데드맨 | `2000 ms` (`CORE_JOG_RX_TIMEOUT_MS`) | `src/grbl/core/protocol.c` |
| lwIP 풀/버퍼 | `MEM_SIZE=16KB`, `PBUF_POOL_SIZE=24`, `MEM_NUM_TCP_PCB=8`, `TCP_SND_BUF=4*MSS` | `src/plugins/networking/wiznet/lwipopts.h` |
| W5500 TX 타임아웃 | `100 ms` (`W5X00_SEND_TIMEOUT_MS`), `tx_frame[1542]` | `src/plugins/networking/wiznet/port/w5x00_lwip.c` |
| 스트림 TX 대기 타임아웃 | `500 ms` + `EXEC_RESET` 즉시 탈출 | `src/grbl/stream/stream.c` |
| 보조 통신 채널 | MPG (`UART7` RS-485, `128B`), VFD Modbus RTU (`USART1` RS-485), Debug `UART3` | `src/bsp/boards/weact_h743_map.h`, `stream.c` |

### 공통 합격 원칙 (Global Pass Criteria)
1. **비정상 단절 시 정지**: 활성 제어 채널 상실 시 `STATE_JOG` 즉시 취소, `STATE_HOMING` 즉시 `mc_reset()`, `STATE_CYCLE` Feed Hold 전환, **스핀들·쿨런트 즉시 OFF**.
2. **자동 재개 금지**: 재연결·링크 복구·패킷 재전송 직후 이전 모션이나 스핀들이 사용자 명시 명령 없이 절대 자동 재개되지 않는다.
3. **RT 안전 명령 생존**: 버퍼 포화·백프레셔·대용량 전송·노이즈 상황에서도 `0x18`(Reset), `!`(Feed Hold), `0x85`(Jog Cancel), `0x84`(Safety Door)는 지연/드롭 없이 동작한다.
4. **무크래시/무행**: HardFault, NULL 역참조, `pbuf` 고갈, 데드락, IWDG 미피딩으로 인한 무단 리셋 루프가 없어야 한다.

---

## 1. 물리 계층 & 링크 이상 (LAN / 케이블 / 스위치)

| ID | 현장 시나리오 | 재현 방법 | 합격 기준 (Pass) | 수단 | 우선 |
| :--- | :--- | :--- | :--- | :--- | :---: |
| **COM-PHY-01** | 연속 조그(`$J=`) 중 RJ45 케이블 분리 | 저속 장거리 `$J=G91 X500 F600` 실행 중 랜선 물리 발거 | 200ms 폴링 + 정지 처리 이내 축 감속/정지, 스핀들/쿨런트 OFF, 미완료 이동 없음 | 실보드 | P0 |
| **COM-PHY-02** | 본가공(`STATE_CYCLE`, 스핀들 ON, 쿨런트 ON) 중 랜선 분리 | `M3 S12000`, `M8`, 장시간 `G1` 실행 중 랜선 분리 | `EXEC_FEED_HOLD` 진입 + 스핀들/쿨런트 즉시 OFF (제어 PC 없이 무인 가공 지속 금지) | 실보드 | P0 |
| **COM-PHY-03** | 호밍(`$H`) 중 랜선 분리 | 호밍 이동 중 랜선 분리 | `mc_reset()` 진입, 축 즉시 정지, `Alarm` 잠금, 재연결 후 재호밍 요구 | 실보드 | P0 |
| **COM-PHY-04** | 스위치 전원 차단 / 포트 다운 (하프오픈) | 컨트롤러-PC 사이 산업용 스위치 전원 OFF | 케이블 분리와 동일하게 링크 다운 감지(≤1s) 후 안전 정지 및 `tcp_abort()` 정리 | 실보드 | P0 |
| **COM-PHY-05** | 링크 플랩핑 (접촉 불량 / 커넥터 진동) | 0.5~1초 간격으로 링크 UP/DOWN 20회 반복 (조그/가공 중) | 매 DOWN 시 즉시 정지, 매 UP 시 재접속 가능, `telnet_accept()` `link_lost` 크래시(`C-05` 회귀) 없음 | 실보드 | P0 |
| **COM-PHY-06** | 링크 다운 직후 즉시 케이블 복구 + 재연결 | `link_lost == true` 상태에서 PC가 100ms 내 SYN 재전송 | `HardFault` 없이 정상 정리 후 다음 접속 수락, 잔여 모션/출력 OFF 유지 | 실보드 | P0 |
| **COM-PHY-07** | VFD 기동 / EMI 노이즈로 W5500 SPI 오류 발생 | 스핀들 급기동/제동 반복 또는 SPI MISO 일시 단락 모사 | SPI 타임아웃(≤100ms) 내 탈출, W5500 데드락(`C-03` 회귀) 없음, 링크다운/안전 정지 또는 IWDG 복구 | 실보드 | P1 |

---

## 2. TCP 세션 & 호스트 프리징 (가장 위험한 현실 시나리오)

| ID | 현장 시나리오 | 재현 방법 | 합격 기준 (Pass) | 수단 | 우선 |
| :--- | :--- | :--- | :--- | :--- | :---: |
| **COM-TCP-01** | **PC 앱 프리징 (OS 커널 살아있음)** — *최우선 현장 사례* | `$J=` 실행 중 제어 앱 프로세스만 일시정지(`SIGSTOP`/디버거 브레이크/UI 행). OS는 TCP ACK/Keepalive 계속 응답 | TCP Keepalive가 안 터져도 `TELNETD_JOG_RX_TIMEOUT_MS`(1.5s) / `CORE_JOG_RX_TIMEOUT_MS`(2.0s) 만료 시 조그 즉시 취소 | 실보드 + Sim | P0 |
| **COM-TCP-02** | PC 강제 전원 차단 / BSOD / 방화벽 DROP (FIN/RST 없음) | 가공/조그 중 PC 네트워크 DROP 규칙 적용(`iptables`/Windows Firewall) | 조그: ≤1.5s 내 정지. 본가공/스핀들: Keepalive(≈3.0s) 만료 시 세션 종료 + Feed Hold + 스핀들/쿨런트 OFF | 실보드 | P0 |
| **COM-TCP-03** | PC 프로세스 강제 종료 (OS가 TCP RST/FIN 송신) | `$J=`, `STATE_CYCLE`, `STATE_HOMING` 각각에서 `kill -9`/작업 관리자 종료 | RST/FIN 수신 즉시(≤100ms) 안전 정지 + 스핀들/쿨런트 OFF | 실보드 | P0 |
| **COM-TCP-04** | 좀비 세션 중 동일/타 PC 빠른 재연결 시도 | 기존 클라이언트 DROP 직후 0.5초 내 새 TCP 접속 시도 | 단일 세션 잠금으로 무단 제어 차단(`ERR_CONN`), Keepalive 만료 정리 후 정상 수락. 기존 세션 잔류 명령 미실행 | 실보드 | P0 |
| **COM-TCP-05** | Keepalive/RX 타임아웃 경계값 지터 테스트 | 조그 중 `?` 하트비트 주기를 `1.0s`, `1.4s`, `1.6s`, `2.1s`, `3.5s`로 변경 | `≤1.4s`는 정상 유지(허위 트립 없음), `≥1.6s`는 Telnet 데드맨 작동, `≥2.1s`는 코어 데드맨 작동 | 실보드 + Sim | P1 |
| **COM-TCP-06** | 세션 종료/재연결 시 TX 잔여 바이트 누출 (`M-11` 점검) | 대량 응답(`$$`, `$#`, `?` 플러드) 도중 강제 RST 후 새 클라이언트 접속 | 이전 세션의 잘린 응답 조각이 새 세션 첫 줄에 섞이지 않음(또는 잔여 버퍼 초기화 확인) | 실보드 | P1 |
| **COM-TCP-07** | `STATE_HOLD` / `STATE_SAFETY_DOOR` 중 단절 및 재연결 | Feed Hold/도어 오픈 상태에서 단절 → 재연결 → `?` 폴링만 수행 | `Hold`/`Door` 및 스핀들 OFF 상태 유지. 재연결만으로 자동 `~`(Resume) 실행되지 않음 | 실보드 + Sim | P0 |
| **COM-TCP-08** | 32비트 틱 랩어라운드 (49.7일 연속 가동) | 단위/시뮬레이션에서 `hal.get_elapsed_ticks()`를 `0xFFFFF800` 부근에서 시작해 오버플로 통과 | `CORE_JOG_RX_TIMEOUT_MS`, `TELNETD_JOG_RX_TIMEOUT_MS`, `W5X00_SEND_TIMEOUT_MS`, `stream_await_tx_clear()` 오동작/무한 대기 없음 | Unit/Sim | P1 |

---

## 3. 패킷 손상 / 백프레셔 / 플러딩 / 악성 입력

| ID | 현장 시나리오 | 재현 방법 | 합격 기준 (Pass) | 수단 | 우선 |
| :--- | :--- | :--- | :--- | :--- | :---: |
| **COM-PKT-01** | **RX 백프레셔 + `pbuf` 풀 고갈 유도 (`C-04` 회귀)** | 느린 모션 중 `RX_BUFFER`를 가득 채우는 대량 G-code를 30+ 패킷 연속 송신 후 `0x18`, `!`, `0x85` 전송 | `pbuf` 고갈로 통신 마비되지 않고 `ERR_MEM` 백프레셔 동작, 안전 RT 명령이 즉시 실행됨 | 실보드 | P0 |
| **COM-PKT-02** | TCP 세그멘테이션 (1바이트 단위 분할 전송) | `$J=G91 X10 F600\r\n`, `G1 X5 F100\r\n`을 1바이트씩 10ms 간격 전송, `\r`과 `\n` 분리 | 정상 조립 실행 및 조그 취소(`0x85`) 정상 작동, 빈 줄 중복 처리 오류 없음 | Sim + 실보드 | P1 |
| **COM-PKT-03** | TCP 패킷 병합 (여러 명령 + RT 명령 단일 패킷) | 단일 패킷에 `G1 X100 F100\nG1 Y100\n!`, 또는 `G1 X100\n\x18` 합쳐 전송 | RT 명령(`!`, `0x18`, `0x85`)이 라인 버퍼링에 밀리지 않고 즉시 처리 | Sim + 실보드 | P1 |
| **COM-PKT-04** | Telnet IAC 협상 바이트(`0xFF ...`) 및 비ASCII 바이너리 노이즈 혼입 | 정상 스트림 중간에 `0xFF 0xF4`, `0xFF 0xFB 0x01`, 랜덤 바이트(`0x00~0xFF`) 주입 | 파서 크래시/행 없음, 의도치 않은 축 이동 없음, 이후 `0x18` 및 정상 G-code 복구 가능 | Sim + 실보드 | P1 |
| **COM-PKT-05** | 초장문 라인(>`LINE_BUFFER_SIZE`) 및 무개행 플러드 | `\n` 없이 2048B~16KB 연속 송신 후 `!` / `0x18` 전송 | 버퍼 오버플로/메모리 손상 없음, 라인 오버플로 에러 반환, RT 명령 정상 작동 | Sim + 실보드 | P1 |
| **COM-PKT-06** | LAN 브로드캐스트 / ARP / ICMP 스톰 | 동일 서브넷에서 ARP/Ping 플러드(`1000+ pps`) 중 가공 및 조그 실행 | 스텝 펄스 탈조/끊김 없음, `0x18`/`!`/`0x85` 응답 유지, `W5500` 복구 가능 | 실보드 | P1 |
| **COM-PKT-07** | MTU 초과 / 다중 `pbuf` 체인 TX (`H-09` 회귀) | 1500B 초과 응답 유발 또는 `send_lwip()` 지연 상황 재현 | 버퍼 오버런 없음, `ERR_BUF`/`ERR_IF` 정상 반환, TX 500ms 타임아웃/리셋 탈출 | Unit/실보드 | P1 |
| **COM-PKT-08** | 송신 버퍼 블로킹(PC가 TCP Window=0 유지) 중 E-Stop/Reset | PC가 수신을 멈춰 TCP Zero-Window 상태에서 대량 `$$` 요청 후 `0x18` 전송 | `stream_await_tx_clear()`가 `EXEC_RESET`으로 즉시 탈출(영구 행 금지) | 실보드 | P0 |
| **COM-PKT-09** | `telnet_recv()` 내 `session == NULL` 방어 (`M-10` 회귀) | 비정상/종료 직후 패킷 도착 타이밍 모사 | NULL 역참조 HardFault 없이 `tcp_abort(pcb)`로 안전 폐기 | 코드/실보드 | P1 |

---

## 4. 다중 채널 충돌 / 무단 접속 / 보안 경계

| ID | 현장 시나리오 | 재현 방법 | 합격 기준 (Pass) | 수단 | 우선 |
| :--- | :--- | :--- | :--- | :--- | :---: |
| **COM-SEC-01** | 제2 클라이언트 동시 접속 시도 | PC-A가 가공/조그 중 PC-B가 `8887`에 접속해 `0x18`, `M3`, `G0` 송신 | PC-B 접속 거부(`ERR_CONN`), PC-A 세션 간섭/오동작 없음 | 실보드 | P0 |
| **COM-SEC-02** | 무단 LAN 접속 & 설정 변조 노출 평가 (`H-11`) | 동일 LAN 비인가 단말에서 UDP Discovery 스캔 및 Telnet `8887` 접속 | 현재 무인증 정책 위험 기록(릴리즈 전 VLAN 격리 / IP ACL 적용 여부 판정) | 실보드 | P1 |
| **COM-SEC-03** | 무인증 OTA 명령 주입 평가 (`C-11`) | 비인가 클라이언트가 `$OTA:BEGIN` 전송 (가공 중 / 정지 중 각각) | 가공 중(`STATE_CYCLE`/`STATE_JOG`)·스핀들 ON·쿨런트 ON 시 **무조건 거부**. 정지 중 보안 게이트 부재는 배포 전 필수 보완 항목으로 관리 | 실보드 + Unit | P0 |
| **COM-SEC-04** | **Telnet ↔ MPG(RS-485) 모드 전환 중 조그 취소 (`M-15` 점검)** | Telnet 연속 조그 중 MPG 토글(`0x8B`), 또는 MPG 조그 중 Telnet 전환/해제 | 전환/해제 시 진행 중인 `STATE_JOG`가 즉시 취소됨(제어권 전환 직후 축 폭주 금지) | 실보드 | P0 |
| **COM-SEC-05** | MPG `$` 명령 버퍼 128B 초과 입력 (`M-15` 점검) | MPG RS-485로 140B 이상의 `$` 명령 전송 | 버퍼 랩핑으로 잘린 엉뚱한 설정/명령이 실행되지 않고 폐기/에러 응답 | Unit/실보드 | P2 |
| **COM-SEC-06** | `UART3`(디버그)와 Telnet 동시 출력/상태 보고 | Telnet 가공 중 디버그 UART 동시 트래픽 | 스트림 포인터 혼선, 크래시, 모션 지연 없음 | 실보드 | P2 |

---

## 5. 필드버스(RS-485 Modbus RTU) & 파일 스트림 이상

| ID | 현장 시나리오 | 재현 방법 | 합격 기준 (Pass) | 수단 | 우선 |
| :--- | :--- | :--- | :--- | :--- | :---: |
| **COM-MB-01** | VFD Modbus RTU 케이블 단선 (가공 중) | `M3 S12000` 가동 중 USART1 RS-485 A/B 선 분리 | 타임아웃 누적 시 알람 발생 및 메인 루프/E-Stop 미블로킹(`H-12` 회귀). HW 릴레이/Enable 차단 연동 여부 확인(`M-21`) | 실보드 | P0 |
| **COM-MB-02** | Modbus 응답 대기 중 물리 E-Stop(`PD5`) / `0x18` 입력 | VFD 무응답 상태에서 E-Stop 또는 `0x18` 입력 | `EXEC_RESET` 즉시 탈출 및 `hal.emergency_stop()`으로 릴레이/PWM 즉시 차단(`C-09`, `H-12` 회귀) | 실보드 | P0 |
| **COM-MB-03** | Modbus 비동기 큐 포화 중 스핀들 OFF 명령 | 큐를 가득 채운 상태에서 `M5`/`0x18`/단절 발생 | 스핀들 정지 명령 유실 없이 최우선 정지 처리 | Unit/실보드 | P0 |
| **COM-MB-04** | RS-485 DE/RE 방향 전환 절단 (`M-13` 점검) | 로직 애널라이저로 DE 핀과 TX 마지막 바이트/CRC 확인 | 하드웨어 `TC` 완료 후 DE 해제되어 슬레이브 CRC 오류/무응답 없음 | 실보드 | P1 |
| **COM-MB-05** | RS-485 버스 노이즈 / 깨진 ADU 프레임 | A/B 선 노이즈 주입, `tx_length < 2` / 잘못된 `adu[2]` 모사 | 버퍼 언더플로/NULL 역참조 없음, 재시도 후 정상 복구 또는 알람 | Unit/실보드 | P1 |
| **COM-FS-01** | SD/LittleFS G-code 실행 중 읽기 오류 (`H-10` 회귀) | 파일 스트림 중간에서 `vfs_read()` 실패 모사 | 잘린 불완전 라인 실행 금지, 정상 EOF 오인 금지, 즉시 알람/Feed Hold 전환 | Unit/Sim | P0 |

---

## 6. 재연결 & 상태 복구 일관성 (End-to-End)

| ID | 현장 시나리오 | 재현 방법 | 합격 기준 (Pass) | 수단 | 우선 |
| :--- | :--- | :--- | :--- | :--- | :---: |
| **COM-REC-01** | `STATE_JOG` 단절 → 재연결 → 즉시 `?` 및 상태 확인 | `COM-PHY-01` 또는 `COM-TCP-01` 후 재연결 | 상태가 `Idle` 또는 `Alarm`이며 잔여 조그 이동 없음, `Allow_pending_jog` 해제 상태 | 실보드 | P0 |
| **COM-REC-02** | `STATE_CYCLE` 단절 → 재연결 → `!`/`~`/`0x18` 시나리오 | 가공 중 단절 후 재연결: (a) 아무 명령 안 함 (b) `~` 전송 (c) `0x18` 전송 | (a) `Hold` 유지·스핀들 OFF (b) 안전 정책상 즉시 스핀들 복구/재개 전 확인 (c) 즉시 `Idle`/`Alarm` 초기화 | 실보드 | P0 |
| **COM-REC-03** | 연속 100회 연결-조그-강제단절-재연결 내구성 | 스크립트로 100사이클 자동 반복 | 메모리/`pbuf`/TCP PCB 누수 없음, `telnet_accept` 거부 고착 없음, IWDG 오동작 리셋 없음 | 실보드 | P1 |
| **COM-REC-04** | **장시간 정상 가공(2시간+) + 주기적 상태 폴링** | `10Hz` `?` 폴링 + 실제 G-code 스트리밍 2시간 | 오탐 데드맨 정지 0회, 패킷 드롭으로 인한 오동작 0회, 힙/스택/버퍼 안정 | 실보드 | P1 |

---

## 7. 권장 실행 우선순위 및 자동화 매핑

1. **즉시 자동화 (`simulator/tests/` 확장 권장)**
   - `COM-TCP-01`(경계값 포함), `COM-TCP-07`, `COM-TCP-08`(틱 랩어라운드), `COM-PKT-02~05`, `COM-FS-01`, `COM-MB-05`
2. **실보드 자동화 스크립트 (`tools/` 확장 권장, Telnet `8887` 기반)**
   - `COM-TCP-01`(프로세스 송신 중단), `COM-TCP-03`(RST/FIN), `COM-TCP-04`, `COM-TCP-05`, `COM-TCP-06`, `COM-PKT-01`, `COM-PKT-06`, `COM-SEC-01`, `COM-REC-01~03`
3. **실보드 수동/물리 주입 (필수 출하 전 Gate)**
   - `COM-PHY-01~07`, `COM-TCP-02`(방화벽 DROP/PC 전원 차단), `COM-SEC-04`, `COM-MB-01~04`, `COM-REC-04`

> **출하(Release) Gate 기준**: 모든 **P0** 항목 100% Pass, P1 항목 중 미조치 결함(`M-11`, `M-13`, `M-15`, `H-11`, `C-11` 서명/인증)은 별도 완화책(망 분리, HW 안전 릴레이 등) 승인 필수.
