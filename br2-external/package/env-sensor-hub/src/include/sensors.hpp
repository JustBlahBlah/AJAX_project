#pragma once

#include <optional>
#include <string>

namespace envhub {

struct SensorReading {
    std::optional<double> bme280_temp_c;
    std::optional<double> bme280_humidity_pct;
    std::optional<double> bme280_pressure_hpa;
    std::optional<double> ds18b20_temp_c;
    std::optional<double> bh1750_lux;

    // Semicolon-separated error codes if any required sensor failed
    std::string errors;

    bool has_error() const { return !errors.empty(); }
};

class ISensorReader {
public:
    virtual ~ISensorReader() = default;
    virtual SensorReading read_all() = 0;
};

/*
 * Reads environmental sensors through Linux kernel sysfs subsystems:
 *   - BME280/BMP280 : IIO sysfs (<sysfs_root>/bus/iio/devices/iio:device*)
 *   - BH1750        : IIO sysfs (<sysfs_root>/bus/iio/devices/iio:device*)
 *   - DS18B20       : 1-Wire sysfs (<sysfs_root>/bus/w1/devices/28-*)
 */
class SysfsSensorReader : public ISensorReader {
public:
    explicit SysfsSensorReader(std::string sysfs_root = "/sys");

    SensorReading read_all() override;

private:
    std::string find_iio_device(const std::string& target_name_a,
                                const std::string& target_name_b = "") const;
    std::string find_w1_ds18b20() const;

    bool read_bme280(SensorReading& out, std::string& err);
    bool read_bh1750(SensorReading& out, std::string& err);
    bool read_ds18b20(SensorReading& out, std::string& err);

    static bool read_text_file(const std::string& path, std::string& content);
    static bool read_double_file(const std::string& path, double& value);

    std::string sysfs_root_;
    std::string bme280_dir_;
    std::string bh1750_dir_;
    std::string ds18b20_dir_;
};

}  // namespace envhub

