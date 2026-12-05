// Save compatibility: every committed save fixture loads to the same state it
// loaded to before the save container moved to Strata's modules/blobsave
// (Strata#130), re-encodes to the same bytes, and a damaged save is refused
// with the same message. The expected values below were taken from main at
// 3606d81, before the move, by this same test; it passes unchanged on both.
//
// Every *.save in tests/fixtures must have a line here, so a new fixture is
// checked from the day it is committed. A line is never edited: a save that
// loads differently is a player's save that changed.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "save/save.h"
#include "save/sha256.h"
#include "sim/autopilot.h"
#include "sim/world.h"

using namespace sisyphus;
namespace fs = std::filesystem;

namespace {

struct Expect {
    const char* file;
    uint64_t fingerprint;  // fingerprint(World) as decoded
    const char* reencoded; // SHA-256 of encodeSave(decoded)
};

const Expect kFixtures[] = {
    {"v1-after-summit.save", 0xb0a2e0bdfaae817full, "939d631a3948926a8b4eaf5b7a86ce4bb4fda5c57f9784666a89e1c39ed4acf0"},
    {"v1-first-climb.save", 0xaa131e98cf4f4146ull, "da49366ad4de1afa15765e7f4e0119e9295dffaccf7f62a92c97ea980f6d112d"},
    {"v2-after-summit.save", 0xb4a941683f19d955ull, "c486867088aca8e66b0d19e1330803656604b6ecf13acd8d2039fdc9e6db3c33"},
    {"v3-after-summit.save", 0xb4a941683f19d955ull, "c486867088aca8e66b0d19e1330803656604b6ecf13acd8d2039fdc9e6db3c33"},
    {"v4-after-summit.save", 0xa3efaf36e40ffa97ull, "37bcf6d54e90d77302894234a65761aed4299710ff655c92790c1106d22d390c"},
    {"v4-second-climb.save", 0x63e8b136888800c6ull, "1f9f466ae984c79966c06c6d6fdfab11c288a790c5aef21faa75353ed646a6d7"},
    {"v5-after-summit.save", 0x01ebcfd568c044c2ull, "8023df68c4941afd057c3fdd472a306b95a9118b75d5670c61ab1f4f5fa31cfd"},
    {"v5-second-climb.save", 0xae1ef90f4735fd71ull, "7ab8f5f717b4f75502f3bb44261113e16d2aa620c100a620f677201f7f9242a2"},
    {"v6-after-summit.save", 0x01ebcfd568c044c2ull, "8023df68c4941afd057c3fdd472a306b95a9118b75d5670c61ab1f4f5fa31cfd"},
    {"v6-second-climb.save", 0xae1ef90f4735fd71ull, "7ab8f5f717b4f75502f3bb44261113e16d2aa620c100a620f677201f7f9242a2"},
    {"v7-after-summit.save", 0xd84c7b4cb80b963bull, "456780d5e01ec5713da578d3463953a5722075a3e4188ec6ead8ec8e9d838e30"},
    {"v7-second-climb.save", 0xcacdbd88b81446d3ull, "d434a9991d826324c0b07a282fb285f847f01148519cb8fe4cffe77c8a35f68e"},
};

// SHA-256 of encodeSave() of the autopilot's world after this many ticks:
// what a new save is written as.
struct Written {
    int64_t ticks;
    const char* digest;
};
const Written kWritten[] = {
    {0, "899f4d3051892b736f6bdf660d68484544ad5fbe46e0a665758954a755e4c9ac"},
    {1000, "1cd60fdea6b148e1dda156b43105881213907eb34ee08d8be675604c68d9e98a"},
    {20000, "6da02d83c09f1b67fcb833f21ee9357f73cc2f19acb1bc81e0f88b0593ecdd38"},
};

// The reason a damaged copy of the first fixture is refused.
struct Refusal {
    const char* damage;
    const char* why;
};
const Refusal kRefusals[] = {
    {"empty", "not an Sisyphus save"},
    {"magic", "not an Sisyphus save"},
    {"newer-version", "saved by a different version of Sisyphus (format 99)"},
    {"truncated", "the save is truncated or has extra bytes"},
    {"extra-byte", "the save is truncated or has extra bytes"},
    {"payload-bit", "the save is damaged (its checksum does not match)"},
    {"digest-bit", "the save is damaged (its checksum does not match)"},
};

std::vector<uint8_t> readAll(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void writeAll(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::string hexOf(const std::vector<uint8_t>& b) { return toHex(sha256(b.data(), b.size())); }

std::vector<uint8_t> damaged(std::vector<uint8_t> b, const std::string& how) {
    if (how == "empty") return {};
    if (how == "magic") b[0] ^= 0x20;
    if (how == "newer-version") b[8] = 99;
    if (how == "truncated") b.pop_back();
    if (how == "extra-byte") b.push_back(0);
    if (how == "payload-bit") b[20] ^= 0x01;
    if (how == "digest-bit") b[b.size() - 1] ^= 0x80;
    return b;
}

World played(int64_t ticks) {
    World w = newWorld(1);
    Autopilot pilot;
    for (int64_t t = 0; t < ticks; ++t) tick(w, pilot.next(w));
    return w;
}

}  // namespace

int main(int argc, char** argv) {
    const fs::path out = fs::path(argc > 1 ? argv[1] : ".") / "test_save_compat_slots";
    std::error_code ec;
    fs::remove_all(out, ec);
    fs::create_directories(out, ec);
    const std::string dir = SISYPHUS_FIXTURES;

    // Every committed fixture has an expectation, and every expectation a file.
    std::set<std::string> listed, present;
    for (const Expect& e : kFixtures) listed.insert(e.file);
    for (const auto& entry : fs::directory_iterator(dir))
        if (entry.path().extension() == ".save") present.insert(entry.path().filename().string());
    CHECK(!present.empty());
    CHECK(listed == present);
    for (const std::string& f : present)
        if (!listed.count(f)) std::printf("no expectation for fixture %s\n", f.c_str());

    for (const Expect& e : kFixtures) {
        const std::string path = dir + "/" + e.file;
        World w;
        std::string why;
        const bool ok = decodeSave(readAll(path), w, &why);
        CHECK(ok);
        if (!ok) {
            std::printf("%s refused: %s\n", e.file, why.c_str());
            continue;
        }
        const std::string re = hexOf(encodeSave(w));
        CHECK(fingerprint(w) == e.fingerprint);
        CHECK(re == e.reencoded);
        if (fingerprint(w) != e.fingerprint || re != e.reencoded)
            std::printf("    {\"%s\", 0x%016llxull, \"%s\"},\n", e.file,
                        static_cast<unsigned long long>(fingerprint(w)), re.c_str());

        // Through the slot, as the game loads it: as the current save, and as
        // the previous save behind a damaged current one.
        const std::string slot = (out / e.file).string();
        fs::create_directories(slot, ec);
        writeAll(savePath(slot), readAll(path));
        World loaded;
        LoadResult r = loadSave(slot, loaded);
        CHECK(r.ok && !r.fromPrevious && fingerprint(loaded) == e.fingerprint);
        CHECK(r.message == "Loaded your save.");
        writeAll(previousSavePath(slot), readAll(path));
        writeAll(savePath(slot), damaged(readAll(path), "payload-bit"));
        World fallback;
        r = loadSave(slot, fallback);
        CHECK(r.ok && r.fromPrevious && fingerprint(fallback) == e.fingerprint);
        CHECK(r.message.rfind("Your latest save was refused (", 0) == 0);
    }

    for (const Written& t : kWritten) {
        const std::string d = hexOf(encodeSave(played(t.ticks)));
        CHECK(d == t.digest);
        if (d != t.digest) std::printf("    {%lld, \"%s\"},\n", static_cast<long long>(t.ticks), d.c_str());
    }

    const std::vector<uint8_t> first = readAll(dir + "/" + kFixtures[0].file);
    for (const Refusal& r : kRefusals) {
        World w;
        std::string why;
        CHECK(!decodeSave(damaged(first, r.damage), w, &why));
        CHECK(why == r.why);
        if (why != r.why) std::printf("    {\"%s\", \"%s\"},\n", r.damage, why.c_str());
    }

    TEST_MAIN_END();
}
