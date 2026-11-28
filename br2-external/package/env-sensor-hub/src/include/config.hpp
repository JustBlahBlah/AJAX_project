#pragma once

#include <cstdint>
#include <string>

#include "board_pins.hpp"

namespace envhub {

inline constexpr const char* kAppVersion = "1.0.0";

struct Config {
    std::string csv_path = "/var/lib/envhub/sensors.csv";
    std::string log_file;
    std::string gpio_chip = hw::kDefaultGpioChip;
    std::string sysfs_root = "/sys";

    uint32_t interval_ms = 5000;
    uint32_t debounce_ms = 50;

    // Temperature thresholds (degrees Celsius)
    double temp_warn_low = 18.0;
    double temp_warn_high = 28.0;
    double temp_crit_high = 35.0;
    double temp_diff_crit = 5.0;

    // Illuminance threshold (lux)
    double lux_warn_low = 50.0;

    // Operational modes
    bool oneshot = false;
    bool mock_gpio = false;
    bool verbose = false;
    bool show_help = false;
    bool show_version = false;
};

bool parse_args(int argc, char* argv[], Config& cfg, std::string& error_msg);
void print_usage(const char* prog_name);
void print_version();

}  // namespace envhub

