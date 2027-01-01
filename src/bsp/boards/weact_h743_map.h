/*
  weact_h743_map.h - WeAct MiniSTM32H743 6-axis CNC controller pinmap

  Based on docs/hardware/grblhal_pinmap_6axis_ko.md
  Part of grblHAL
*/

#if N_ABC_MOTORS > 3
#error "WeAct Mini STM32H743 6-axis pinmap supports 6 motors max (X, Y, Z, A, B, C)."
#endif

#if !defined(STM32H743xx) || HSE_VALUE != 25000000
#error "This board has STM32H743xx processor with a 25MHz crystal, select a corresponding build!"
#endif

#define BOARD_NAME "WeAct Mini H743 6-Axis"
#define BOARD_URL "https://github.com/WeActStudio/MiniSTM32H7xx"

// USART3: Development UART console / Picoprobe (PC10=TX, PC11=RX; SDMMC1 disabled)
#define SERIAL_PORT                 31

// UART7: Separated MPG RS-485 half-duplex port (PE8=TX, PE7=RX, PE9=UART7_DE AF7 hardware auto-DE)
#define SERIAL1_PORT                7
#define SERIAL1_RS485_HW_DE         1
#define MPG_RS485_PORT              GPIOE
#define MPG_RS485_RX_PIN            7
#define MPG_RS485_TX_PIN            8
#define MPG_RS485_DE_PIN            9
#if MPG_ENABLE && !defined(MPG_STREAM)
#define MPG_STREAM                  1
#endif

// USART1: Spindle VFD RS-485 Modbus RTU (PA9=TX, PA10=RX, PB5=DE/~RE)
#define SERIAL2_PORT                1
#define RS485_DIR_PORT              GPIOB
#define RS485_DIR_PIN               5

// Onboard QSPI Flash (W25Q64)
#define SPIFLASH_PINOUT             1  // CS=PB6, CLK=PB2, IO0=PD11, IO1=PD12, IO2=PE2, IO3=PD13
#define SPIFLASH_SIZE               64 // 64 Mb = 8 MB

// Step pulse output pins (X, Y, Z, A=M3, B=M4, C=M5) - all 5V tolerant (FT), inner header pads
#define X_STEP_PORT                 GPIOE
#define X_STEP_PIN                  0   // Row 2 Left Inner
#define Y_STEP_PORT                 GPIOE
#define Y_STEP_PIN                  4   // Row 3 Right Inner
#define Z_STEP_PORT                 GPIOC
#define Z_STEP_PIN                  0   // Row 6 Right Inner
#if N_ABC_MOTORS >= 1
#define M3_AVAILABLE
#define M3_STEP_PORT                GPIOD
#define M3_STEP_PIN                 14  // Row 17 Left Inner (A_STEP)
#endif
#if N_ABC_MOTORS >= 2
#define M4_AVAILABLE
#define M4_STEP_PORT                GPIOD
#define M4_STEP_PIN                 1   // Row 9 Left Inner (B_STEP)
#endif
#if N_ABC_MOTORS >= 3
#define M5_AVAILABLE
#define M5_STEP_PORT                GPIOC
#define M5_STEP_PIN                 6   // Row 16 Left Inner (C_STEP)
#endif
#define STEP_OUTMODE                GPIO_SINGLE

// Step direction output pins - all 5V tolerant (FT), outer header pads
#define X_DIRECTION_PORT            GPIOE
#define X_DIRECTION_PIN             1   // Row 2 Left Outer
#define Y_DIRECTION_PORT            GPIOE
#define Y_DIRECTION_PIN             5   // Row 3 Right Outer
#define Z_DIRECTION_PORT            GPIOC
#define Z_DIRECTION_PIN             1   // Row 6 Right Outer
#if N_ABC_MOTORS >= 1
#define M3_DIRECTION_PORT           GPIOD
#define M3_DIRECTION_PIN            15  // Row 17 Left Outer (A_DIR)
#endif
#if N_ABC_MOTORS >= 2
#define M4_DIRECTION_PORT           GPIOD
#define M4_DIRECTION_PIN            0   // Row 10 Left Outer (B_DIR)
#endif
#if N_ABC_MOTORS >= 3
#define M5_DIRECTION_PORT           GPIOC
#define M5_DIRECTION_PIN            7   // Row 16 Left Outer (C_DIR)
#endif
#define DIRECTION_OUTMODE           GPIO_SINGLE

// Common stepper/servo drive enable output (5V tolerant FT, Row 4 Right Inner)
#define STEPPERS_ENABLE_PORT        GPIOE
#define STEPPERS_ENABLE_PIN         6

// Homing / hard limit switch input pins (5V tolerant FT, PC817 Active-LOW, unique EXTI lines 14,13,12,11,9,8)
#define X_LIMIT_PORT                GPIOB
#define X_LIMIT_PIN                 14  // EXTI14 (Row 21 Left Inner)
#define Y_LIMIT_PORT                GPIOB
#define Y_LIMIT_PIN                 13  // EXTI13 (Row 22 Left Outer)
#define Z_LIMIT_PORT                GPIOB
#define Z_LIMIT_PIN                 12  // EXTI12 (Row 22 Left Inner)
#if N_ABC_MOTORS >= 1
#define M3_LIMIT_PORT               GPIOB
#define M3_LIMIT_PIN                11  // EXTI11 (Row 20 Right Outer, A_LIMIT)
#endif
#if N_ABC_MOTORS >= 2
#define M4_LIMIT_PORT               GPIOD
#define M4_LIMIT_PIN                9   // EXTI9  (Row 20 Left Outer, B_LIMIT)
#endif
#if N_ABC_MOTORS >= 3
#define M5_LIMIT_PORT               GPIOA
#define M5_LIMIT_PIN                8   // EXTI8  (Row 14 Left Inner, C_LIMIT)
#endif
#define LIMIT_INMODE                GPIO_SINGLE

// Relay module outputs (4 channels, 2x2 block on Rows 13-14 Right)
#define AUXOUTPUT0_PORT             GPIOB   // CH1: SPINDLE_ENABLE (TIM3_CH4 PWM capable)
#define AUXOUTPUT0_PIN              1
#define AUXOUTPUT1_PORT             GPIOB   // CH2: SPINDLE_DIR
#define AUXOUTPUT1_PIN              0
#define AUXOUTPUT2_PORT             GPIOC   // CH3: COOLANT_FLOOD + MIST unified relay
#define AUXOUTPUT2_PIN              4
#define AUXOUTPUT3_PORT             GPIOC   // CH4: AUX_RELAY (M62-M65)
#define AUXOUTPUT3_PIN              5

// Driver spindle pins
#if DRIVER_SPINDLE_ENABLE & SPINDLE_ENA
#define SPINDLE_ENABLE_PORT         AUXOUTPUT0_PORT
#define SPINDLE_ENABLE_PIN          AUXOUTPUT0_PIN
#endif
#if DRIVER_SPINDLE_ENABLE & SPINDLE_PWM
#define SPINDLE_PWM_PORT            AUXOUTPUT0_PORT
#define SPINDLE_PWM_PIN             AUXOUTPUT0_PIN
#endif
#if DRIVER_SPINDLE_ENABLE & SPINDLE_DIR
#define SPINDLE_DIRECTION_PORT      AUXOUTPUT1_PORT
#define SPINDLE_DIRECTION_PIN       AUXOUTPUT1_PIN
#endif

// Coolant enable output pins (unified single relay channel)
#if COOLANT_ENABLE & COOLANT_FLOOD
#define COOLANT_FLOOD_PORT          AUXOUTPUT2_PORT
#define COOLANT_FLOOD_PIN           AUXOUTPUT2_PIN
#endif

// Control, Probe & 6-Axis Servo Encoder Z-Phase Index inputs (all 5V tolerant FT, PC817 Active-LOW)
// Every pin has a 100% unique EXTI line across the entire MCU (EXTI4 reserved for onboard SD.detect PD4),
// AND all 6 Z-phase pins also map to dedicated Hardware Timer Input Capture channels (TIM2/TIM13/TIM14).
#define AUXINPUT0_PORT              GPIOD   // RESET / E-STOP (EXTI5)
#define AUXINPUT0_PIN               5
#define AUXINPUT1_PORT              GPIOA   // PROBE (EXTI15)
#define AUXINPUT1_PIN               15
#define AUXINPUT2_PORT              GPIOA   // X_INDEX: Servo X Z-Phase (EXTI0 + TIM2_CH1 AF1)
#define AUXINPUT2_PIN               0
#define AUXINPUT3_PORT              GPIOA   // Y_INDEX: Servo Y Z-Phase (EXTI1 + TIM2_CH2 AF1)
#define AUXINPUT3_PIN               1
#define AUXINPUT4_PORT              GPIOA   // Z_INDEX: Servo Z Z-Phase (EXTI2 + TIM2_CH3 AF1)
#define AUXINPUT4_PIN               2
#define AUXINPUT5_PORT              GPIOA   // A_INDEX: Servo A Z-Phase (EXTI3 + TIM2_CH4 AF1)
#define AUXINPUT5_PIN               3
#define AUXINPUT6_PORT              GPIOA   // B_INDEX: Servo B Z-Phase (EXTI6 + TIM13_CH1 AF9)
#define AUXINPUT6_PIN               6
#define AUXINPUT7_PORT              GPIOA   // C_INDEX: Servo C Z-Phase (EXTI7 + TIM14_CH1 AF9)
#define AUXINPUT7_PIN               7

// Semantic aliases for 6-Axis Servo Encoder Z-Phase Index pins
#define X_INDEX_PORT                AUXINPUT2_PORT
#define X_INDEX_PIN                 AUXINPUT2_PIN
#define Y_INDEX_PORT                AUXINPUT3_PORT
#define Y_INDEX_PIN                 AUXINPUT3_PIN
#define Z_INDEX_PORT                AUXINPUT4_PORT
#define Z_INDEX_PIN                 AUXINPUT4_PIN
#define A_INDEX_PORT                AUXINPUT5_PORT
#define A_INDEX_PIN                 AUXINPUT5_PIN
#define B_INDEX_PORT                AUXINPUT6_PORT
#define B_INDEX_PIN                 AUXINPUT6_PIN
#define C_INDEX_PORT                AUXINPUT7_PORT
#define C_INDEX_PIN                 AUXINPUT7_PIN

#if CONTROL_ENABLE & CONTROL_HALT
#define RESET_PORT                  AUXINPUT0_PORT
#define RESET_PIN                   AUXINPUT0_PIN
#endif

#if PROBE_ENABLE
#define PROBE_PORT                  AUXINPUT1_PORT
#define PROBE_PIN                   AUXINPUT1_PIN
#endif

// Onboard MicroSD (SDMMC1) - EXTI4 (PD4) remains completely unconflicted/reserved for SD.detect (SB2)
#if SDCARD_ENABLE
#define SDCARD_SDIO                 1
#endif

// WIZnet W5500 Ethernet (SPI4: PE12=SCK, PE13=MISO, PE14=MOSI)
#if ETHERNET_ENABLE && defined(_WIZCHIP_)
#undef SPI_ENABLE
#define SPI_ENABLE                  1
#define SPI_PORT                    4
#define SPI_CS_PORT                 GPIOE
#define SPI_CS_PIN                  11
#define WIZNET_CS_PORT              SPI_CS_PORT
#define WIZNET_CS_PIN               SPI_CS_PIN
#define SPI_IRQ_PORT                GPIOD
#define SPI_IRQ_PIN                 10  // EXTI10
#define SPI_RST_PORT                GPIOE
#define SPI_RST_PIN                 15
#endif

// EOF
