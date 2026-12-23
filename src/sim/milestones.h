// Play milestones: how far a player has got, in the order they are met. The
// rules know nothing about them; the browser game watches the world and tells
// the arcade's page about each one once (app/web_main.cpp).
#pragma once

#include "sim/world.h"

namespace sisyphus {

constexpr const char* kMilestoneIds[] = {"first-release", "first-patch", "half-way-up", "version-1", "version-2"};

constexpr int kHalfWay = 4;  // of the eight terraces

// The ones this world has reached: bit i for kMilestoneIds[i].
inline unsigned milestonesReached(const World& w) {
    const bool reached[] = {
        w.releases >= 1,
        w.patched >= 1,
        w.best >= kHalfWay || w.major >= 1,
        w.major >= 1,
        w.major >= 2};
    unsigned bits = 0, bit = 1;
    for (bool r : reached) {
        if (r) bits |= bit;
        bit <<= 1;
    }
    return bits;
}

class Milestones {
public:
    // What a loaded save had already reached was earned in an earlier sitting.
    void start(unsigned reached) { announced_ |= reached; }
    // Calls announce(id) for each milestone reached for the first time.
    template <class Announce>
    void watch(unsigned reached, Announce announce) {
        const unsigned fresh = reached & ~announced_;
        announced_ |= reached;
        unsigned bit = 1;
        for (const char* id : kMilestoneIds) {
            if (fresh & bit) announce(id);
            bit <<= 1;
        }
    }

private:
    unsigned announced_ = 0;
};

}  // namespace sisyphus
