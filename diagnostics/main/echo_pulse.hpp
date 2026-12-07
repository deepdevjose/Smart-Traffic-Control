#pragma once

#include <cstdint>

namespace diagnostic {

class EchoPulse {
public:
    void add(bool high, std::uint32_t duration)
    {
        if (high && duration != 0) {
            ++high_parts_;
            duration_us_ = duration;
        }
    }

    std::uint32_t duration_us() const
    {
        return high_parts_ == 1 ? duration_us_ : 0;
    }

private:
    std::uint32_t duration_us_ = 0;
    unsigned high_parts_ = 0;
};

}  // namespace diagnostic
