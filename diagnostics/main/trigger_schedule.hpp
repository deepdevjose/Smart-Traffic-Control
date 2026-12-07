#pragma once

#include <cstdint>

namespace diagnostic {

class TriggerSchedule {
public:
    bool due(std::int64_t now_us) const
    {
        return !has_triggered_ || (now_us >= last_us_ && now_us - last_us_ >= 100000);
    }

    void triggered(std::int64_t now_us)
    {
        has_triggered_ = true;
        last_us_ = now_us;
    }

private:
    bool has_triggered_ = false;
    std::int64_t last_us_ = 0;
};

}  // namespace diagnostic
