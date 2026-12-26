# GrblHAL UDP 브로드캐스트 탐색 프로토콜 명세서

W5500/이더넷 기반 GrblHAL 컨트롤러의 IP 주소 및 활성 서비스 포트를 클라이언트(PC 앱, 웹/데스크톱 런처, CLI 도구 등)에서 자동으로 탐색하기 위한 UDP 프로토콜 명세입니다.

## 1. 기본 파라미터

| 항목 | 값 | 비고 |
| --- | --- | --- |
| 전송 계층 | UDP (IPv4) | |
| 대상 포트 | `50000` | 펌웨어 `NETWORK_DISCOVERY_PORT`로 변경 가능 |
| 요청 페이로드 | `GRBLHAL?` | ASCII/UTF-8, 정확히 8바이트 (앞 8바이트 일치 시 응답) |
| 응답 형식 | JSON Object (단일 줄, 개행 없음) | UTF-8, 최대 255바이트 |
| 응답 소스 포트 | `50000` | 요청을 보낸 클라이언트의 **송신(ephemeral) 포트**로 응답 |
| 활성화 매크로 | `DISCOVERY_ENABLE` (기본 `1`) | `ETHERNET_ENABLE` 활성 시 기본 포함 |

## 2. 통신 흐름

```mermaid
sequenceDiagram
    participant C as Client (ephemeral UDP port)
    participant D as GrblHAL Controller (:50000)

    C->>D: UDP Broadcast "GRBLHAL?" -> 255.255.255.255:50000 / <subnet>.255:50000
    alt 요청자 IP가 컨트롤러와 같은 서브넷
        D-->>C: UDP Unicast JSON -> <client_ip>:<client_port>
    else 요청자 IP가 다른 서브넷 (예: 직결 LAN)
        D-->>C: UDP Broadcast JSON -> 255.255.255.255:<client_port>
    end
```

## 3. 요청 패킷 사양

- **목적지 IP**:
  - `255.255.255.255` (제한된 브로드캐스트)
  - 추가로 로컬 각 IPv4 인터페이스의 서브넷 브로드캐스트 주소(예: `192.168.0.255`) 전송을 권장합니다.
- **목적지 포트**: `50000`
- **페이로드**: `GRBLHAL?` (8바이트, `0x47 0x52 0x42 0x4C 0x48 0x41 0x4C 0x3F`)
- **검증 규칙 (펌웨어)**: 수신 길이가 8바이트 이상이고 앞 8바이트가 `GRBLHAL?`와 정확히 일치해야 합니다. 일치하지 않는 패킷은 무시합니다.

## 4. 응답 패킷 사양

### 4.1 응답 예시

```json
{"type":"grblHAL","ip":"192.168.0.50","mask":"255.255.255.0","gw":"192.168.0.1","mac":"00:08:dc:12:34:56","host":"grblHAL","dhcp":1,"telnet":23,"http":0,"ws":0,"ftp":0}
```

### 4.2 필드 정의

| 필드 | 타입 | 필수/검증 | 설명 |
| --- | --- | --- | --- |
| `type` | `string` | **필수** (`"grblHAL"`) | 프로토콜 식별자. `"grblHAL"`이 아닌 응답은 무시 |
| `ip` | `string` | 필수 | 컨트롤러의 현재 IPv4 주소 (`netif`에서 실시간 조회) |
| `mask` | `string` | 필수 | 서브넷 마스크 (`netif`에서 실시간 조회) |
| `gw` | `string` | 필수 | 게이트웨이 주소 (`netif`에서 실시간 조회) |
| `mac` | `string` | 필수 (빈 문자열 가능) | MAC 주소 (`xx:xx:xx:xx:xx:xx` 소문자 형식) |
| `host` | `string` | 필수 | 설정된 호스트명 (`$531` / `NETWORK_HOSTNAME`) |
| `dhcp` | `integer` | 필수 | `1`: DHCP 모드(`IpMode_DHCP`), `0`: Static/AutoIP |
| `telnet` | `integer` | 필수 | Telnet TCP 포트. `0`이면 비활성 |
| `http` | `integer` | 필수 | HTTP TCP 포트. `0`이면 비활성 |
| `ws` | `integer` | 필수 | WebSocket TCP 포트. `0`이면 비활성 |
| `ftp` | `integer` | 필수 | FTP TCP 포트. `0`이면 비활성 |

### 4.3 파싱 규칙 (클라이언트)

1. 수신 바이트를 UTF-8로 디코딩하고 JSON 객체로 파싱합니다. 파싱 실패 시 무시합니다.
2. `payload.type === "grblHAL"` 인지 검증합니다.
3. 서비스 포트(`telnet`, `http`, `ws`, `ftp`)는 `> 0`인 경우에만 활성 포트로 간주합니다.
4. `ip` 필드가 비어 있으면 UDP 수신 메타데이터의 송신자 IP를 폴백으로 사용할 수 있습니다.
5. **향후 확장 호환성**: 정의되지 않은 추가 JSON 필드는 에러 없이 무시해야 합니다.

## 5. 클라이언트 탐색 로직 권장 구현

1. **소켓 생성 및 옵션**
   - IPv4 UDP 소켓(`AF_INET`, `SOCK_DGRAM`) 생성
   - `SO_BROADCAST = 1`, `SO_REUSEADDR = 1` 설정
   - `0.0.0.0:0`에 바인딩하여 OS가 할당한 ephemeral 포트 사용
   - 수신 타임아웃을 짧게(예: `200~250ms`) 설정하고 전체 스캔 루프를 유지
2. **송신 및 재시도**
   - 권장 전체 타임아웃: `2.0s`
   - 권장 브로드캐스트 재전송: `2~3회` (간격 `300~1000ms`)
   - 재전송은 UDP 패킷 유실 및 W5500 링크 직후 순간 누락에 대비합니다.
3. **중복 제거**
   - 재전송 또는 다중 브로드캐스트 주소 사용 시 동일 보드가 여러 번 응답합니다.
   - 고유 키는 `mac`이 비어 있지 않으면 `mac`, 없으면 `ip`로 중복 제거합니다.
4. **정렬 및 UI 표시**
   - 결과는 `ip` 기준 정렬(필요 시 IPv4 숫자 튜플 정렬)을 권장합니다.
   - 기본 연결 대상 포트는 `telnet > 0`이면 Telnet 포트, 그 외 활성 포트를 선택합니다.

### 5.1 구현 의사코드

```text
open UDP socket with SO_BROADCAST=1, SO_REUSEADDR=1
bind("0.0.0.0", 0)
set recv timeout = 250ms

targets = {"255.255.255.255"}
for each local non-loopback IPv4 interface:
    targets.add(interface_subnet_broadcast)

devices = {}
deadline = now() + 2.0s
sent = 0

while now() < deadline:
    if sent < 2 and interval elapsed:
        for t in targets:
            sendto("GRBLHAL?", (t, 50000))
        sent += 1

    msg = recvfrom(1024)  // ignore timeout errors
    obj = parse_json(msg.data)
    if obj is valid and obj.type == "grblHAL":
        key = obj.mac if obj.mac else obj.ip
        devices[key] = obj

return sort_by_ip(devices.values())
```

## 6. 환경별 주의사항

- **Windows 방화벽**: 클라이언트가 처음 UDP 소켓을 열 때 방화벽 허용 팝업이 뜰 수 있으며, 인바운드 브로드캐스트 응답이 차단되면 `255.255.255.255` 응답을 못 받을 수 있습니다.
- **다중 NIC / VPN / 가상 어댑터**: PC에 WSL, Docker, VirtualBox, VPN 등 여러 어댑터가 있으면 OS 기본 라우팅 인터페이스로만 `255.255.255.255`가 전송될 수 있습니다. 실제 이더넷 NIC의 서브넷 브로드캐스트 주소(`x.x.x.255`)로도 함께 전송하거나, NIC별 소켓 바인딩을 지원하면 탐색률이 높아집니다.
- **다른 서브넷 직결 연결**: PC가 `169.254.x.x`이고 컨트롤러가 `192.168.5.1`인 경우에도 펌웨어가 `255.255.255.255:<client_port>`로 브로드캐스트 응답하므로 탐색은 가능합니다. 단, 이후 TCP(Telnet) 접속을 하려면 PC와 컨트롤러의 IP 대역을 맞춰야 합니다.
- **응답 지연/미응답**: 보드가 아직 링크 다운 상태이거나 IP(`ip_addr`)를 획득하기 전(`0.0.0.0`)이면 `discovery_init()`이 호출되지 않아 응답하지 않습니다.
- **보안 범위**: 본 프로토콜은 인증/암호화가 없는 **로컬 LAN 탐색 전용**입니다. 외부 네트워크에 UDP `50000` 포트를 노출하지 마세요.

## 7. 검증 체크리스트

- [ ] DHCP로 IP를 받은 보드가 1회 스캔 내에 `ip`, `mac`, `host`, `dhcp: 1`, `telnet: 23`과 함께 탐색됨
- [ ] Static IP 보드가 `dhcp: 0`과 함께 탐색됨
- [ ] 다중 컨트롤러 환경에서 서로 다른 `mac` 기준으로 모두 목록에 표시됨
- [ ] 동일 컨트롤러에서 중복 응답이 들어와도 목록에는 1건만 표시됨
- [ ] 잘못된 페이로드(`HELLO` 등) 전송 시 컨트롤러가 무응답으로 무시함
- [ ] 클라이언트가 잘못된 JSON이나 `type != "grblHAL"` 패킷을 받아도 크래시 없이 무시함
- [ ] 확장 필드가 추가된 JSON 응답도 정상 파싱됨

## 8. 참고 파일

- 펌웨어 헤더: [discovery.h](../../src/plugins/networking/discovery.h)
- 펌웨어 구현: [discovery.c](../../src/plugins/networking/discovery.c)
- W5500 연동: [enet.c](../../src/plugins/networking/wiznet/enet.c)
- PC 참조 구현 (Python CLI): [scan_grblhal.py](../../tools/scan_grblhal.py)
