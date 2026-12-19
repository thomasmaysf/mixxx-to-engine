#pragma once

#include <chrono>
#include <string>

namespace mte {

class Progress {
public:
    explicit Progress(bool quiet);

    void stage(const std::string& message);
    void update(const std::string& message, bool force = false);
    void finish(const std::string& message);
    double elapsed_seconds() const;
    std::string elapsed_text() const;

private:
    bool quiet_ = false;
    bool tty_ = false;
    bool open_line_ = false;
    std::chrono::steady_clock::time_point started_;
    std::chrono::steady_clock::time_point last_update_;

    void write(const std::string& message, bool newline);
};

}  // namespace mte
