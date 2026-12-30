# cnc-controller-6x 위키

**`cnc-controller-6x`** 는 [grblHAL](https://github.com/grblHAL/core)을 기반으로 구축된 **STM32H743VI 전용 산업용 6축 CNC 컨트롤러 펌웨어** 독자 개발 포크입니다.

이 위키는 **grblHAL 공식 위키의 구조와 표준 레퍼런스를 기반으로 하되**, 본 프로젝트의 단일 하드웨어 사양(고정 핀맵), 산업용 안전(Fail-safe First) 정책, 비표준 확장 기능(Dual-bank OTA, UDP 탐색, 향후 서보 Z상·MPG·VFD 확장)에 맞게 재구성했습니다.

> **문서 범위 안내**: 이 위키는 **펌웨어·하드웨어·프로토콜·안전 아키텍처·명령 레퍼런스** 등 기술 문서 전용입니다.  
> 일반 사용자·현장 작업자용 설명서(`cnc-controller-6x` + [`cnc-control-panel`](https://github.com/dahae2077/cnc-control-panel) 연동)는 **별도 통합 매뉴얼 프로젝트**로 분리하여 관리합니다.
>
> **표기 기준**: 모든 문서에서 **grblHAL 표준 사양**과 **`cnc-controller-6x` 비표준 확장(구현 완료/계획 중)** 을 명확히 구분하여 표기합니다.

---

## 목차

### 시작하기 & 하드웨어
- [[시작하기-및-하드웨어-사양|시작하기 및 하드웨어 사양]] — 코어보드, 전원 설계, 6축 확정 핀맵 요약, 인터럽트(`EXTI 0~15`) 매트릭스
- [[빌드-플래시-및-OTA|빌드, 플래시 및 OTA]] — PlatformIO 타깃, `flash.ps1`, OpenOCD 플래시, Dual-bank Fail-safe OTA

### 통신 & 안전
- [[통신-및-산업용-안전|통신 및 산업용 안전]] — W5500 이더넷(Telnet `:8887`), UDP 자동 탐색(`:50000`), RS-485 2채널, Fail-safe 기본값 및 주의사항

### 명령·코드 레퍼런스 (표준 vs 비표준 구분)
- [[표준-명령-및-설정|표준 명령 및 설정 ($)]] — grblHAL 표준 시스템/실시간/`$` 설정 명령 vs `cnc-controller-6x` 비표준 확장 명령
- [[지원-G-code-및-비표준-확장|지원 G-code 및 비표준 확장]] — grblHAL 표준 G/M 코드 vs `cnc-controller-6x` 구현/예정 확장
- [[알람-및-에러-코드|알람 및 에러 코드]] — 펌웨어 `alarms.h` / `errors.h` 기준 전체 코드표

### 검증 & 개발
- [[시뮬레이터-및-테스트|시뮬레이터 및 테스트]] — PC 시뮬레이터, 단위 테스트(`ctest`), 시나리오 테스트, Check Mode(`$C`), 실보드 검증

---

## 업스트림 grblHAL과의 주요 차이점

| 항목 | 업스트림 grblHAL (기본) | `cnc-controller-6x` (본 프로젝트) |
| :--- | :--- | :--- |
| **타깃 하드웨어** | 범용 멀티보드 지원 | `STM32H743VI` WeAct Mini 단일 사양(고정 88핀 맵) |
| **기본 통신 채널** | 주로 USB CDC 직결 | 이더넷(W5500) Telnet (`:8887`) + UDP 자동 탐색 (`:50000`) |
| **안전 기본값** | 취미용 기준 일부 `Off` | 초기 알람 잠금·리미트 초기 확인·E-Stop 해제 제한 기본 활성 |
| **펌웨어 업데이트** | 수동 플래시 | Dual-bank Fail-safe OTA 및 부트로더 자동 롤백 지원 |
| **연동 제어 프로그램** | 범용 G-code Sender | [cnc-control-panel](https://github.com/dahae2077/cnc-control-panel) (ioSender 기반) |
| **비표준 확장 방향** | 업스트림 호환 우선 | 실사용 중심 독자 확장 (6축 서보 Z상 원점, RS-485 MPG, VFD Modbus 등) |

---

## 관련 저장소 문서

- [저장소 README](../../README.md)
- [전면 핀맵 상세 문서](../hardware/grblhal_pinmap_6axis_front_ko.md)
- [후면 핀맵 상세 문서](../hardware/grblhal_pinmap_6axis_bottom_ko.md)
- [OTA 프로토콜 명세서](../firmware/ota_protocol_spec.md)
- [UDP 탐색 프로토콜 명세서](../firmware/udp_discovery_spec.md)
- [산업용 Fail-Safe 전수조사 보고서](../firmware/industrial_safety_audit_ko.md)
- [라이선스 (GPL-3.0)](../../LICENSE) · [원저작자 고지 (COPYING)](../../src/COPYING)
