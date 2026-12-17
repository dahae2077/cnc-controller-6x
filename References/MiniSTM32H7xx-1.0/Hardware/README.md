# WeAct STM32H743 (H743-LCD) 하드웨어 레퍼런스

이 폴더에는 **WeAct STM32H743** 코어보드의 하드웨어 설계 및 핀 매핑에 필요한 정본 문서와 원본 CAD/도면 파일이 정리되어 있습니다.

## 1. 정본 마크다운 문서 (역할별 분리)

| 문서 | 용도 | 주요 내용 |
| :--- | :--- | :--- |
| **[WeAct_STM32H743_board_pinout_ko.md](./WeAct_STM32H743_board_pinout_ko.md)** | **핀맵 정본** | 92핀 헤더 전체 핀맵(`P1`, `P2`, `P3`) 및 온보드 주변장치(Flash, SD, LCD, USB 등) 점유 핀 목록 |
| **[WeAct_STM32H743_board_components_ko.md](./WeAct_STM32H743_board_components_ko.md)** | **탑재 부품 요약** | 보드 실장 부품(DC-DC 컨버터, 외장 Flash, LCD 드라이버 등) 사양 및 데이터시트 매핑 |
| **[STM32H743_datasheet_ko.md](./STM32H743_datasheet_ko.md)** | **MCU 사양 요약** | `STM32H743VIT6` 칩 자체의 클럭, 메모리, 타이머, 주변장치 사양 요약 |

## 2. 원본 CAD / 도면 파일

- `STM32H750VB SchDoc V10.pdf`: 코어보드 원본 회로도 (H743VI와 핀배열·주변회로 호환)
- `STM32H750VB_BoardShape.pdf`: 보드 외곽 치수 및 홀 규격 도면
- `STM32H750VB CoreBoard WeAct Studio.step`: 3D 기구 모델
- `STM32H750VB CoreBoard AltiumDesigner.IntLib`: Altium Designer 통합 라이브러리
