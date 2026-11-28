#include "board_pins.hpp"
#include "config.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

bool parse_vec(const std::vector<std::string>& args, envhub::Config& cfg, std::string& err) {
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (const auto& s : args) {
        argv.push_back(const_cast<char*>(s.c_str()));
    }
    return envhub::parse_args(static_cast<int>(argv.size()), argv.data(), cfg, err);
}

void test_board_pinout_constants() {
    assert(envhub::hw::kVccHeaderPin == 17);
    assert(std::string(envhub::hw::kDefaultGpioChip) == "/dev/gpiochip0");
    assert(envhub::hw::kRp1GpioI2c1Sda == 2);
    assert(envhub::hw::kRp1GpioI2c1Scl == 3);
    assert(envhub::hw::kRp1GpioW1Dq == 4);
    assert(envhub::hw::kRp1GpioBtnPause == 5);
    assert(envhub::hw::kRp1GpioLedGreen == 13);
    assert(envhub::hw::kRp1GpioLedYellow == 19);
    assert(envhub::hw::kRp1GpioLedRed == 26);
    assert(envhub::hw::kRp1GpioBtnSample == 27);
    assert(envhub::hw::kI2cAddrBme280 == 0x76);
    assert(envhub::hw::kI2cAddrBh1750 == 0x23);
    std::cout << "[PASS] test_board_pinout_constants\n";
}

void test_config_defaults_and_overrides() {
    envhub::Config cfg;
    std::string err;
    assert(parse_vec({"env-sensor-hub"}, cfg, err));
    assert(cfg.csv_path == "/var/lib/envhub/sensors.csv");
    assert(cfg.gpio_chip == "/dev/gpiochip0");
    assert(cfg.sysfs_root == "/sys");
    assert(cfg.interval_ms == 5000);
    assert(cfg.debounce_ms == 50);
    assert(std::fabs(cfg.temp_warn_low - 18.0) < 1e-9);
    assert(std::fabs(cfg.temp_warn_high - 28.0) < 1e-9);
    assert(std::fabs(cfg.temp_crit_high - 35.0) < 1e-9);
    assert(std::fabs(cfg.temp_diff_crit - 5.0) < 1e-9);
    assert(std::fabs(cfg.lux_warn_low - 50.0) < 1e-9);
    assert(!cfg.oneshot && !cfg.mock_gpio && !cfg.verbose);

    envhub::Config custom;
    assert(parse_vec({"env-sensor-hub",
                      "--csv-path", "/tmp/out.csv",
                      "--log-file", "/tmp/hub.log",
                      "--gpio-chip", "/dev/gpiochip4",
                      "--sysfs-root", "/tmp/fake-sys",
                      "--interval-ms", "2000",
                      "--debounce-ms", "80",
                      "--temp-warn-low", "16.5",
                      "--temp-warn-high", "27.5",
                      "--temp-crit-high", "36.0",
                      "--temp-diff-crit", "4.5",
                      "--lux-warn-low", "25.0",
                      "--oneshot",
                      "--mock-gpio",
                      "-v"},
                     custom, err));
    assert(custom.csv_path == "/tmp/out.csv");
    assert(custom.log_file == "/tmp/hub.log");
    assert(custom.gpio_chip == "/dev/gpiochip4");
    assert(custom.sysfs_root == "/tmp/fake-sys");
    assert(custom.interval_ms == 2000);
    assert(custom.debounce_ms == 80);
    assert(std::fabs(custom.temp_warn_low - 16.5) < 1e-9);
    assert(std::fabs(custom.temp_warn_high - 27.5) < 1e-9);
    assert(std::fabs(custom.temp_crit_high - 36.0) < 1e-9);
    assert(std::fabs(custom.temp_diff_crit - 4.5) < 1e-9);
    assert(std::fabs(custom.lux_warn_low - 25.0) < 1e-9);
    assert(custom.oneshot && custom.mock_gpio && custom.verbose);

    envhub::Config help_cfg;
    assert(parse_vec({"env-sensor-hub", "--help"}, help_cfg, err));
    assert(help_cfg.show_help);

    envhub::Config ver_cfg;
    assert(parse_vec({"env-sensor-hub", "--version"}, ver_cfg, err));
    assert(ver_cfg.show_version);
    std::cout << "[PASS] test_config_defaults_and_overrides\n";
}

void test_config_validation_errors() {
    envhub::Config cfg;
    std::string err;

    assert(!parse_vec({"env-sensor-hub", "--unknown-flag"}, cfg, err));
    assert(!err.empty());

    assert(!parse_vec({"env-sensor-hub", "--interval-ms"}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--interval-ms", "100"}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--interval-ms", "-1000"}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--debounce-ms", "-5"}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--csv-path", ""}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--lux-warn-low", "-1"}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--temp-diff-crit", "0"}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--temp-warn-low", "30", "--temp-warn-high", "25"}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--temp-warn-high", "40", "--temp-crit-high", "35"}, cfg, err));
    assert(!parse_vec({"env-sensor-hub", "--temp-warn-low", "nan"}, cfg, err));
    std::cout << "[PASS] test_config_validation_errors\n";
}

}  // namespace

int main() {
    test_board_pinout_constants();
    test_config_defaults_and_overrides();
    test_config_validation_errors();
    std::cout << "All unit tests PASSED.\n";
    return 0;
}
