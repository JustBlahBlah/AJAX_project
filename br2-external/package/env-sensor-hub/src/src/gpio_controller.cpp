#include "gpio_controller.hpp"

#include "board_pins.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <dirent.h>

#ifndef ENVHUB_NO_LIBGPIOD
#include <gpiod.h>
#endif

namespace envhub {

#ifndef ENVHUB_NO_LIBGPIOD

namespace {

constexpr size_t kEdgeEventBufCapacity = 16;

uint64_t monotonic_ns() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts.tv_nsec);
}

gpiod_line_request* request_buttons_with_opts(gpiod_chip* chip,
                                              const unsigned offsets[2],
                                              uint32_t debounce_ms,
                                              bool enable_kernel_debounce,
                                              bool enable_pull_up) {
    gpiod_line_settings* settings = gpiod_line_settings_new();
    if (!settings) return nullptr;

    gpiod_line_settings_set_direction(settings, GPIOD_LINE_DIRECTION_INPUT);
    gpiod_line_settings_set_active_low(settings, true);
    // With active_low=true, a physical HIGH->LOW press produces a logical RISING edge.
    gpiod_line_settings_set_edge_detection(settings, GPIOD_LINE_EDGE_RISING);
    if (enable_pull_up) {
        gpiod_line_settings_set_bias(settings, GPIOD_LINE_BIAS_PULL_UP);
    }
    if (enable_kernel_debounce && debounce_ms > 0) {
        gpiod_line_settings_set_debounce_period_us(
            settings, static_cast<unsigned long>(debounce_ms) * 1000UL);
    }

    gpiod_line_config* lcfg = gpiod_line_config_new();
    gpiod_request_config* rcfg = gpiod_request_config_new();
    gpiod_line_request* req = nullptr;

    if (lcfg && rcfg) {
        gpiod_request_config_set_consumer(rcfg, "env-sensor-hub-buttons");
        if (gpiod_line_config_add_line_settings(lcfg, offsets, 2, settings) == 0) {
            req = gpiod_chip_request_lines(chip, rcfg, lcfg);
        }
    }

    gpiod_request_config_free(rcfg);
    gpiod_line_config_free(lcfg);
    gpiod_line_settings_free(settings);
    return req;
}

std::vector<std::string> list_gpiochip_devices() {
    std::vector<std::string> chips;
    DIR* dir = opendir("/dev");
    if (!dir) return chips;
    while (struct dirent* ent = readdir(dir)) {
        std::string name = ent->d_name;
        if (name.rfind("gpiochip", 0) == 0) {
            chips.push_back("/dev/" + name);
        }
    }
    closedir(dir);
    std::sort(chips.begin(), chips.end());
    return chips;
}

}  // namespace

LibgpiodController::LibgpiodController(std::string chip_path, uint32_t debounce_ms)
    : chip_path_(std::move(chip_path)), debounce_ms_(debounce_ms) {}

LibgpiodController::~LibgpiodController() {
    shutdown();
}

gpiod_chip* LibgpiodController::open_matching_chip(std::string& error_msg) const {
    gpiod_chip* primary = gpiod_chip_open(chip_path_.c_str());
    int primary_errno = errno;

    if (primary &&
        gpiod_chip_get_line_offset_from_name(primary, hw::kLineNameLedGreen) >= 0) {
        return primary;
    }

    // If the default chip did not expose our DT line names, scan /dev/gpiochip*
    if (chip_path_ == hw::kDefaultGpioChip) {
        for (const auto& candidate : list_gpiochip_devices()) {
            if (candidate == chip_path_) continue;
            gpiod_chip* c = gpiod_chip_open(candidate.c_str());
            if (!c) continue;
            if (gpiod_chip_get_line_offset_from_name(c, hw::kLineNameLedGreen) >= 0) {
                if (primary) gpiod_chip_close(primary);
                return c;
            }
            gpiod_chip_close(c);
        }
    }

    if (primary) {
        return primary;
    }

    error_msg = "Failed to open GPIO chip " + chip_path_ + ": " + std::strerror(primary_errno);
    return nullptr;
}

unsigned LibgpiodController::resolve_offset(const char* line_name,
                                            unsigned fallback_offset) const {
    if (chip_ && line_name) {
        int off = gpiod_chip_get_line_offset_from_name(chip_, line_name);
        if (off >= 0) {
            return static_cast<unsigned>(off);
        }
    }
    return fallback_offset;
}

bool LibgpiodController::init(std::string& error_msg) {
    shutdown();

    chip_ = open_matching_chip(error_msg);
    if (!chip_) {
        return false;
    }

    // Resolve line offsets by Device Tree line names (fallback to RP1 GPIO numbers)
    led_offsets_[0] = resolve_offset(hw::kLineNameLedGreen, hw::kRp1GpioLedGreen);
    led_offsets_[1] = resolve_offset(hw::kLineNameLedYellow, hw::kRp1GpioLedYellow);
    led_offsets_[2] = resolve_offset(hw::kLineNameLedRed, hw::kRp1GpioLedRed);

    btn_offsets_[0] = resolve_offset(hw::kLineNameBtnPause, hw::kRp1GpioBtnPause);
    btn_offsets_[1] = resolve_offset(hw::kLineNameBtnSample, hw::kRp1GpioBtnSample);

    // 1. Request all 3 LED lines atomically in one output request
    gpiod_line_settings* led_settings = gpiod_line_settings_new();
    gpiod_line_config* led_lcfg = gpiod_line_config_new();
    gpiod_request_config* led_rcfg = gpiod_request_config_new();

    if (!led_settings || !led_lcfg || !led_rcfg) {
        gpiod_request_config_free(led_rcfg);
        gpiod_line_config_free(led_lcfg);
        gpiod_line_settings_free(led_settings);
        shutdown();
        error_msg = "Out of memory allocating libgpiod LED request objects";
        return false;
    }

    gpiod_line_settings_set_direction(led_settings, GPIOD_LINE_DIRECTION_OUTPUT);
    gpiod_line_settings_set_output_value(led_settings, GPIOD_LINE_VALUE_INACTIVE);
    gpiod_request_config_set_consumer(led_rcfg, "env-sensor-hub-leds");

    int add_rc = gpiod_line_config_add_line_settings(led_lcfg, led_offsets_, 3, led_settings);
    if (add_rc == 0) {
        led_req_ = gpiod_chip_request_lines(chip_, led_rcfg, led_lcfg);
    }

    int saved_errno = errno;
    gpiod_request_config_free(led_rcfg);
    gpiod_line_config_free(led_lcfg);
    gpiod_line_settings_free(led_settings);

    if (!led_req_) {
        shutdown();
        error_msg = "Failed to request LED GPIO lines (G=" + std::to_string(led_offsets_[0]) +
                    ", Y=" + std::to_string(led_offsets_[1]) +
                    ", R=" + std::to_string(led_offsets_[2]) + "): " + std::strerror(saved_errno);
        return false;
    }

    // 2. Request both button lines atomically with edge IRQ + debounce + pull-up
    btn_req_ = request_buttons_with_opts(chip_, btn_offsets_, debounce_ms_, true, true);
    if (!btn_req_) {
        // Fallback if a controller does not accept kernel debounce or pull-up bias
        btn_req_ = request_buttons_with_opts(chip_, btn_offsets_, debounce_ms_, false, true);
    }
    if (!btn_req_) {
        btn_req_ = request_buttons_with_opts(chip_, btn_offsets_, debounce_ms_, false, false);
    }
    if (!btn_req_) {
        int btn_errno = errno;
        shutdown();
        error_msg = "Failed to request button GPIO lines (BT1=" + std::to_string(btn_offsets_[0]) +
                    ", BT2=" + std::to_string(btn_offsets_[1]) + "): " + std::strerror(btn_errno);
        return false;
    }

    event_buf_ = gpiod_edge_event_buffer_new(kEdgeEventBufCapacity);
    if (!event_buf_) {
        shutdown();
        error_msg = "Failed to allocate libgpiod edge event buffer";
        return false;
    }

    has_led_state_ = false;
    return true;
}

bool LibgpiodController::set_leds(const LedState& state) {
    if (!led_req_) return false;
    if (has_led_state_ && state == current_leds_) {
        return true;
    }

    enum gpiod_line_value values[3] = {
        state.green ? GPIOD_LINE_VALUE_ACTIVE : GPIOD_LINE_VALUE_INACTIVE,
        state.yellow ? GPIOD_LINE_VALUE_ACTIVE : GPIOD_LINE_VALUE_INACTIVE,
        state.red ? GPIOD_LINE_VALUE_ACTIVE : GPIOD_LINE_VALUE_INACTIVE,
    };

    if (gpiod_line_request_set_values_subset(led_req_, 3, led_offsets_, values) < 0) {
        return false;
    }
    current_leds_ = state;
    has_led_state_ = true;
    return true;
}

int LibgpiodController::button_event_fd() const {
    if (!btn_req_) return -1;
    return gpiod_line_request_get_fd(btn_req_);
}

std::vector<ButtonEvent> LibgpiodController::read_button_events() {
    std::vector<ButtonEvent> out;
    if (!btn_req_ || !event_buf_) return out;

    int count = gpiod_line_request_read_edge_events(btn_req_, event_buf_, kEdgeEventBufCapacity);
    if (count <= 0) return out;

    const uint64_t debounce_ns = static_cast<uint64_t>(debounce_ms_) * 1000000ULL;

    for (int i = 0; i < count; ++i) {
        gpiod_edge_event* ev =
            gpiod_edge_event_buffer_get_event(event_buf_, static_cast<size_t>(i));
        if (!ev) continue;

        unsigned offset = gpiod_edge_event_get_line_offset(ev);
        uint64_t ts_ns = gpiod_edge_event_get_timestamp_ns(ev);
        if (ts_ns == 0) {
            ts_ns = monotonic_ns();
        }

        if (offset == btn_offsets_[0]) {
            if (last_event_ns_[0] == 0 || ts_ns >= last_event_ns_[0] + debounce_ns) {
                last_event_ns_[0] = ts_ns;
                out.push_back(ButtonEvent::PauseToggle);
            }
        } else if (offset == btn_offsets_[1]) {
            if (last_event_ns_[1] == 0 || ts_ns >= last_event_ns_[1] + debounce_ns) {
                last_event_ns_[1] = ts_ns;
                out.push_back(ButtonEvent::ForceSample);
            }
        }
    }

    return out;
}

void LibgpiodController::shutdown() {
    if (led_req_) {
        // Turn off all LEDs before releasing GPIO lines
        enum gpiod_line_value off[3] = {
            GPIOD_LINE_VALUE_INACTIVE,
            GPIOD_LINE_VALUE_INACTIVE,
            GPIOD_LINE_VALUE_INACTIVE,
        };
        gpiod_line_request_set_values_subset(led_req_, 3, led_offsets_, off);
        gpiod_line_request_release(led_req_);
        led_req_ = nullptr;
    }
    if (btn_req_) {
        gpiod_line_request_release(btn_req_);
        btn_req_ = nullptr;
    }
    if (event_buf_) {
        gpiod_edge_event_buffer_free(event_buf_);
        event_buf_ = nullptr;
    }
    if (chip_) {
        gpiod_chip_close(chip_);
        chip_ = nullptr;
    }
    has_led_state_ = false;
}

#endif  // ENVHUB_NO_LIBGPIOD

bool MockGpioController::init(std::string& /*error_msg*/) {
    initialized_ = true;
    current_leds_ = {};
    return true;
}

bool MockGpioController::set_leds(const LedState& state) {
    if (!initialized_) return false;
    if (history_.empty() || state != current_leds_) {
        current_leds_ = state;
        history_.push_back(state);
    }
    return true;
}

std::vector<ButtonEvent> MockGpioController::read_button_events() {
    std::vector<ButtonEvent> out;
    out.swap(queued_events_);
    return out;
}

void MockGpioController::shutdown() {
    if (initialized_) {
        set_leds(LedState{false, false, false});
        initialized_ = false;
    }
}

}  // namespace envhub

