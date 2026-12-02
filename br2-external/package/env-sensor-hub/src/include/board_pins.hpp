#pragma once

#include <cstdint>

/*
 * Hardware pinout and bus constants for Raspberry Pi 5 Rev 1.1
 *
 * Physical 40-pin header -> RP1 GPIO -> Linux interface mapping:
 *   Pin 17 : 3.3V VCC power rail (hardware rail, always on)
 *   Pin 6,9,14,20,25,30,34,39 : GND
 *   Pin 3  (GPIO2)    : I2C1 SDA -> BME280 (0x76), BH1750 (0x23) [kernel i2c-1]
 *   Pin 5  (GPIO3)    : I2C1 SCL -> BME280 (0x76), BH1750 (0x23) [kernel i2c-1]
 *   Pin 7  (GPIO4)    : 1-Wire DQ -> DS18B20 (KY-001)            [kernel
 * w1-gpio] Pin 8  (GPIO14)   : UART0 TXD0 -> USB-UART RX (115200 8N1) [console
 * ttyAMA0] Pin 10 (GPIO15)   : UART0 RXD0 -> USB-UART TX (115200 8N1) [console
 * ttyAMA0] Pin 29 (GPIO5)    : BT1 (KY-004, active-low) [libgpiod v2] Pin 13
 * (GPIO27)   : BT2 (KY-004, active-low)                 [libgpiod v2] Pin 33
 * (GPIO13)   : G_LED (Traffic light Green, active-high) [libgpiod v2] Pin 35
 * (GPIO19)   : Y_LED (Traffic light Yellow, active-high)[libgpiod v2] Pin 37
 * (GPIO26)   : R_LED (Traffic light Red, active-high)   [libgpiod v2]
 */

namespace envhub::hw {

// Physical 40-pin header pin used for 3.3V VCC wiring
inline constexpr unsigned kVccHeaderPin = 17;

// Default Linux GPIO character device on Raspberry Pi 5
inline constexpr const char* kDefaultGpioChip = "/dev/gpiochip0";

// Device Tree gpio-line-names
inline constexpr const char* kLineNameLedGreen = "G_LED";
inline constexpr const char* kLineNameLedYellow = "Y_LED";
inline constexpr const char* kLineNameLedRed = "R_LED";
inline constexpr const char* kLineNameBtnPause = "BT1";
inline constexpr const char* kLineNameBtnSample = "BT2";

// Fallback RP1 GPIO offsets if DT line names are not populated
inline constexpr unsigned kRp1GpioLedGreen = 13;   // Physical Pin 33
inline constexpr unsigned kRp1GpioLedYellow = 19;  // Physical Pin 35
inline constexpr unsigned kRp1GpioLedRed = 26;     // Physical Pin 37
inline constexpr unsigned kRp1GpioBtnPause = 5;    // Physical Pin 29
inline constexpr unsigned kRp1GpioBtnSample = 27;  // Physical Pin 13

// Kernel-owned bus pins
inline constexpr unsigned kRp1GpioI2c1Sda = 2;  // Physical Pin 3
inline constexpr unsigned kRp1GpioI2c1Scl = 3;  // Physical Pin 5
inline constexpr unsigned kRp1GpioW1Dq = 4;     // Physical Pin 7

// I2C 7-bit slave addresses on /dev/i2c-1
inline constexpr uint8_t kI2cAddrBme280 = 0x76;
inline constexpr uint8_t kI2cAddrBh1750 = 0x23;  // ADDR pin tied to GND

}  // namespace envhub::hw
