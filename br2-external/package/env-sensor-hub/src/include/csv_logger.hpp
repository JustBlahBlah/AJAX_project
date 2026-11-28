#pragma once

#include <string>

#include "sensors.hpp"

namespace envhub {

class CsvLogger {
public:
    explicit CsvLogger(std::string csv_path);

    bool init(std::string& error_msg);
    bool append(const std::string& trigger,
                const SensorReading& reading,
                const std::string& status_name,
                double uptime_sec,
                std::string& error_msg);

    static std::string format_utc_timestamp();

private:
    static std::string format_opt(const std::optional<double>& val, int precision);
    static bool ensure_parent_dir(const std::string& file_path, std::string& error_msg);

    std::string csv_path_;
};

}  // namespace envhub

