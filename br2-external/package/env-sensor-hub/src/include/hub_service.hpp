#pragma once

#include <cstdint>
#include <string>

#include "config.hpp"
#include "csv_logger.hpp"
#include "gpio_controller.hpp"
#include "sensors.hpp"

namespace envhub {

enum class HubState {
    Normal,
    Warning,
    Paused,
    Critical,
    SensorError,
};

const char* state_to_string(HubState state);

// Pure state-machine evaluation function (unit-testable without hardware)
HubState evaluate_state(const SensorReading& reading, bool paused, const Config& cfg);

// Pure LED pattern generator based on current state and monotonic time
LedState compute_leds(HubState state, uint64_t now_ms, uint64_t heartbeat_until_ms);

class HubService {
public:
    HubService(Config cfg,
               ISensorReader& sensors,
               IGpioController& gpio,
               CsvLogger& csv_logger);

    // Executes one sensor measurement, updates state/LEDs, and writes a CSV record.
    bool perform_sample(const std::string& trigger, uint64_t now_ms);

    // Processes a button event (BT1 = pause toggle, BT2 = immediate manual sample).
    void handle_button_event(ButtonEvent ev, uint64_t now_ms);

    // Main event loop using poll() on signalfd + libgpiod edge-event fd + monotonic deadlines.
    int run();

    HubState state() const { return state_; }
    bool is_paused() const { return paused_; }

private:
    void update_leds(uint64_t now_ms);
    int compute_poll_timeout_ms(uint64_t now_ms, uint64_t next_sample_ms) const;
    void log_msg(const std::string& msg) const;

    static uint64_t monotonic_ms();

    Config cfg_;
    ISensorReader& sensors_;
    IGpioController& gpio_;
    CsvLogger& csv_logger_;

    HubState state_ = HubState::Normal;
    SensorReading last_reading_{};
    bool has_reading_ = false;
    bool paused_ = false;
    uint64_t start_ms_ = 0;
    uint64_t heartbeat_until_ms_ = 0;
};

}  // namespace envhub

