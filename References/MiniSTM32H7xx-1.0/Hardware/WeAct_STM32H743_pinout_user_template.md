# WeAct STM32H743 보드 뒷면 기준 핀배치 템플릿

보드 **뒷면(실크 핀 이름이 있는 면)을 위로** 놓았을 때의 순서다. 맨 첫 행이 `GND 5V GND 3V3`, 맨 끝 행이 `B13 B12 GND GND`.

<style>table td, table th { vertical-align: top; }</style>

| 행 | P1 (바깥) | P1 (안쪽) | P2 (안쪽) | P2 (바깥) | 행 |
| :-: | :--- | :--- | :--- | :--- | :-: |
| **1** | 🔴 **GND**<br>공통 접지 | 🔴 **5V**<br>외부 5V 전원 입력 (쇼트키 경유함) | 🔴 **GND**<br>공통 접지 | 🔴 **3V3** | **1** |
| **2** | 🟢 **E1** (5V Tol)<br>`INT(1)`<br>`UART.TX(8)` | 🟢 **E0** (5V Tol)<br>`INT(0)`<br>`UART.RX(8)` | 🟡 **E2** (QSPI.IO2) (5V Tol)<br>`INT(2)` | 🟡 **E3** (LED) (5V Tol)<br>`INT(3)` | **2** |
| **3** | 🟡 **B9** (Ext 4.7k PU) (5V Tol)<br>`INT(9)`<br>`I2C.SDA(1)` | 🟡 **B8** (Ext 4.7k PU) (5V Tol)<br>`INT(8)`<br>`I2C.SCL(1)` | 🟢 **E4** (5V Tol)<br>`INT(4)`<br>`SPI.NSS(4)`<br>`PWM(15.1N)` | 🟢 **E5** (5V Tol)<br>`INT(5)` · `PWM(15.1)`<br>`SPI.MISO(4)` | **3** |
| **4** | 🟢 **B7** (5V Tol)<br>`INT(7)` · `PWM(4.2)`<br>`UART.RX(1)` · `I2C.SDA(1,4)`<br>`PWM(17.1N)` | 🔴 **B6** (QSPI.NCS) (5V Tol)<br>*QSPI 미사용 시 HIGH 고정 필수* | 🟢 **E6** (5V Tol)<br>`INT(6)` · `PWM(15.2)`<br>`SPI.MOSI(4)` | 🔴 **VB** (VBAT)<br>*RTC/백업 레지스터 전원* | **4** |
| **5** | 🟢 **B5** (5V Tol)<br>`INT(5)` · `PWM(3.2)`<br>`UART.RX(5)` · `SPI.MOSI(1,3)`<br>`FDCAN.RX(2)` | 🟡 **B4** (SPI_Flash.MISO) (5V Tol)<br>`INT(4)` · `PWM(3.1)`<br>`SPI.MISO(1,3)` | 🟡 **C13** (User BTN) (5V Tol)<br>`INT(13)` | 🔴 **NR** (NRST)<br>*MCU 리셋 (Active Low)* | **5** |
| **6** | 🟡 **B3** (SPI_Flash.CLK) (5V Tol)<br>`INT(3)` · `PWM(2.2)`<br>`SPI.SCK(1,3)` | 🟡 **D7** (SPI_Flash.MOSI) (5V Tol)<br>`INT(7)` | 🟢 **C0** (5V Tol)<br>`INT(0)`<br>`ADC` | 🟢 **C1** (5V Tol)<br>`INT(1)`<br>`ADC`<br>`SPI.MOSI(2)`<br>`ETH.MDC` | **6** |
| **7** | 🟡 **D6** (SPI_Flash.CS) (5V Tol)<br>`INT(6)`<br>`UART.RX(2)` | 🟢 **D5** (5V Tol)<br>`INT(5)`<br>`UART.TX(2)` | 🟢 **C2** (5V Tol)<br>`INT(2)`<br>`ADC`<br>`SPI.MISO(2)` | 🟢 **C3** (5V Tol)<br>`INT(3)`<br>`ADC`<br>`SPI.MOSI(2)` | **7** |
| **8** | 🟡 **D4** (SD.detect) (5V Tol)<br>`INT(4)`<br>`UART.RTS(2)` | 🟢 **D3** (5V Tol)<br>`INT(3)`<br>`SPI.SCK(2)` | 🔴 **GND** | 🔴 **V+** (VREF+)<br>*ADC/DAC 아날로그 기준 전압* | **8** |
| **9** | 🟡 **D2** (SD.CMD) (5V Tol)<br>`INT(2)`<br>`UART.RX(5)` | 🟢 **D1** (5V Tol)<br>`INT(1)`<br>`UART.TX(4)`<br>`FDCAN.TX(1)` | 🟢 **A0** (5V Tol)<br>`INT(0)` · `PWM(2.1,5.1)`<br>`ADC`<br>`UART.TX(4)` | 🟢 **A1** (5V Tol)<br>`INT(1)` · `PWM(2.2,5.2)`<br>`ADC`<br>`UART.RX(4)`<br>`PWM(15.1N)` · `ETH.REF_CLK` | **9** |
| **10** | 🟢 **D0** (5V Tol)<br>`INT(0)`<br>`UART.RX(4)`<br>`FDCAN.RX(1)` | 🟡 **C12** (SD.CK) (5V Tol)<br>`INT(12)`<br>`UART.TX(5)` · `SPI.MOSI(3)` | 🟢 **A2** (5V Tol)<br>`INT(2)` · `PWM(2.3,5.3,15.1)`<br>`ADC`<br>`UART.TX(2)`<br>`ETH.MDIO` | 🟢 **A3** (5V Tol)<br>`INT(3)` · `PWM(2.4,5.4,15.2)`<br>`ADC`<br>`UART.RX(2)` | **10** |
| **11** | 🟡 **C11** (SD.D3) (5V Tol)<br>`INT(11)`<br>`UART.RX(4)` · `SPI.MISO(3)` | 🟡 **C10** (SD.D2) (5V Tol)<br>`INT(10)`<br>`UART.TX(4)` · `SPI.SCK(3)` | 🟢 **A4**<br>`INT(4)`<br>`ADC` · `DAC1`<br>`SPI.NSS(1,3)` | 🟢 **A5**<br>`INT(5)` · `PWM(2.1)`<br>`ADC` · `DAC2`<br>`SPI.SCK(1)`<br>`PWM(8.1N)` | **11** |
| **12** | 🟢 **A15** (5V Tol)<br>`INT(15)` · `PWM(2.1)`<br>`UART.TX(7)` · `SPI.NSS(1,3)` | 🟡 **A12** (USB.DP) (5V Tol)<br>`INT(12)`<br>`UART.TX(4)`<br>`FDCAN.TX(1)` | 🟢 **A6** (5V Tol)<br>`INT(6)` · `PWM(3.1,13.1)`<br>`ADC`<br>`SPI.MISO(1)` | 🟢 **A7** (5V Tol)<br>`INT(7)` · `PWM(3.2,14.1)`<br>`ADC`<br>`SPI.MOSI(1)`<br>`PWM(1.1N,8.1N)` · `ETH.CRS_DV` | **12** |
| **13** | 🟡 **A11** (USB.DM) (5V Tol)<br>`INT(11)` · `PWM(1.4)`<br>`UART.RX(4)`<br>`FDCAN.RX(1)` | 🟢 **A10** (5V Tol)<br>`INT(10)` · `PWM(1.3)`<br>`UART.RX(1)` | 🟢 **C4** (5V Tol)<br>`INT(4)`<br>`ADC`<br>`ETH.RXD0` | 🟢 **C5** (5V Tol)<br>`INT(5)`<br>`ADC`<br>`ETH.RXD1` | **13** |
| **14** | 🟢 **A9** (5V Tol)<br>`INT(9)` · `PWM(1.2)`<br>`UART.TX(1)` · `SPI.SCK(2)` | 🟢 **A8** (5V Tol)<br>`INT(8)` · `PWM(1.1)`<br>`I2C.SCL(3)` | 🟢 **B0** (5V Tol)<br>`INT(0)` · `PWM(3.3)`<br>`ADC`<br>`PWM(1.2N,8.2N)` | 🟢 **B1** (5V Tol)<br>`INT(1)` · `PWM(3.4)`<br>`ADC`<br>`PWM(1.3N,8.3N)` | **14** |
| **15** | 🟡 **C9** (SD.D1) (5V Tol)<br>`INT(9)` · `PWM(3.4,8.4)`<br>`I2C.SDA(3)` | 🟡 **C8** (SD.D0) (5V Tol)<br>`INT(8)` · `PWM(3.3,8.3)` | 🟡 **B2** (QSPI.CLK) (5V Tol)<br>`INT(2)` | 🟢 **E7** (5V Tol)<br>`INT(7)`<br>`UART.RX(7)` | **15** |
| **16** | 🟢 **C7** (5V Tol)<br>`INT(7)` · `PWM(3.2,8.2)`<br>`UART.RX(6)` | 🟢 **C6** (5V Tol)<br>`INT(6)` · `PWM(3.1,8.1)`<br>`UART.TX(6)` | 🟢 **E8** (5V Tol)<br>`INT(8)`<br>`UART.TX(7)`<br>`PWM(1.1N)` | 🟢 **E9** (5V Tol)<br>`INT(9)` · `PWM(1.1)` | **16** |
| **17** | 🟢 **D15** (5V Tol)<br>`INT(15)` · `PWM(4.4)` | 🟢 **D14** (5V Tol)<br>`INT(14)` · `PWM(4.3)` | 🟡 **E10** (LCD.LED) (5V Tol)<br>`INT(10)`<br>`PWM(1.2N)` | 🟡 **E11** (LCD.CS) (5V Tol)<br>`INT(11)` · `PWM(1.2)`<br>`SPI.NSS(4)` | **17** |
| **18** | 🟡 **D13** (QSPI.IO3) (5V Tol)<br>`INT(13)` · `PWM(4.2)` | 🟡 **D12** (QSPI.IO1) (5V Tol)<br>`INT(12)` · `PWM(4.1)` | 🟡 **E12** (LCD.SCK) (5V Tol)<br>`INT(12)`<br>`SPI.SCK(4)`<br>`PWM(1.3N)` | 🟡 **E13** (LCD.RS) (5V Tol)<br>`INT(13)` · `PWM(1.3)`<br>`SPI.MISO(4)` | **18** |
| **19** | 🟡 **D11** (QSPI.IO0) (5V Tol)<br>`INT(11)` | 🟢 **D10** (5V Tol)<br>`INT(10)` | 🟡 **E14** (LCD.MOSI) (5V Tol)<br>`INT(14)` · `PWM(1.4)`<br>`SPI.MOSI(4)` | 🟢 **E15** (5V Tol)<br>`INT(15)` | **19** |
| **20** | 🟢 **D9** (5V Tol)<br>`INT(9)`<br>`UART.RX(3)` | 🟢 **D8** (5V Tol)<br>`INT(8)`<br>`UART.TX(3)` | 🟢 **B10** (5V Tol)<br>`INT(10)` · `PWM(2.3)`<br>`UART.TX(3)` · `SPI.SCK(2)` · `I2C.SCL(2)` | 🟢 **B11** (5V Tol)<br>`INT(11)` · `PWM(2.4)`<br>`UART.RX(3)` · `I2C.SDA(2)`<br>`ETH.TX_EN` | **20** |
| **21** | 🟢 **B15** (5V Tol)<br>`INT(15)` · `PWM(12.2)`<br>`UART.RX(1)` · `SPI.MOSI(2)`<br>`PWM(1.3N,8.3N)` | 🟢 **B14** (5V Tol)<br>`INT(14)` · `PWM(12.1)`<br>`UART.TX(1)` · `SPI.MISO(2)`<br>`PWM(1.2N,8.2N)` | 🔴 **3V3** | 🔴 **5V** | **21** |
| **22** | 🟢 **B13** (5V Tol)<br>`INT(13)`<br>`UART.TX(5)` · `SPI.SCK(2)`<br>`PWM(1.1N)` · `ETH.TXD1` · `FDCAN.TX(2)` | 🟢 **B12** (5V Tol)<br>`INT(12)`<br>`UART.RX(5)` · `SPI.NSS(2)`<br>`ETH.TXD0` · `FDCAN.RX(2)` | 🔴 **GND** | 🔴 **GND** | **22** |

- **핀 이름 = 실크 문자 그대로** (`E1` · `B8` · `D13` …). 옆의 괄호는 MCU 포트 (`E1` = PE1).
- **범례**: 🟢 자유 (임의 할당 가능) · 🟡 온보드 용도 있음 (미사용 시 뒤의 AF 재활용 가능) · 🔴 고정 (전원/리셋/QSPI) · `PWM` (`TIMx.y`) · `INT` (`EXTI` 번호) · `UART` · `SPI` · `I2C` · `FDCAN` · `ETH` (RMII MAC) · `ADC`/`DAC` 아날로그
- **외부 인터럽트 (`INT` EXTI)**: `0`~`15`번까지 **총 16개** 사용 가능하며, 같은 번호끼리 EXTI 라인을 공유하므로 번호당 1개의 핀만 인터럽트로 할당할 수 있습니다.
- **PWM (`PWM` TIM)**: 같은 `TIM` 번호(예: `TIM2.1`, `TIM2.2`)는 주파수를 공유하므로 다른 주파수가 필요하면 다른 `TIM` 번호를 배정하세요. 일반 PWM은 뒤에 `N`이 없는 채널(`TIM2.1`, `TIM3.2` 등)을 사용합니다.
- **B8/B9 (`Ext 4.7k PU`)**: I2C는 강한 풀업이 필요해 보드에 `I2C1`용 외장 4.7kΩ 풀업 저항이 실장되어 있으며, 물리 저항이므로 소프트웨어로 끌 수 없습니다.
- **QSPI (`B6` HIGH 고정)**: QSPI Flash를 쓰지 않을 때는 `B6`(`QSPI.NCS`)을 반드시 HIGH로 고정해야 나머지 5개 핀(`E2`, `B2`, `D11`~`D13`)을 안전하게 재활용할 수 있습니다. (플래시 칩이 물려 있으므로 고속 통신/아날로그는 비추천)

---

## 보드 후면 이미지

<img src="STM32H750VB_BoardShape_PCB_Bottom.png" alt="WeAct STM32H743 Bottom" style="max-width: 480px; width: 100%;">
