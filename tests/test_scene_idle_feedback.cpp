#include "force_asserts.h"
#include "../Source/ui/RecentAudioBlock.h"
#include <cstdint>
#include <limits>

int main() {
    using afar::ui::RecentAudioBlock;
    RecentAudioBlock state(0);
    assert(!state.isLive(0, 5000.0)); // editor can open before any processing
    assert(state.isLive(1, 5100.0));
    assert(state.isLive(1, 5449.9));
    assert(!state.isLive(1, 5450.0)); // suspended host: show the control target
    assert(!state.isLive(1, 5600.0));
    assert(state.isLive(2, 5601.0)); // first resumed callback restores audio meters
    assert(state.isLive(3, 5900.0)); // stopped transport that still processes is live
    state.reset(3);
    assert(!state.isLive(3, 5910.0)); // ignore meter data left over after editor reopen
    assert(state.isLive(std::numeric_limits<std::uint32_t>::max(), 5920.0));
    assert(state.isLive(0, 5930.0)); // rollover still signals a callback
}
