#include <sys/stat.h>
#include <unistd.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "board_pins.hpp"
#include "config.hpp"
#include "csv_logger.hpp"
#include "gpio_controller.hpp"
#include "hub_service.hpp"
#include "sensors.hpp"

namespace {

class FakeSensorReader : public envhub::ISensorReader {
public:
    envhub::SensorReading next_reading;
    envhub::SensorReading read_all() override { return next_reading; }
};

bool parse_vec(const std::vector<std::string>& args, envhub::Config& cfg, std::string& err) {
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (const auto& s : args) {
        argv.push_back(const_cast<char*>(s.c_str()));
    }
    return envhub::parse_args(static_cast<int>(argv.size()), argv.data(), cfg, err);
}

void write_file_str(const std::string& path, const std::string& data) {
    std::ofstream ofs(path, std::ios::trunc);
    assert(ofs.is_open());
    ofs << data;
    assert(ofs.good());
}

void mkdir_or_assert(const std::string& path) {
    int rc = mkdir(path.c_str(), 0755);
    assert(rc == 0);
}

std::vector<std::string> read_lines(const std::string& path) {
    std::ifstream ifs(path);
    assert(ifs.is_open());
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(ifs, line)) {
        lines.push_back(line);
    }
    return lines;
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
                      "--csv-path",
                      "/tmp/out.csv",
                      "--log-file",
                      "/tmp/hub.log",
                      "--gpio-chip",
                      "/dev/gpiochip4",
                      "--sysfs-root",
                      "/tmp/fake-sys",
                      "--interval-ms",
                      "2000",
                      "--debounce-ms",
                      "80",
                      "--temp-warn-low",
                      "16.5",
                      "--temp-warn-high",
                      "27.5",
                      "--temp-crit-high",
                      "36.0",
                      "--temp-diff-crit",
                      "4.5",
                      "--lux-warn-low",
                      "25.0",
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
    assert(custom.oneshot && custom.mock_gpio && custom.verbose);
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
    assert(!parse_vec({"env-sensor-hub", "--temp-warn-low", "30", "--temp-warn-high", "25"}, cfg,
                      err));
    assert(!parse_vec({"env-sensor-hub", "--temp-warn-high", "40", "--temp-crit-high", "35"}, cfg,
                      err));
    assert(!parse_vec({"env-sensor-hub", "--temp-warn-low", "nan"}, cfg, err));
    std::cout << "[PASS] test_config_validation_errors\n";
}

void test_sysfs_sensor_reader_scaling_and_recovery() {
    char tmpl[] = "/tmp/envhub-sysfs-XXXXXX";
    char* root_cstr = mkdtemp(tmpl);
    assert(root_cstr != nullptr);
    const std::string root(root_cstr);

    mkdir_or_assert(root + "/bus");
    mkdir_or_assert(root + "/bus/iio");
    mkdir_or_assert(root + "/bus/iio/devices");
    mkdir_or_assert(root + "/bus/iio/devices/iio:device0");
    mkdir_or_assert(root + "/bus/iio/devices/iio:device1");
    mkdir_or_assert(root + "/bus/w1");
    mkdir_or_assert(root + "/bus/w1/devices");
    mkdir_or_assert(root + "/bus/w1/devices/28-00000097c793");

    write_file_str(root + "/bus/iio/devices/iio:device0/name", "bme280\n");
    write_file_str(root + "/bus/iio/devices/iio:device0/in_temp_input", "22510.000000000\n");
    write_file_str(root + "/bus/iio/devices/iio:device0/in_humidityrelative_input",
                   "31729.492187500\n");
    write_file_str(root + "/bus/iio/devices/iio:device0/in_pressure_input", "102.038152343\n");

    write_file_str(root + "/bus/iio/devices/iio:device1/name", "bh1750\n");
    write_file_str(root + "/bus/iio/devices/iio:device1/in_illuminance_raw", "192\n");
    write_file_str(root + "/bus/iio/devices/iio:device1/in_illuminance_scale", "0.833333\n");

    write_file_str(root + "/bus/w1/devices/28-00000097c793/temperature", "21812\n");

    envhub::SysfsSensorReader reader(root);
    envhub::SensorReading r = reader.read_all();
    assert(!r.has_error());
    assert(r.bme280_temp_c.has_value() && std::fabs(*r.bme280_temp_c - 22.51) < 1e-3);
    assert(r.bme280_humidity_pct.has_value() && std::fabs(*r.bme280_humidity_pct - 31.7295) < 1e-3);
    assert(r.bme280_pressure_hpa.has_value() &&
           std::fabs(*r.bme280_pressure_hpa - 1020.3815) < 1e-3);
    assert(r.bh1750_lux.has_value() && std::fabs(*r.bh1750_lux - 159.999936) < 1e-3);
    assert(r.ds18b20_temp_c.has_value() && std::fabs(*r.ds18b20_temp_c - 21.812) < 1e-3);

    assert(std::remove((root + "/bus/w1/devices/28-00000097c793/temperature").c_str()) == 0);
    envhub::SensorReading r_err = reader.read_all();
    assert(r_err.has_error());
    assert(r_err.errors == "DS18B20_READ_ERR");
    assert(!r_err.ds18b20_temp_c.has_value());
    assert(r_err.bme280_temp_c.has_value());
    assert(r_err.bh1750_lux.has_value());

    write_file_str(root + "/bus/w1/devices/28-00000097c793/w1_slave",
                   "5d 01 4b 46 7f ff 0c 10 35 : crc=35 YES\n"
                   "5d 01 4b 46 7f ff 0c 10 35 t=23250\n");
    envhub::SensorReading r_rec = reader.read_all();
    assert(!r_rec.has_error());
    assert(r_rec.ds18b20_temp_c.has_value() && std::fabs(*r_rec.ds18b20_temp_c - 23.25) < 1e-3);

    std::string cmd = "rm -rf " + root;
    assert(std::system(cmd.c_str()) == 0);
    std::cout << "[PASS] test_sysfs_sensor_reader_scaling_and_recovery\n";
}

void test_csv_logger_header_and_append() {
    char tmpl[] = "/tmp/envhub-csv-XXXXXX";
    char* dir_cstr = mkdtemp(tmpl);
    assert(dir_cstr != nullptr);
    const std::string base(dir_cstr);
    const std::string csv_path = base + "/nested/sensors.csv";

    envhub::CsvLogger logger(csv_path);
    std::string err;
    assert(logger.init(err));

    envhub::SensorReading ok;
    ok.bme280_temp_c = 22.51;
    ok.bme280_humidity_pct = 31.73;
    ok.bme280_pressure_hpa = 1020.38;
    ok.ds18b20_temp_c = 21.81;
    ok.bh1750_lux = 160.0;
    assert(logger.append("TIMER", ok, "NORMAL", 12.3, err));
    assert(logger.init(err));

    envhub::SensorReading degraded;
    degraded.bme280_temp_c = 23.0;
    degraded.errors = "DS18B20_MISSING;BH1750_READ_ERR";
    assert(logger.append("BUTTON", degraded, "ERROR", 25.0, err));

    auto lines = read_lines(csv_path);
    assert(lines.size() == 3);
    assert(lines[0] ==
           "timestamp_utc,uptime_s,trigger,bme280_temp_c,bme280_hum_pct,"
           "bme280_press_hpa,ds18b20_temp_c,bh1750_lux,status,errors");
    assert(lines[1].find(",12.3,TIMER,22.51,31.73,1020.38,21.81,160.00,NORMAL,") !=
           std::string::npos);
    assert(lines[2].find(",25.0,BUTTON,23.00,,,,,ERROR,DS18B20_MISSING;BH1750_READ_ERR") !=
           std::string::npos);

    std::string cmd = "rm -rf " + base;
    assert(std::system(cmd.c_str()) == 0);
    std::cout << "[PASS] test_csv_logger_header_and_append\n";
}

void test_fsm_state_evaluation_and_leds() {
    envhub::Config cfg;

    envhub::SensorReading r;
    r.bme280_temp_c = 22.0;
    r.ds18b20_temp_c = 21.8;
    r.bh1750_lux = 180.0;
    assert(envhub::evaluate_state(r, false, cfg) == envhub::HubState::Normal);
    assert(envhub::evaluate_state(r, true, cfg) == envhub::HubState::Paused);

    // Warning: low lux
    r.bh1750_lux = 12.0;
    assert(envhub::evaluate_state(r, false, cfg) == envhub::HubState::Warning);
    r.bh1750_lux = 180.0;

    // Warning: low temperature
    r.bme280_temp_c = 17.5;
    assert(envhub::evaluate_state(r, false, cfg) == envhub::HubState::Warning);

    // Warning: high temperature (28..35 C)
    r.bme280_temp_c = 29.5;
    r.ds18b20_temp_c = 29.0;
    assert(envhub::evaluate_state(r, false, cfg) == envhub::HubState::Warning);

    // Critical: temperature > 35 C
    r.ds18b20_temp_c = 35.5;
    assert(envhub::evaluate_state(r, false, cfg) == envhub::HubState::Critical);

    // Critical: |T_bme280 - T_ds18b20| > 5 C
    r.bme280_temp_c = 22.0;
    r.ds18b20_temp_c = 28.0;
    assert(envhub::evaluate_state(r, false, cfg) == envhub::HubState::Critical);

    // SensorError overrides Critical when not paused
    r.errors = "BH1750_READ_ERR";
    assert(envhub::evaluate_state(r, false, cfg) == envhub::HubState::SensorError);
    assert(envhub::evaluate_state(r, true, cfg) == envhub::HubState::Paused);

    // LED patterns
    // Normal: heartbeat OFF during dip [1000..1150), solid green ON at 1150+
    assert((envhub::compute_leds(envhub::HubState::Normal, 1050, 1150) ==
            envhub::LedState{false, false, false}));
    assert((envhub::compute_leds(envhub::HubState::Normal, 1150, 1150) ==
            envhub::LedState{true, false, false}));
    // Warning: solid yellow
    assert((envhub::compute_leds(envhub::HubState::Warning, 0, 0) ==
            envhub::LedState{false, true, false}));
    // Paused: yellow 1 Hz (500ms ON, 500ms OFF)
    assert((envhub::compute_leds(envhub::HubState::Paused, 100, 0) ==
            envhub::LedState{false, true, false}));
    assert((envhub::compute_leds(envhub::HubState::Paused, 600, 0) ==
            envhub::LedState{false, false, false}));
    // Critical: solid red
    assert((envhub::compute_leds(envhub::HubState::Critical, 0, 0) ==
            envhub::LedState{false, false, true}));
    // SensorError: red 4 Hz (125ms ON, 125ms OFF)
    assert((envhub::compute_leds(envhub::HubState::SensorError, 50, 0) ==
            envhub::LedState{false, false, true}));
    assert((envhub::compute_leds(envhub::HubState::SensorError, 150, 0) ==
            envhub::LedState{false, false, false}));

    std::cout << "[PASS] test_fsm_state_evaluation_and_leds\n";
}

void test_hub_service_buttons_and_recovery() {
    char tmpl[] = "/tmp/envhub-svc-XXXXXX";
    char* dir_cstr = mkdtemp(tmpl);
    assert(dir_cstr != nullptr);
    const std::string base(dir_cstr);

    envhub::Config cfg;
    cfg.csv_path = base + "/sensors.csv";
    cfg.log_file = base + "/hub.log";

    envhub::CsvLogger logger(cfg.csv_path);
    std::string err;
    assert(logger.init(err));

    envhub::MockGpioController gpio;
    assert(gpio.init(err));

    FakeSensorReader sensors;
    sensors.next_reading.bme280_temp_c = 22.0;
    sensors.next_reading.bme280_humidity_pct = 40.0;
    sensors.next_reading.bme280_pressure_hpa = 1013.25;
    sensors.next_reading.ds18b20_temp_c = 21.9;
    sensors.next_reading.bh1750_lux = 200.0;

    envhub::HubService svc(cfg, sensors, gpio, logger);

    // 1. Startup sample -> Normal
    assert(svc.perform_sample("STARTUP", 1000));
    assert(svc.state() == envhub::HubState::Normal);
    assert(!svc.is_paused());

    // 2. BT1 press -> Paused
    svc.handle_button_event(envhub::ButtonEvent::PauseToggle, 2000);
    assert(svc.is_paused());
    assert(svc.state() == envhub::HubState::Paused);

    // 3. BT2 manual snapshot while paused -> logs actual WARNING status, stays Paused
    sensors.next_reading.bh1750_lux = 10.0;
    svc.handle_button_event(envhub::ButtonEvent::ForceSample, 3000);
    assert(svc.is_paused());
    assert(svc.state() == envhub::HubState::Paused);

    // 4. BT1 press -> Resumed, takes immediate RESUME sample -> Warning (solid yellow)
    svc.handle_button_event(envhub::ButtonEvent::PauseToggle, 4000);
    assert(!svc.is_paused());
    assert(svc.state() == envhub::HubState::Warning);
    assert((gpio.current_leds() == envhub::LedState{false, true, false}));

    // 5. Sensor error -> SensorError, then recovery -> Normal
    sensors.next_reading.ds18b20_temp_c.reset();
    sensors.next_reading.errors = "DS18B20_MISSING";
    assert(svc.perform_sample("TIMER", 5000));
    assert(svc.state() == envhub::HubState::SensorError);

    sensors.next_reading.ds18b20_temp_c = 22.1;
    sensors.next_reading.bh1750_lux = 150.0;
    sensors.next_reading.errors.clear();
    assert(svc.perform_sample("TIMER", 6000));
    assert(svc.state() == envhub::HubState::Normal);

    auto lines = read_lines(cfg.csv_path);
    // Header + STARTUP + BUTTON + RESUME + TIMER(ERROR) + TIMER(NORMAL) = 6 lines
    assert(lines.size() == 6);
    assert(lines[1].find(",STARTUP,") != std::string::npos);
    assert(lines[2].find(",BUTTON,") != std::string::npos);
    assert(lines[2].find(",WARNING,") != std::string::npos);
    assert(lines[3].find(",RESUME,") != std::string::npos);
    assert(lines[4].find(",ERROR,DS18B20_MISSING") != std::string::npos);
    assert(lines[5].find(",NORMAL,") != std::string::npos);

    gpio.shutdown();
    assert((gpio.current_leds() == envhub::LedState{false, false, false}));

    std::string cmd = "rm -rf " + base;
    assert(std::system(cmd.c_str()) == 0);
    std::cout << "[PASS] test_hub_service_buttons_and_recovery\n";
}

}  // namespace

int main() {
    test_board_pinout_constants();
    test_config_defaults_and_overrides();
    test_config_validation_errors();
    test_sysfs_sensor_reader_scaling_and_recovery();
    test_csv_logger_header_and_append();
    test_fsm_state_evaluation_and_leds();
    test_hub_service_buttons_and_recovery();
    std::cout << "All unit tests PASSED.\n";
    return 0;
}
