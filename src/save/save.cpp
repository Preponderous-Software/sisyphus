#include "save/save.h"

#include <cmath>
#include <utility>

#include "sim/hill.h"
#include "strata/blobsave/bytes.hpp"
#include "strata/blobsave/container.hpp"
#include "strata/blobsave/slot.hpp"

namespace blobsave = strata::blobsave;

namespace sisyphus {

namespace {

// Kindling's container (strata::blobsave): the magic, the versions still
// read, and a checksum over the payload.
const blobsave::Format kFormat{{'S', 'I', 'S', 'Y', 'P', 'H', 'U', 'S'}, 1, kSaveVersion, blobsave::Checksum::Payload};

using Writer = blobsave::Writer;
using Reader = blobsave::Reader;

// One description of the save's fields, used both ways. `version` is the
// format being read; writing is always kSaveVersion.
template <class IO>
struct Fields {
    IO& io;
    uint32_t version = kSaveVersion;

    template <class T>
    void v(T& x) { io.value(x); }
    void world(World& w) {
        v(w.seed);
        v(w.rng);
        v(w.tick);
        v(w.player.x);
        v(w.player.z);
        v(w.player.yaw);
        v(w.player.pitch);
        v(w.player.sitting);
        v(w.boulder.s);
        v(w.boulder.v);
        v(w.boulder.roll);
        for (Module& m : w.modules) {
            v(m.active);
            v(m.health);
            v(m.issue);
            v(m.born);
        }
        v(w.added);
        v(w.major);
        v(w.best);
        v(w.releases);
        v(w.users);
        v(w.summitSeconds);
        v(w.falling);
        v(w.pushing);
        v(w.pushingBack);
        v(w.slipping);
        v(w.work.module);
        v(w.work.seconds);
        v(w.work.retiring);
        v(w.incidents);
        v(w.patched);
        v(w.retired);
        v(w.breakdowns);
        v(w.lastIncident);
        v(w.lastIssue);
        v(w.satSeconds);
        if (version >= 2) v(w.player.stamina);
        if (version >= 3) {
            v(w.work.refactoring);
            v(w.refactored);
            v(w.refactoredInto);
        }
        if (version >= 4) {
            v(w.cairnCount);
            for (Cairn& c : w.cairns) {
                v(c.major);
                v(c.tick);
                v(c.users);
                v(c.modules);
                v(c.patched);
                v(c.retired);
                v(c.refactored);
                v(c.breakdowns);
                if (version >= 5) v(c.helpers);
                if (version >= 6) v(c.rewrite);
            }
        }
        if (version >= 5) {
            Helper& h = w.helper;
            v(h.name);
            v(h.x);
            v(h.z);
            v(h.secondsLeft);
            v(h.module);
            v(h.work);
            for (int32_t& n : h.patches) v(n);
            v(w.helpersThisClimb);
            v(w.busFactor);
        }
        if (version >= 6) {
            v(w.rewriteChosen);
            v(w.rewriteSeconds);
        }
        if (version >= 7) {
            v(w.rain);
            v(w.rainLeft);
        }
    }
};

// What a decoded world must look like before the rules may run on it.
bool plausible(const World& w, std::string* error) {
    auto fail = [error](const char* why) {
        if (error) *error = why;
        return false;
    };
    const float floats[] = {w.player.x, w.player.z, w.player.yaw, w.player.pitch, w.boulder.s, w.boulder.v,
                            w.boulder.roll, w.users, w.summitSeconds, w.work.seconds, w.satSeconds,
                            w.player.stamina};
    for (float f : floats)
        if (!std::isfinite(f)) return fail("a number in the save is not finite");
    if (w.tick < 0) return fail("the clock is impossible");
    if (w.player.stamina < 0 || w.player.stamina > 1) return fail("Sisyphus's stamina is out of range");
    if (std::fabs(w.player.x) > hill::kWalkHalf + 1 || hill::sOf(w.player.z) < hill::kValleyS ||
        hill::sOf(w.player.z) > hill::kTopS + 1)
        return fail("Sisyphus is off the hill");
    if (w.boulder.s < hill::kRestS - 0.01f || w.boulder.s > hill::terraceStart(hill::kSummit) + 8.01f)
        return fail("the boulder is off the path");
    if (w.added < kStartModules || w.added > kMaxModules) return fail("an impossible number of modules");
    int active = 0;
    for (int i = 0; i < kMaxModules; ++i) {
        const Module& m = w.modules[static_cast<size_t>(i)];
        const int issue = static_cast<int>(m.issue);
        if (issue < 0 || issue >= kIssueKinds) return fail("an unknown kind of issue");
        if (!(m.health >= 0 && m.health <= 1)) return fail("a module's health is out of range");
        if (m.active && i >= w.added) return fail("a module that was never added");
        active += m.active ? 1 : 0;
    }
    if (active < kMinModules) return fail("too few modules");
    if (w.major < 0 || w.best < 0 || w.best > hill::kSummit || w.releases < 0 || w.users < 0)
        return fail("the release history is impossible");
    if (w.work.module < -1 || w.work.module >= kMaxModules || w.lastIncident < -1 || w.lastIncident >= kMaxModules)
        return fail("work on a module that does not exist");
    const int last = static_cast<int>(w.lastIssue);
    if (last < 0 || last >= kIssueKinds) return fail("an unknown kind of issue");
    if (w.falling && w.summitSeconds >= 0) return fail("both at the summit and rolling down");
    if (w.work.retiring && w.work.refactoring) return fail("retiring and refactoring at once");
    if (w.refactored < 0 || w.refactoredInto < -1 || w.refactoredInto >= kMaxModules)
        return fail("the refactoring history is impossible");
    if (w.cairnCount < 0 || w.cairnCount > kMaxCairns) return fail("an impossible number of cairns");
    for (int k = 0; k < w.cairnCount; ++k) {
        const Cairn& c = w.cairns[static_cast<size_t>(k)];
        const Cairn* before = k > 0 ? &w.cairns[static_cast<size_t>(k - 1)] : nullptr;
        if (!std::isfinite(c.users) || c.users < 0 || c.major < 1 || c.major > w.major || c.tick < 0 || c.tick > w.tick ||
            c.modules < kMinModules || c.modules > kMaxModules || c.patched < 0 || c.retired < 0 || c.refactored < 0 ||
            c.breakdowns < 0 || (before && (c.tick < before->tick || c.major <= before->major)))
            return fail("a cairn's record is impossible");
        if (c.helpers < 0) return fail("a cairn's record is impossible");
    }
    const Helper& h = w.helper;
    if (h.name < -1 || h.name >= kHelperNames || w.helpersThisClimb < 0 || w.busFactor < -1 || w.busFactor >= kMaxModules)
        return fail("an impossible helper");
    if (!std::isfinite(w.rewriteSeconds) || w.rewriteSeconds < 0 || w.rewriteSeconds > kRewriteSeconds + 1 ||
        (w.rewriteChosen && w.summitSeconds < 0 && !w.falling))
        return fail("an impossible rewrite");
    if (!(w.rain >= 0 && w.rain <= 1) || !(w.rainLeft >= 0 && w.rainLeft <= 200)) return fail("impossible weather");
    if (h.name >= 0) {
        if (!std::isfinite(h.x) || !std::isfinite(h.z) || !std::isfinite(h.secondsLeft) || !std::isfinite(h.work) ||
            h.secondsLeft < 0 || h.secondsLeft > kHelperStays || h.work < 0 || h.module < -1 || h.module >= kMaxModules ||
            std::fabs(h.x) > hill::kWalkHalf + 1 || hill::sOf(h.z) < hill::kValleyS - 1 || hill::sOf(h.z) > hill::kTopS + 10)
            return fail("an impossible helper");
        for (int32_t n : h.patches)
            if (n < 0) return fail("an impossible helper");
    }
    return true;
}

blobsave::SlotFiles slotFiles(const std::string& slot) { return blobsave::slotFiles(slot, "sisyphus.save"); }

}  // namespace

std::vector<uint8_t> encodeSave(const World& w) {
    Writer payload;
    Fields<Writer> fields{payload};
    fields.world(const_cast<World&>(w));  // the Writer only reads
    return blobsave::seal(kFormat, payload.out);
}

bool decodeSave(const std::vector<uint8_t>& bytes, World& out, std::string* error) {
    auto fail = [error](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    const blobsave::Opened file = blobsave::open(kFormat, bytes);
    switch (file.status) {
        case blobsave::Status::Ok: break;
        case blobsave::Status::NotThisFormat: return fail("not a Sisyphus save");
        case blobsave::Status::UnknownVersion:
            return fail("saved by a different version of Sisyphus (format " + std::to_string(file.version) + ")");
        case blobsave::Status::WrongLength: return fail("the save is truncated or has extra bytes");
        case blobsave::Status::Damaged: return fail("the save is damaged (its checksum does not match)");
    }

    Reader r(file.payload, file.size);
    Fields<Reader> fields{r, file.version};
    World w;
    fields.world(w);
    if (!r.done()) return fail("the save's contents do not parse");
    if (!plausible(w, error)) return false;
    out = std::move(w);
    return true;
}

std::string savePath(const std::string& slot) { return slotFiles(slot).current; }
std::string previousSavePath(const std::string& slot) { return slotFiles(slot).previous; }

bool writeSave(const std::string& slot, const World& w, std::string* error) {
    const auto accepts = [](const std::vector<uint8_t>& bytes, std::string* why) {
        World check;
        return decodeSave(bytes, check, why);
    };
    // Never write a save this game could not read back; check what reached the
    // disk before it replaces anything (the new save is flushed to the disk
    // before the rename, Strata's default); keep what was there as the previous
    // save. A damaged save never replaces a good previous one: it is set aside
    // as sisyphus.save.damaged instead (never deleted, in case it can be mended).
    blobsave::WritePolicy policy;
    policy.checkBeforeWrite = true;
    policy.readBack = true;
    policy.keepDamaged = true;
    return blobsave::writeSlot(slotFiles(slot), encodeSave(w), accepts, policy, error);
}

LoadResult loadSave(const std::string& slot, World& out) {
    const blobsave::LoadResult r = blobsave::loadSlot(
        slotFiles(slot), [&out](const std::vector<uint8_t>& bytes, std::string* why) { return decodeSave(bytes, out, why); });
    LoadResult result;
    result.ok = r.ok;
    result.fromPrevious = r.fromPrevious;
    result.message = r.message;
    return result;
}

bool hasSave(const std::string& slot) { return blobsave::hasSlot(slotFiles(slot)); }

std::string defaultSlot() { return blobsave::defaultSlotDir("Sisyphus", "sisyphus"); }

}  // namespace sisyphus
