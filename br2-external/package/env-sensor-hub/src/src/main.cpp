#include "config.hpp"

#include <iostream>
#include <string>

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

    std::cout << "env-sensor-hub " << envhub::kAppVersion
              << " configured (csv=" << cfg.csv_path
              << ", gpio=" << cfg.gpio_chip
              << ", interval_ms=" << cfg.interval_ms << ")\n";
    return 0;
}

