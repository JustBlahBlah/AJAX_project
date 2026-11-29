#pragma once

#include <cstdint>
#include <string>
#include <vector>

#ifndef ENVHUB_NO_LIBGPIOD
struct gpiod_chip;
struct gpiod_line_request;
struct gpiod_edge_event_buffer;
#endif

namespace envhub {

struct LedState {
    bool green = false;
    bool yellow = false;
    bool red = false;

    bool operator==(const LedState& other) const {
        return green == other.green && yellow == other.yellow && red == other.red;
    }
    bool operator!=(const LedState& other) const { return !(*this == other); }
};

enum class ButtonEvent {
    PauseToggle,   // BT1 (GPIO5)
    ForceSample,   // BT2 (GPIO27)
};

class IGpioController {
public:
    virtual ~IGpioController() = default;

    virtual bool init(std::string& error_msg) = 0;
    virtual bool set_leds(const LedState& state) = 0;

    // Returns a poll()-able file descriptor for interrupt-driven edge events, or -1 if unavailable.
    virtual int button_event_fd() const = 0;

    // Drains pending debounced button press events.
    virtual std::vector<ButtonEvent> read_button_events() = 0;

    virtual void shutdown() = 0;
};

#ifndef ENVHUB_NO_LIBGPIOD
/*
 * Production GPIO controller using Linux libgpiod v2 character device uAPI.
 * - Opens requested gpiochip (auto-scans /dev/gpiochip* by DT line name if needed).
 * - Resolves lines by Device Tree gpio-line-names (fallback to RP1 offsets).
 * - Requests all 3 LEDs atomically in one output request.
 * - Requests both buttons atomically with active-low + pull-up + edge IRQ + debounce.
 */
class LibgpiodController : public IGpioController {
public:
    LibgpiodController(std::string chip_path, uint32_t debounce_ms);
    ~LibgpiodController() override;

    LibgpiodController(const LibgpiodController&) = delete;
    LibgpiodController& operator=(const LibgpiodController&) = delete;

    bool init(std::string& error_msg) override;
    bool set_leds(const LedState& state) override;
    int button_event_fd() const override;
    std::vector<ButtonEvent> read_button_events() override;
    void shutdown() override;

private:
    gpiod_chip* open_matching_chip(std::string& error_msg) const;
    unsigned resolve_offset(const char* line_name, unsigned fallback_offset) const;

    std::string chip_path_;
    uint32_t debounce_ms_;

    gpiod_chip* chip_ = nullptr;
    gpiod_line_request* led_req_ = nullptr;
    gpiod_line_request* btn_req_ = nullptr;
    gpiod_edge_event_buffer* event_buf_ = nullptr;

    unsigned led_offsets_[3] = {0, 0, 0};
    unsigned btn_offsets_[2] = {0, 0};
    uint64_t last_event_ns_[2] = {0, 0};
    LedState current_leds_{};
    bool has_led_state_ = false;
};
#endif  // ENVHUB_NO_LIBGPIOD

/*
 * In-memory mock GPIO controller for host unit tests and --mock-gpio runs.
 */
class MockGpioController : public IGpioController {
public:
    bool init(std::string& error_msg) override;
    bool set_leds(const LedState& state) override;
    int button_event_fd() const override { return -1; }
    std::vector<ButtonEvent> read_button_events() override;
    void shutdown() override;

    void inject_event(ButtonEvent ev) { queued_events_.push_back(ev); }
    const LedState& current_leds() const { return current_leds_; }
    const std::vector<LedState>& led_history() const { return history_; }

private:
    LedState current_leds_{};
    std::vector<LedState> history_;
    std::vector<ButtonEvent> queued_events_;
    bool initialized_ = false;
};

}  // namespace envhub

