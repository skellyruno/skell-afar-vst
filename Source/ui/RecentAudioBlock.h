#pragma once
#include <cstdint>

namespace afar::ui {
// Owned by the message thread. A playing host and a stopped host that keeps
// processing (e.g. live monitoring or tails) both keep the audio display live.
class RecentAudioBlock {
public:
    explicit RecentAudioBlock(std::uint32_t currentSequence) noexcept : seenSequence(currentSequence) {}

    bool isLive(std::uint32_t sequence, double nowMs) noexcept {
        if (sequence != seenSequence) {
            seenSequence = sequence;
            lastBlockMs = nowMs;
        }
        return lastBlockMs >= 0.0 && nowMs - lastBlockMs < timeoutMs;
    }

    void reset(std::uint32_t currentSequence) noexcept {
        seenSequence = currentSequence;
        lastBlockMs = -1.0;
    }

private:
    // Grace period avoids switching sources between normal callbacks.
    static constexpr double timeoutMs = 350.0;
    std::uint32_t seenSequence;
    double lastBlockMs = -1.0;
};
}
