#include <cassert>
#include <cstring>

#include "test_state.hpp"

int main()
{
    diagnostic::TestState state;
    std::uint32_t first = 0;
    std::uint32_t second = 0;
    assert(!state.confirm(true));
    assert(state.begin(first));
    state.update(first, false, false, true);
    assert(state.confirm(true));
    assert(std::strcmp(state.label(), "PASS (operator)") == 0);

    assert(state.begin(second));
    assert(second != first);
    state.update(first, false, false, true);
    assert(!state.confirm(true));
    assert(std::strcmp(state.label(), "NOT TESTED") == 0);

    state.update(second, true, true, false);
    state.update(first, false, false, true);
    assert(!state.confirm(true));
    assert(std::strcmp(state.label(), "FAIL") == 0);

    state.update(second, true, false, true);
    assert(state.confirm(false));
    assert(std::strcmp(state.label(), "FAIL (operator)") == 0);
    state.update(0, true, true, false);
    assert(std::strcmp(state.label(), "FAIL") == 0);
}
