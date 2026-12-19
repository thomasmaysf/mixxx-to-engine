#include "progress.hpp"

#include <iostream>
#include <sstream>
#include <unistd.h>

namespace mte {

Progress::Progress(bool quiet)
    : quiet_(quiet),
      tty_(::isatty(STDERR_FILENO) != 0),
      started_(std::chrono::steady_clock::now()),
      last_update_(started_) {}

double Progress::elapsed_seconds() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
}

std::string Progress::elapsed_text() const {
    const double seconds = elapsed_seconds();
    std::ostringstream out;
    if (seconds < 60.0) {
        out.setf(std::ios::fixed);
        out.precision(1);
        out << seconds << "s";
    } else {
        const int total = static_cast<int>(seconds);
        out << (total / 60) << "m " << (total % 60) << "s";
    }
    return out.str();
}

void Progress::write(const std::string& message, bool newline) {
    if (quiet_) {
        return;
    }
    if (tty_ && !newline) {
        std::cerr << '\r' << message << "          ";
        open_line_ = true;
    } else {
        if (open_line_) {
            std::cerr << '\n';
            open_line_ = false;
        }
        std::cerr << message;
        if (newline) {
            std::cerr << '\n';
        } else {
            open_line_ = true;
        }
    }
    std::cerr.flush();
    last_update_ = std::chrono::steady_clock::now();
}

void Progress::stage(const std::string& message) {
    write(message + " [" + elapsed_text() + "]", true);
}

void Progress::update(const std::string& message, bool force) {
    if (quiet_) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    const auto since = std::chrono::duration<double>(now - last_update_).count();
    if (!force && since < 1.0) {
        return;
    }
    write(message + " [" + elapsed_text() + "]", !tty_);
}

void Progress::finish(const std::string& message) {
    write(message + " [" + elapsed_text() + "]", true);
}

}  // namespace mte
