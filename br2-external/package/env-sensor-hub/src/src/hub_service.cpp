#include "hub_service.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <poll.h>
#include <sstream>
#include <sys/signalfd.h>
#include <unistd.h>

namespace envhub {

namespace {

constexpr uint64_t kHeartbeatBlinkMs = 150;
constexpr uint64_t kPausedBlinkHalfPeriodMs = 500;    // 1 Hz
constexpr uint64_t kErrorBlinkHalfPeriodMs = 125;     // 4 Hz

std::string fmt_opt(const std::optional<double>& v) {
    if (!v.has_value()) {
        return "N/A";
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << *v;
    return oss.str();
}

}  // namespace

const char* state_to_string(HubState state) {
    switch (state) {
        case HubState::Normal:
            return "NORMAL";
        case HubState::Warning:
            return "WARNING";
        case HubState::Paused:
            return "PAUSED";
        case HubState::Critical:
            return "CRITICAL";
        case HubState::SensorError:
            return "ERROR";
    }
    return "UNKNOWN";
}

HubState evaluate_state(const SensorReading& reading, bool paused, const Config& cfg) {
    if (paused) {
        return HubState::Paused;
    }
    if (reading.has_error()) {
        return HubState::SensorError;
    }

    // Critical conditions: high temperature or excessive sensor cross-check drift
    if (reading.bme280_temp_c && *reading.bme280_temp_c > cfg.temp_crit_high) {
        return HubState::Critical;
    }
    if (reading.ds18b20_temp_c && *reading.ds18b20_temp_c > cfg.temp_crit_high) {
        return HubState::Critical;
    }
    if (reading.bme280_temp_c && reading.ds18b20_temp_c) {
        if (std::fabs(*reading.bme280_temp_c - *reading.ds18b20_temp_c) > cfg.temp_diff_crit) {
            return HubState::Critical;
        }
    }

    // Warning conditions: temperature out of comfort band or low ambient light
    auto is_temp_warn = [&](const std::optional<double>& t) {
        return t.has_value() && (*t < cfg.temp_warn_low || *t > cfg.temp_warn_high);
    };
    if (is_temp_warn(reading.bme280_temp_c) || is_temp_warn(reading.ds18b20_temp_c)) {
        return HubState::Warning;
    }
    if (reading.bh1750_lux && *reading.bh1750_lux < cfg.lux_warn_low) {
        return HubState::Warning;
    }

    return HubState::Normal;
}

LedState compute_leds(HubState state, uint64_t now_ms, uint64_t heartbeat_until_ms) {
    switch (state) {
        case HubState::Normal:
            // Green ON steady; brief 150 ms OFF dip signals a fresh CSV write
            return LedState{now_ms >= heartbeat_until_ms, false, false};
        case HubState::Warning:
            return LedState{false, true, false};
        case HubState::Paused:
            return LedState{false, ((now_ms / kPausedBlinkHalfPeriodMs) % 2ULL) == 0ULL, false};
        case HubState::Critical:
            return LedState{false, false, true};
        case HubState::SensorError:
            return LedState{false, false, ((now_ms / kErrorBlinkHalfPeriodMs) % 2ULL) == 0ULL};
    }
    return LedState{false, false, true};
}

HubService::HubService(Config cfg,
                       ISensorReader& sensors,
                       IGpioController& gpio,
                       CsvLogger& csv_logger)
    : cfg_(std::move(cfg)),
      sensors_(sensors),
      gpio_(gpio),
      csv_logger_(csv_logger),
      start_ms_(monotonic_ms()) {}

uint64_t HubService::monotonic_ms() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
           static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

void HubService::log_msg(const std::string& msg) const {
    const std::string line = "[" + CsvLogger::format_utc_timestamp() + "] " + msg + "\n";
    if (!cfg_.log_file.empty()) {
        std::ofstream ofs(cfg_.log_file, std::ios::app);
        if (ofs.is_open()) {
            ofs << line;
            ofs.flush();
            return;
        }
    }
    std::cerr << line;
}

void HubService::update_leds(uint64_t now_ms) {
    gpio_.set_leds(compute_leds(state_, now_ms, heartbeat_until_ms_));
}

bool HubService::perform_sample(const std::string& trigger, uint64_t now_ms) {
    const uint64_t read_start_ms = monotonic_ms();
    last_reading_ = sensors_.read_all();
    const uint64_t read_end_ms = monotonic_ms();
    const uint64_t done_ms =
        now_ms + ((read_end_ms >= read_start_ms) ? (read_end_ms - read_start_ms) : 0ULL);
    has_reading_ = true;

    // For a manual BUTTON snapshot taken while paused, classify the actual sensor reading
    // for the CSV status column while preserving the paused LED state afterwards.
    HubState reading_state = evaluate_state(last_reading_, false, cfg_);
    state_ = paused_ ? HubState::Paused : reading_state;

    if (state_ == HubState::Normal) {
        heartbeat_until_ms_ = done_ms + kHeartbeatBlinkMs;
    }

    const double uptime_s =
        (done_ms >= start_ms_) ? static_cast<double>(done_ms - start_ms_) / 1000.0 : 0.0;

    std::string err;
    bool csv_ok =
        csv_logger_.append(trigger, last_reading_, state_to_string(reading_state), uptime_s, err);
    if (!csv_ok) {
        log_msg("CSV write error: " + err);
    }

    if (cfg_.verbose || cfg_.oneshot || last_reading_.has_error() || trigger == "BUTTON") {
        std::ostringstream oss;
        oss << "Sample [" << trigger << "] status=" << state_to_string(reading_state)
            << " BME280=" << fmt_opt(last_reading_.bme280_temp_c) << "C"
            << " H=" << fmt_opt(last_reading_.bme280_humidity_pct) << "%"
            << " P=" << fmt_opt(last_reading_.bme280_pressure_hpa) << "hPa"
            << " DS18B20=" << fmt_opt(last_reading_.ds18b20_temp_c) << "C"
            << " BH1750=" << fmt_opt(last_reading_.bh1750_lux) << "lux";
        if (last_reading_.has_error()) {
            oss << " errors=" << last_reading_.errors;
        }
        log_msg(oss.str());
    }

    update_leds(done_ms);
    return csv_ok;
}

void HubService::handle_button_event(ButtonEvent ev, uint64_t now_ms) {
    if (ev == ButtonEvent::PauseToggle) {
        paused_ = !paused_;
        if (paused_) {
            state_ = HubState::Paused;
            log_msg("BT1 pressed: logging PAUSED");
            update_leds(now_ms);
        } else {
            log_msg("BT1 pressed: logging RESUMED");
            if (has_reading_) {
                state_ = evaluate_state(last_reading_, false, cfg_);
            } else {
                state_ = HubState::Normal;
            }
            perform_sample("RESUME", now_ms);
        }
    } else if (ev == ButtonEvent::ForceSample) {
        log_msg("BT2 pressed: manual snapshot triggered");
        perform_sample("BUTTON", now_ms);
    }
}

int HubService::compute_poll_timeout_ms(uint64_t now_ms, uint64_t next_sample_ms) const {
    uint64_t next_wakeup_ms = now_ms + 1000ULL;

    if (!paused_) {
        next_wakeup_ms = std::min(next_wakeup_ms, next_sample_ms);
    }
    if (state_ == HubState::Normal && heartbeat_until_ms_ > now_ms) {
        next_wakeup_ms = std::min(next_wakeup_ms, heartbeat_until_ms_);
    } else if (state_ == HubState::Paused) {
        uint64_t rem = kPausedBlinkHalfPeriodMs - (now_ms % kPausedBlinkHalfPeriodMs);
        next_wakeup_ms = std::min(next_wakeup_ms, now_ms + rem);
    } else if (state_ == HubState::SensorError) {
        uint64_t rem = kErrorBlinkHalfPeriodMs - (now_ms % kErrorBlinkHalfPeriodMs);
        next_wakeup_ms = std::min(next_wakeup_ms, now_ms + rem);
    }

    if (next_wakeup_ms <= now_ms) {
        return 0;
    }
    uint64_t delta = next_wakeup_ms - now_ms;
    return static_cast<int>(std::min<uint64_t>(delta, 60000ULL));
}

int HubService::run() {
    start_ms_ = monotonic_ms();

    if (cfg_.oneshot) {
        bool ok = perform_sample("ONESHOT", start_ms_);
        gpio_.shutdown();
        return ok ? 0 : 1;
    }

    // Block SIGINT/SIGTERM and deliver them synchronously via signalfd inside poll()
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigprocmask(SIG_BLOCK, &mask, nullptr);

    int sig_fd = signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
    if (sig_fd < 0) {
        log_msg(std::string("signalfd() failed: ") + std::strerror(errno));
        return 1;
    }

    log_msg("Environmental Sensor Hub started (interval=" + std::to_string(cfg_.interval_ms) +
            "ms, csv=" + cfg_.csv_path + ", vcc_pin=" + std::to_string(hw::kVccHeaderPin) + ")");

    // Take an initial measurement immediately upon startup
    uint64_t now_ms = monotonic_ms();
    perform_sample("STARTUP", now_ms);
    uint64_t next_sample_ms =
        std::max(now_ms + cfg_.interval_ms, monotonic_ms() + kHeartbeatBlinkMs);

    const int btn_fd = gpio_.button_event_fd();
    bool running = true;

    while (running) {
        now_ms = monotonic_ms();
        update_leds(now_ms);

        int timeout_ms = compute_poll_timeout_ms(now_ms, next_sample_ms);

        struct pollfd fds[2] {};
        nfds_t nfds = 0;

        fds[nfds].fd = sig_fd;
        fds[nfds].events = POLLIN;
        ++nfds;

        if (btn_fd >= 0) {
            fds[nfds].fd = btn_fd;
            fds[nfds].events = POLLIN;
            ++nfds;
        }

        int rc = poll(fds, nfds, timeout_ms);
        if (rc < 0) {
            if (errno == EINTR) continue;
            log_msg(std::string("poll() failed: ") + std::strerror(errno));
            break;
        }

        now_ms = monotonic_ms();

        // Check termination signals
        if (fds[0].revents & POLLIN) {
            struct signalfd_siginfo info {};
            if (read(sig_fd, &info, sizeof(info)) == sizeof(info)) {
                log_msg("Received signal " + std::to_string(info.ssi_signo) + ", shutting down");
                running = false;
                break;
            }
        }

        // Check interrupt-driven button edge events
        if (nfds > 1 && (fds[1].revents & POLLIN)) {
            for (ButtonEvent ev : gpio_.read_button_events()) {
                handle_button_event(ev, now_ms);
                if (ev == ButtonEvent::PauseToggle && !paused_) {
                    next_sample_ms =
                        std::max(now_ms + cfg_.interval_ms, monotonic_ms() + kHeartbeatBlinkMs);
                }
            }
        }

        // Check periodic sampling deadline
        if (!paused_ && now_ms >= next_sample_ms) {
            perform_sample("TIMER", now_ms);
            next_sample_ms =
                std::max(now_ms + cfg_.interval_ms, monotonic_ms() + kHeartbeatBlinkMs);
        }
    }

    close(sig_fd);
    gpio_.shutdown();
    log_msg("Environmental Sensor Hub stopped cleanly");
    return 0;
}

}  // namespace envhub

