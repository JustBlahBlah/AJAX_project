#include "config.hpp"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>

namespace envhub {

namespace {

bool parse_u32(const char* str, uint32_t& out) {
    if (!str || *str == '\0' || str[0] == '-' || str[0] == '+') {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    unsigned long val = std::strtoul(str, &end, 10);
    if (errno != 0 || !end || *end != '\0' || val > 0xFFFFFFFFUL) {
        return false;
    }
    out = static_cast<uint32_t>(val);
    return true;
}

bool parse_double(const char* str, double& out) {
    if (!str || *str == '\0') {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    double val = std::strtod(str, &end);
    if (errno != 0 || !end || *end != '\0' || !std::isfinite(val)) {
        return false;
    }
    out = val;
    return true;
}

}  // namespace

void print_usage(const char* prog_name) {
    std::cout
        << "Usage: " << prog_name << " [OPTIONS]\n"
        << "\n"
        << "Environmental Sensor Hub daemon (RPi5: BME280 + BH1750 + DS18B20 + libgpiod v2)\n"
        << "\n"
        << "Options:\n"
        << "  --csv-path PATH         Output CSV file (default: /var/lib/envhub/sensors.csv)\n"
        << "  --log-file PATH         Diagnostic log file (default: stderr)\n"
        << "  --interval-ms MS        Sampling period in ms (default: 5000, min: 500)\n"
        << "  --gpio-chip PATH        GPIO chip device (default: /dev/gpiochip0)\n"
        << "  --sysfs-root PATH       Root of sysfs tree (default: /sys)\n"
        << "  --temp-warn-low C       Low-temperature warning threshold (default: 18.0)\n"
        << "  --temp-warn-high C      High-temperature warning threshold (default: 28.0)\n"
        << "  --temp-crit-high C      Critical temperature threshold (default: 35.0)\n"
        << "  --temp-diff-crit C      Critical |T_bme280 - T_ds18b20| diff (default: 5.0)\n"
        << "  --lux-warn-low LUX      Low-illuminance warning threshold (default: 50.0)\n"
        << "  --debounce-ms MS        Button debounce interval in ms (default: 50)\n"
        << "  --oneshot               Take one reading, log to CSV, and exit\n"
        << "  --mock-gpio             Use in-memory mock GPIO instead of /dev/gpiochip*\n"
        << "  -v, --verbose           Print each sample to log output\n"
        << "  --version               Print version and pinout summary\n"
        << "  -h, --help              Show this help message\n";
}

void print_version() {
    std::cout << "env-sensor-hub " << kAppVersion << " (Raspberry Pi 5 / RP1)\n"
              << "  VCC 3.3V header pin: Pin " << hw::kVccHeaderPin << "\n"
              << "  I2C1 (/dev/i2c-1):   SDA=GPIO" << hw::kRp1GpioI2c1Sda << " SCL=GPIO"
              << hw::kRp1GpioI2c1Scl << " BME280=0x" << std::hex
              << static_cast<unsigned>(hw::kI2cAddrBme280) << " BH1750=0x"
              << static_cast<unsigned>(hw::kI2cAddrBh1750) << std::dec << "\n"
              << "  1-Wire (DS18B20):    DQ=GPIO" << hw::kRp1GpioW1Dq << "\n"
              << "  GPIO chip:           " << hw::kDefaultGpioChip << " (pinctrl-rp1)\n"
              << "  LEDs:                " << hw::kLineNameLedGreen << "=GPIO"
              << hw::kRp1GpioLedGreen << " " << hw::kLineNameLedYellow << "=GPIO"
              << hw::kRp1GpioLedYellow << " " << hw::kLineNameLedRed << "=GPIO"
              << hw::kRp1GpioLedRed << "\n"
              << "  Buttons:             " << hw::kLineNameBtnPause << "=GPIO"
              << hw::kRp1GpioBtnPause << " " << hw::kLineNameBtnSample << "=GPIO"
              << hw::kRp1GpioBtnSample << "\n";
}

bool parse_args(int argc, char* argv[], Config& cfg, std::string& error_msg) {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto require_value = [&](const char*& val) -> bool {
            if (i + 1 >= argc) {
                error_msg = "Missing value for option: " + arg;
                return false;
            }
            val = argv[++i];
            return true;
        };

        const char* val = nullptr;
        if (arg == "-h" || arg == "--help") {
            cfg.show_help = true;
            return true;
        } else if (arg == "--version") {
            cfg.show_version = true;
            return true;
        } else if (arg == "-v" || arg == "--verbose") {
            cfg.verbose = true;
        } else if (arg == "--oneshot") {
            cfg.oneshot = true;
        } else if (arg == "--mock-gpio") {
            cfg.mock_gpio = true;
        } else if (arg == "--csv-path") {
            if (!require_value(val)) return false;
            cfg.csv_path = val;
        } else if (arg == "--log-file") {
            if (!require_value(val)) return false;
            cfg.log_file = val;
        } else if (arg == "--gpio-chip") {
            if (!require_value(val)) return false;
            cfg.gpio_chip = val;
        } else if (arg == "--sysfs-root") {
            if (!require_value(val)) return false;
            cfg.sysfs_root = val;
        } else if (arg == "--interval-ms") {
            if (!require_value(val) || !parse_u32(val, cfg.interval_ms) || cfg.interval_ms < 500) {
                error_msg = "Invalid --interval-ms (must be >= 500)";
                return false;
            }
        } else if (arg == "--debounce-ms") {
            if (!require_value(val) || !parse_u32(val, cfg.debounce_ms)) {
                error_msg = "Invalid --debounce-ms";
                return false;
            }
        } else if (arg == "--temp-warn-low") {
            if (!require_value(val) || !parse_double(val, cfg.temp_warn_low)) {
                error_msg = "Invalid --temp-warn-low";
                return false;
            }
        } else if (arg == "--temp-warn-high") {
            if (!require_value(val) || !parse_double(val, cfg.temp_warn_high)) {
                error_msg = "Invalid --temp-warn-high";
                return false;
            }
        } else if (arg == "--temp-crit-high") {
            if (!require_value(val) || !parse_double(val, cfg.temp_crit_high)) {
                error_msg = "Invalid --temp-crit-high";
                return false;
            }
        } else if (arg == "--temp-diff-crit") {
            if (!require_value(val) || !parse_double(val, cfg.temp_diff_crit) ||
                cfg.temp_diff_crit <= 0.0) {
                error_msg = "Invalid --temp-diff-crit";
                return false;
            }
        } else if (arg == "--lux-warn-low") {
            if (!require_value(val) || !parse_double(val, cfg.lux_warn_low) ||
                cfg.lux_warn_low < 0.0) {
                error_msg = "Invalid --lux-warn-low";
                return false;
            }
        } else {
            error_msg = "Unknown option: " + arg;
            return false;
        }
    }

    if (cfg.csv_path.empty()) {
        error_msg = "--csv-path must not be empty";
        return false;
    }
    if (cfg.temp_warn_low >= cfg.temp_warn_high) {
        error_msg = "--temp-warn-low must be strictly less than --temp-warn-high";
        return false;
    }
    if (cfg.temp_warn_high > cfg.temp_crit_high) {
        error_msg = "--temp-warn-high must be <= --temp-crit-high";
        return false;
    }

    return true;
}

}  // namespace envhub
