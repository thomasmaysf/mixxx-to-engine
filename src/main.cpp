#include "cli.hpp"
#include "export_job.hpp"

#include <iostream>

int main(int argc, char** argv) {
    try {
        const auto options = mte::parse_args(argc, argv);
        if (options.help) {
            std::cout << mte::usage_text();
            return 0;
        }
        if (options.version) {
            std::cout << "mixxx-to-engine 1.0.0\n";
            return 0;
        }
        return mte::run_export(options);
    } catch (const std::exception& ex) {
        std::cerr << "error: " << ex.what() << "\n";
        std::cerr << "Try --help for usage.\n";
        return 1;
    }
}
