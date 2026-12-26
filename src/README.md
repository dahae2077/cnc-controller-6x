# GrblHAL STM32H7xx Controller

STM32H7xx 기반 GrblHAL CNC 컨트롤러 단일 저장소입니다.

## 구조
- `grbl/`: GrblHAL 코어 (모션, G-code, 상태 머신, HAL, 통신, 스트림)
- `bsp/`: STM32H7xx 보드/MCU 드라이버 및 핀맵
- `middleware/`: 외부 미들웨어 (littlefs 등)
- `plugins/`: 확장 플러그인

## 빌드
- PlatformIO (`platformio.ini`) 또는 STM32CubeIDE로 빌드합니다.

## 라이선스
- 코어 및 드라이버: GNU GPL v3 (`COPYING` 참고)
- 서드파티 미들웨어: 각 디렉터리의 라이선스 파일 참고
