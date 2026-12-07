#pragma once

#include <cstdint>
#include <limits>

namespace diagnostic {

class TestState {
public:
    bool begin(std::uint32_t& generation)
    {
        if (generation_ == std::numeric_limits<std::uint32_t>::max()) return false;
        generation = ++generation_;
        attempted_ = false;
        result_ = Result::not_tested;
        return true;
    }

    void update(std::uint32_t generation, bool change_status, bool failed, bool attempted)
    {
        if (generation != 0 && generation != generation_) return;
        if (change_status) {
            result_ = failed ? Result::fail : Result::not_tested;
            attempted_ = false;
        }
        if (attempted) attempted_ = true;
    }

    bool confirm(bool pass)
    {
        if (!attempted_) return false;
        result_ = pass ? Result::operator_pass : Result::operator_fail;
        return true;
    }

    const char* label() const
    {
        switch (result_) {
        case Result::not_tested: return "NOT TESTED";
        case Result::fail: return "FAIL";
        case Result::operator_pass: return "PASS (operator)";
        case Result::operator_fail: return "FAIL (operator)";
        }
        return "FAIL";
    }

private:
    enum class Result : std::uint8_t { not_tested, fail, operator_pass, operator_fail };
    std::uint32_t generation_ = 0;
    bool attempted_ = false;
    Result result_ = Result::not_tested;
};

}  // namespace diagnostic
