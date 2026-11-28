#include "sensors.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <vector>

namespace envhub {

namespace {

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

void append_error(std::string& errors, const std::string& code) {
    if (code.empty()) return;
    if (!errors.empty()) errors.push_back(';');
    errors += code;
}

std::vector<std::string> list_entries(const std::string& dir_path) {
    std::vector<std::string> entries;
    DIR* dir = opendir(dir_path.c_str());
    if (!dir) {
        return entries;
    }
    while (struct dirent* ent = readdir(dir)) {
        std::string name = ent->d_name;
        if (name != "." && name != "..") {
            entries.push_back(name);
        }
    }
    closedir(dir);
    std::sort(entries.begin(), entries.end());
    return entries;
}

}  // namespace

SysfsSensorReader::SysfsSensorReader(std::string sysfs_root)
    : sysfs_root_(std::move(sysfs_root)) {}

bool SysfsSensorReader::read_text_file(const std::string& path, std::string& content) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (ifs.bad()) {
        return false;
    }
    content = oss.str();
    return !content.empty();
}

bool SysfsSensorReader::read_double_file(const std::string& path, double& value) {
    std::string raw;
    if (!read_text_file(path, raw)) {
        return false;
    }
    std::string trimmed = trim(raw);
    if (trimmed.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    double parsed = std::strtod(trimmed.c_str(), &end);
    if (errno != 0 || !end || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

std::string SysfsSensorReader::find_iio_device(const std::string& target_name_a,
                                               const std::string& target_name_b) const {
    const std::string base = sysfs_root_ + "/bus/iio/devices";
    for (const auto& entry : list_entries(base)) {
        if (entry.rfind("iio:device", 0) != 0) {
            continue;
        }
        std::string dev_dir = base + "/" + entry;
        std::string name_raw;
        if (!read_text_file(dev_dir + "/name", name_raw)) {
            continue;
        }
        std::string name = trim(name_raw);
        if (name == target_name_a || (!target_name_b.empty() && name == target_name_b)) {
            return dev_dir;
        }
    }
    return {};
}

std::string SysfsSensorReader::find_w1_ds18b20() const {
    const std::string base = sysfs_root_ + "/bus/w1/devices";
    for (const auto& entry : list_entries(base)) {
        // DS18B20 1-Wire family code is 0x28 -> directory name "28-xxxxxxxxxxxx"
        if (entry.rfind("28-", 0) == 0) {
            return base + "/" + entry;
        }
    }
    return {};
}

bool SysfsSensorReader::read_bme280(SensorReading& out, std::string& err) {
    if (bme280_dir_.empty()) {
        bme280_dir_ = find_iio_device("bme280", "bmp280");
    }
    if (bme280_dir_.empty()) {
        err = "BME280_MISSING";
        return false;
    }

    double temp_milli_c = 0.0;
    if (!read_double_file(bme280_dir_ + "/in_temp_input", temp_milli_c)) {
        // Re-discover once in case the device was re-bound
        bme280_dir_ = find_iio_device("bme280", "bmp280");
        if (bme280_dir_.empty() ||
            !read_double_file(bme280_dir_ + "/in_temp_input", temp_milli_c)) {
            bme280_dir_.clear();
            err = "BME280_READ_ERR";
            return false;
        }
    }
    // Linux bmp280 IIO driver exposes in_temp_input in millidegrees Celsius
    out.bme280_temp_c = temp_milli_c / 1000.0;

    // Linux bmp280 IIO driver exposes in_pressure_input in kPa -> multiply by 10 for hPa
    double pressure_kpa = 0.0;
    if (read_double_file(bme280_dir_ + "/in_pressure_input", pressure_kpa)) {
        out.bme280_pressure_hpa = pressure_kpa * 10.0;
    }

    // Linux 6.12 bmp280 IIO driver exposes in_humidityrelative_input in milli-percent RH
    // (e.g. 31729.49 -> 31.73 %RH). Optional so BMP280-only variants still work.
    double humidity_milli_pct = 0.0;
    if (read_double_file(bme280_dir_ + "/in_humidityrelative_input", humidity_milli_pct)) {
        out.bme280_humidity_pct = humidity_milli_pct / 1000.0;
    }

    return true;
}

bool SysfsSensorReader::read_bh1750(SensorReading& out, std::string& err) {
    if (bh1750_dir_.empty()) {
        bh1750_dir_ = find_iio_device("bh1750");
    }
    if (bh1750_dir_.empty()) {
        err = "BH1750_MISSING";
        return false;
    }

    auto attempt_read = [&](const std::string& dir, double& lux_out) -> bool {
        // Primary Linux bh1750 IIO sysfs interface: in_illuminance_raw * in_illuminance_scale
        double raw = 0.0;
        double scale = 1.0;
        if (read_double_file(dir + "/in_illuminance_raw", raw)) {
            if (!read_double_file(dir + "/in_illuminance_scale", scale)) {
                scale = 1.0 / 1.2;  // BH1750 default high-res scale (0.833333 lux/count)
            }
            lux_out = raw * scale;
            return true;
        }
        // Alternative processed sysfs interface if exposed
        if (read_double_file(dir + "/in_illuminance_input", lux_out)) {
            return true;
        }
        return false;
    };

    double lux = 0.0;
    if (!attempt_read(bh1750_dir_, lux)) {
        bh1750_dir_ = find_iio_device("bh1750");
        if (bh1750_dir_.empty() || !attempt_read(bh1750_dir_, lux)) {
            bh1750_dir_.clear();
            err = "BH1750_READ_ERR";
            return false;
        }
    }

    out.bh1750_lux = lux;
    return true;
}

bool SysfsSensorReader::read_ds18b20(SensorReading& out, std::string& err) {
    if (ds18b20_dir_.empty()) {
        ds18b20_dir_ = find_w1_ds18b20();
    }
    if (ds18b20_dir_.empty()) {
        err = "DS18B20_MISSING";
        return false;
    }

    auto attempt_read = [&](const std::string& dir, double& temp_c) -> bool {
        // Modern Linux w1_therm driver exposes "temperature" in millidegrees C (fails on CRC error)
        double milli_c = 0.0;
        if (read_double_file(dir + "/temperature", milli_c)) {
            temp_c = milli_c / 1000.0;
            return true;
        }
        // Fallback: legacy "w1_slave" format with explicit CRC YES verification
        std::string slave_text;
        if (!read_text_file(dir + "/w1_slave", slave_text)) {
            return false;
        }
        if (slave_text.find("YES") == std::string::npos) {
            return false;
        }
        const size_t pos = slave_text.find("t=");
        if (pos == std::string::npos) {
            return false;
        }
        std::string val_str = trim(slave_text.substr(pos + 2));
        errno = 0;
        char* end = nullptr;
        long raw = std::strtol(val_str.c_str(), &end, 10);
        if (errno != 0 || !end ||
            (*end != '\0' && !std::isspace(static_cast<unsigned char>(*end)))) {
            return false;
        }
        temp_c = static_cast<double>(raw) / 1000.0;
        return true;
    };

    double temp_c = 0.0;
    if (!attempt_read(ds18b20_dir_, temp_c)) {
        ds18b20_dir_ = find_w1_ds18b20();
        if (ds18b20_dir_.empty() || !attempt_read(ds18b20_dir_, temp_c)) {
            ds18b20_dir_.clear();
            err = "DS18B20_READ_ERR";
            return false;
        }
    }

    // Physical operating range of DS18B20 is -55 C to +125 C
    if (temp_c < -55.0 || temp_c > 125.0) {
        err = "DS18B20_RANGE_ERR";
        return false;
    }

    out.ds18b20_temp_c = temp_c;
    return true;
}

SensorReading SysfsSensorReader::read_all() {
    SensorReading reading;
    std::string err;

    if (!read_bme280(reading, err)) {
        append_error(reading.errors, err);
    }
    err.clear();
    if (!read_ds18b20(reading, err)) {
        append_error(reading.errors, err);
    }
    err.clear();
    if (!read_bh1750(reading, err)) {
        append_error(reading.errors, err);
    }

    return reading;
}

}  // namespace envhub

