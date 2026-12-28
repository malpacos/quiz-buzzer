// nRF52840 SuperMini / nice!nano. Arduino pin number == nRF GPIO number:
// P0.xx is xx, P1.xx is 32 + xx.
#ifndef VARIANT_SUPERMINI_H_
#define VARIANT_SUPERMINI_H_

#define VARIANT_MCK (64000000ul)
#define USE_LFXO // 32 kHz crystal

#include "WVariant.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PINS_COUNT         (48)
#define NUM_DIGITAL_PINS   (48)
#define NUM_ANALOG_INPUTS  (3)
#define NUM_ANALOG_OUTPUTS (0)

#define PIN_LED1     (15)
#define LED_BUILTIN  PIN_LED1
#define LED_RED      PIN_LED1
#define LED_BLUE     PIN_LED1
#define LED_CONN     PIN_LED1
#define LED_STATE_ON 1

#define PIN_A0 (2)
#define PIN_A1 (29)
#define PIN_A2 (31)
static const uint8_t A0 = PIN_A0;
static const uint8_t A1 = PIN_A1;
static const uint8_t A2 = PIN_A2;
#define ADC_RESOLUTION 14

// The core and its libraries need these to exist; the firmware does not use them.
#define PIN_SERIAL1_RX (8)
#define PIN_SERIAL1_TX (6)
#define SPI_INTERFACES_COUNT 1
#define PIN_SPI_MISO (45)
#define PIN_SPI_MOSI (10)
#define PIN_SPI_SCK  (43)
static const uint8_t SS   = 9;
static const uint8_t MOSI = PIN_SPI_MOSI;
static const uint8_t MISO = PIN_SPI_MISO;
static const uint8_t SCK  = PIN_SPI_SCK;
#define WIRE_INTERFACES_COUNT 1
#define PIN_WIRE_SDA (17)
#define PIN_WIRE_SCL (20)

#ifdef __cplusplus
}
#endif

#endif
