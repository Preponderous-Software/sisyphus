// The play milestones the browser game announces: each one once, at the tick
// the autopilot's climb first reaches it, and none for what a loaded save had.
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"
#include "sim/autopilot.h"
#include "sim/milestones.h"

using namespace sisyphus;

int main() {
    World w = newWorld(1);
    Autopilot pilot;
    Milestones milestones;
    CHECK(milestonesReached(w) == 0);
    std::vector<std::string> said;
    std::vector<World> at;
    const auto announce = [&](const char* id) {
        said.push_back(id);
        at.push_back(w);
        std::printf("%s at %.0f s\n", id, static_cast<double>(w.tick) / kTickRate);
    };
    for (int64_t t = 0; t < 6LL * 60 * 60 * kTickRate && w.major < 2; ++t) {
        tick(w, pilot.next(w));
        milestones.watch(milestonesReached(w), announce);
    }
    const std::vector<std::string> all(std::begin(kMilestoneIds), std::end(kMilestoneIds));
    CHECK(said == all);
    if (said != all) {
        TEST_MAIN_END();
    }
    // Each at its own moment, and not before.
    CHECK(at[0].releases == 1);
    CHECK(at[1].patched == 1);
    CHECK(at[2].best == kHalfWay && at[2].major == 0);
    CHECK(at[3].major == 1);
    CHECK(at[4].major == 2);

    // A new game in the same sitting says nothing twice.
    milestones.watch(milestonesReached(newWorld(1)), announce);
    milestones.watch(milestonesReached(w), announce);
    CHECK(said.size() == all.size());

    // A loaded save announces only what comes after it.
    Milestones resumed;
    resumed.start(milestonesReached(at[1]));
    std::vector<std::string> later;
    resumed.watch(milestonesReached(at[1]), [&](const char* id) { later.push_back(id); });
    CHECK(later.empty());
    resumed.watch(milestonesReached(w), [&](const char* id) { later.push_back(id); });
    CHECK(later == std::vector<std::string>(all.begin() + 2, all.end()));
    TEST_MAIN_END();
}
