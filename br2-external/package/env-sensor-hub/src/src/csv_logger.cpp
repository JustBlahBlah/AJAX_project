#include "csv_logger.hpp"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <iomanip>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace envhub {

namespace {

constexpr const char* kCsvHeader =
    "timestamp_utc,uptime_s,trigger,bme280_temp_c,bme280_hum_pct,"
    "bme280_press_hpa,ds18b20_temp_c,bh1750_lux,status,errors\n";

bool mkdir_p(const std::string& dir) {
    if (dir.empty() || dir == "/") return true;
    struct stat st {};
    if (stat(dir.c_str(), &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    size_t slash = dir.find_last_of('/');
    if (slash != std::string::npos && slash > 0) {
        if (!mkdir_p(dir.substr(0, slash))) {
            return false;
        }
    }
    if (mkdir(dir.c_str(), 0755) == 0 || errno == EEXIST) {
        return true;
    }
    return false;
}

bool write_all_and_sync(int fd, const std::string& data, std::string& error_msg) {
    size_t written = 0;
    while (written < data.size()) {
        ssize_t n = write(fd, data.data() + written, data.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            error_msg = std::string("write() failed: ") + std::strerror(errno);
            return false;
        }
        written += static_cast<size_t>(n);
    }
    fsync(fd);
    return true;
}

}  // namespace

CsvLogger::CsvLogger(std::string csv_path) : csv_path_(std::move(csv_path)) {}

bool CsvLogger::ensure_parent_dir(const std::string& file_path, std::string& error_msg) {
    size_t slash = file_path.find_last_of('/');
    if (slash == std::string::npos || slash == 0) {
        return true;
    }
    std::string parent = file_path.substr(0, slash);
    if (!mkdir_p(parent)) {
        error_msg = "Failed to create directory " + parent + ": " + std::strerror(errno);
        return false;
    }
    return true;
}

bool CsvLogger::init(std::string& error_msg) {
    if (!ensure_parent_dir(csv_path_, error_msg)) {
        return false;
    }

    int fd = open(csv_path_.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        error_msg = "Failed to open CSV file " + csv_path_ + ": " + std::strerror(errno);
        return false;
    }

    struct stat st {};
    bool ok = true;
    if (fstat(fd, &st) == 0 && st.st_size == 0) {
        ok = write_all_and_sync(fd, kCsvHeader, error_msg);
    }
    close(fd);
    return ok;
}

std::string CsvLogger::format_utc_timestamp() {
    std::time_t now = std::time(nullptr);
    struct tm utc_tm {};
    gmtime_r(&now, &utc_tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc_tm);
    return std::string(buf);
}

std::string CsvLogger::format_opt(const std::optional<double>& val, int precision) {
    if (!val.has_value()) {
        return {};
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(precision) << *val;
    return oss.str();
}

bool CsvLogger::append(const std::string& trigger,
                       const SensorReading& reading,
                       const std::string& status_name,
                       double uptime_sec,
                       std::string& error_msg) {
    std::ostringstream row;
    row << format_utc_timestamp() << ','
        << std::fixed << std::setprecision(1) << uptime_sec << ','
        << trigger << ','
        << format_opt(reading.bme280_temp_c, 2) << ','
        << format_opt(reading.bme280_humidity_pct, 2) << ','
        << format_opt(reading.bme280_pressure_hpa, 2) << ','
        << format_opt(reading.ds18b20_temp_c, 2) << ','
        << format_opt(reading.bh1750_lux, 2) << ','
        << status_name << ','
        << reading.errors << '\n';

    int fd = open(csv_path_.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        error_msg = "Failed to open CSV file " + csv_path_ + ": " + std::strerror(errno);
        return false;
    }
    bool ok = write_all_and_sync(fd, row.str(), error_msg);
    close(fd);
    return ok;
}

}  // namespace envhub

