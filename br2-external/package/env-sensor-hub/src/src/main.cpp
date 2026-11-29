#include "config.hpp"
#include "csv_logger.hpp"
#include "gpio_controller.hpp"
#include "hub_service.hpp"
#include "sensors.hpp"

#include <iostream>
#include <memory>
#include <string>

int main(int argc, char* argv[]) {
    envhub::Config cfg;
    std::string error_msg;

    if (!envhub::parse_args(argc, argv, cfg, error_msg)) {
        std::cerr << "Error: " << error_msg << "\n";
        envhub::print_usage(argv[0]);
        return 2;
    }

    if (cfg.show_help) {
        envhub::print_usage(argv[0]);
        return 0;
    }

    if (cfg.show_version) {
        envhub::print_version();
        return 0;
    }

    envhub::CsvLogger csv_logger(cfg.csv_path);
    if (!csv_logger.init(error_msg)) {
        std::cerr << "CSV init failed: " << error_msg << "\n";
        return 1;
    }

    std::unique_ptr<envhub::IGpioController> gpio;
#ifdef ENVHUB_NO_LIBGPIOD
    gpio = std::make_unique<envhub::MockGpioController>();
#else
    if (cfg.mock_gpio) {
        gpio = std::make_unique<envhub::MockGpioController>();
    } else {
        gpio = std::make_unique<envhub::LibgpiodController>(cfg.gpio_chip, cfg.debounce_ms);
    }
#endif

    if (!gpio->init(error_msg)) {
        std::cerr << "GPIO init failed: " << error_msg << "\n";
        return 1;
    }

    envhub::SysfsSensorReader sensors(cfg.sysfs_root);
    envhub::HubService service(cfg, sensors, *gpio, csv_logger);
    return service.run();
}

