#include "config.hpp"
#include "csv_logger.hpp"
#include "sensors.hpp"

#include <iomanip>
#include <iostream>
#include <string>

namespace {

void print_reading(const envhub::SensorReading& r) {
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "BME280: T=" << (r.bme280_temp_c ? std::to_string(*r.bme280_temp_c) : "N/A")
              << " C, H=" << (r.bme280_humidity_pct ? std::to_string(*r.bme280_humidity_pct) : "N/A")
              << " %, P=" << (r.bme280_pressure_hpa ? std::to_string(*r.bme280_pressure_hpa) : "N/A")
              << " hPa | DS18B20: T=" << (r.ds18b20_temp_c ? std::to_string(*r.ds18b20_temp_c) : "N/A")
              << " C | BH1750: " << (r.bh1750_lux ? std::to_string(*r.bh1750_lux) : "N/A")
              << " lux";
    if (r.has_error()) {
        std::cout << " | errors=" << r.errors;
    }
    std::cout << "\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    envhub::Config cfg;
    std::string err;
    if (!envhub::parse_args(argc, argv, cfg, err)) {
        std::cerr << "Error: " << err << "\n";
        envhub::print_usage(argv[0]);
        return 1;
    }

    if (cfg.show_help) {
        envhub::print_usage(argv[0]);
        return 0;
    }

    if (cfg.show_version) {
        envhub::print_version();
        return 0;
    }

    envhub::SysfsSensorReader reader(cfg.sysfs_root);
    envhub::CsvLogger logger(cfg.csv_path);

    if (!logger.init(err)) {
        std::cerr << "Error: " << err << "\n";
        return 1;
    }

    const envhub::SensorReading reading = reader.read_all();
    const std::string status = reading.has_error() ? "SENSOR_ERROR" : "NORMAL";
    if (!logger.append(cfg.oneshot ? "ONESHOT" : "BOOT", reading, status, 0.0, err)) {
        std::cerr << "Error: " << err << "\n";
        return 1;
    }

    if (cfg.verbose || cfg.oneshot) {
        print_reading(reading);
    }
    return 0;
}
