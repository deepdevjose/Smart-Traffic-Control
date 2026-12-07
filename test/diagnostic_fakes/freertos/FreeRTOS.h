#pragma once

#include <cstdint>

using TickType_t = std::uint32_t;
using BaseType_t = int;
constexpr int pdTRUE = 1;
constexpr int pdFALSE = 0;
constexpr TickType_t pdMS_TO_TICKS(TickType_t ms) { return ms; }
