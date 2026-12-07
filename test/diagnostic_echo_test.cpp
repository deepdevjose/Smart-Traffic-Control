#include <cassert>

#include "echo_pulse.hpp"

int main()
{
    diagnostic::EchoPulse pulse;
    pulse.add(false, 40);
    pulse.add(true, 1000);
    pulse.add(false, 30000);
    assert(pulse.duration_us() == 1000);

    diagnostic::EchoPulse missing;
    missing.add(false, 100);
    missing.add(true, 0);
    assert(missing.duration_us() == 0);

    diagnostic::EchoPulse noisy;
    noisy.add(true, 40);
    noisy.add(false, 5);
    noisy.add(true, 1000);
    assert(noisy.duration_us() == 0);
}
