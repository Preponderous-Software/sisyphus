// The meshes: well-formed, finite, and the boulder painted by its modules.
#include <cmath>

#include "bridge/geometry.h"
#include "check.h"
#include "sim/hill.h"

using namespace sisyphus;
using namespace sisyphus::bridge;

namespace {
bool wellFormed(const MeshData& m) {
    if (m.positions.size() != m.normals.size() || m.positions.size() != m.colors.size()) return false;
    if (m.positions.size() % 3 || m.indices.size() % 3) return false;
    for (uint32_t i : m.indices)
        if (i >= m.vertexCount()) return false;
    for (float f : m.positions)
        if (!std::isfinite(f)) return false;
    for (float c : m.colors)
        if (!(c >= 0 && c <= 1)) return false;
    return true;
}

// How many vertices carry exactly this colour.
size_t verticesColored(const MeshData& m, Rgb c) {
    size_t n = 0;
    for (size_t i = 0; i < m.colors.size(); i += 3)
        if (m.colors[i] == c.r && m.colors[i + 1] == c.g && m.colors[i + 2] == c.b) ++n;
    return n;
}

// Every face of a box faces away from its centre: its normal, and its winding,
// point out, so Strata's back-face culling keeps the faces seen from outside.
bool facesOutward(const MeshData& m, Vec3 centre) {
    for (size_t t = 0; t < m.indices.size(); t += 3) {
        Vec3 p[3], n[3];
        for (size_t k = 0; k < 3; ++k) {
            const size_t v = m.indices[t + k] * 3;
            p[k] = {m.positions[v], m.positions[v + 1], m.positions[v + 2]};
            n[k] = {m.normals[v], m.normals[v + 1], m.normals[v + 2]};
        }
        const Vec3 e1 = p[1] - p[0], e2 = p[2] - p[0];
        const Vec3 wound{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
        const Vec3 out = (p[0] + p[1] + p[2]) * (1.0f / 3.0f) - centre;
        if (dot(wound, out) <= 0) return false;
        for (const Vec3& v : n)
            if (dot(v, out) <= 0 || std::fabs(length(v) - 1) > 1e-4f) return false;
    }
    return true;
}
}  // namespace

int main() {
    const TerrainData t = buildTerrain();
    CHECK(t.samplesX >= 2 && t.samplesX <= 1025 && t.samplesZ >= 2 && t.samplesZ <= 1025);
    CHECK(t.heights.size() == static_cast<size_t>(t.samplesX * t.samplesZ));
    CHECK(t.colors.size() == t.heights.size() * 3);
    // It covers the whole walkable hill, valley to summit.
    CHECK(t.origin[2] <= hill::zOf(hill::kTopS));
    CHECK(t.origin[2] + static_cast<float>(t.samplesZ - 1) * t.cell >= hill::zOf(hill::kValleyS));
    CHECK(t.origin[0] <= -hill::kWalkHalf && t.origin[0] + static_cast<float>(t.samplesX - 1) * t.cell >= hill::kWalkHalf);

    CHECK(wellFormed(buildTown()));
    CHECK(!buildTown().empty());
    CHECK(wellFormed(buildMarkers(0)));
    CHECK(buildMarkers(3).indices.size() > buildMarkers(0).indices.size() - 1);
    CHECK(wellFormed(buildAvatar(false)) && wellFormed(buildAvatar(true)));

    World w = newWorld(1);
    const MeshData b = buildBoulder(w);
    CHECK(wellFormed(b));
    CHECK(b.indices.size() == 1280 * 3);
    // Every vertex on the unit sphere.
    for (size_t i = 0; i < b.positions.size(); i += 3) {
        const float r = std::sqrt(b.positions[i] * b.positions[i] + b.positions[i + 1] * b.positions[i + 1] +
                                  b.positions[i + 2] * b.positions[i + 2]);
        CHECK(std::fabs(r - 1) < 1e-4f);
    }
    // Rot changes the boulder's colours, and its key.
    const uint64_t fresh = boulderKey(w);
    w.modules[0].health = 0;
    CHECK(boulderKey(w) != fresh);
    const MeshData rotten = buildBoulder(w);
    CHECK(rotten.colors != b.colors);
    // A module's colour darkens as it rots.
    Module m;
    m.active = true;
    const Rgb a = moduleColor(0, m);
    m.health = 0.2f;
    const Rgb c = moduleColor(0, m);
    CHECK(c.r + c.g + c.b != a.r + a.g + a.b);
    CHECK(townWindows().size() >= 30);

    // A box is six quads, wound and lit outwards; so is a tilted one.
    MeshData box;
    box.box({1, 2, 3}, {2, 4, 3.5f}, {0.5f, 0.5f, 0.5f});
    CHECK(wellFormed(box));
    CHECK(box.vertexCount() == 24 && box.indices.size() == 36);
    CHECK(facesOutward(box, {1.5f, 3, 3.25f}));
    MeshData tilted;
    tilted.orientedBox({0, 0, 0}, {1.1f, -0.2f, 0}, {0, 0.7f, 0}, {0, 0, 0.04f}, {0.5f, 0.5f, 0.5f});
    CHECK(facesOutward(tilted, {0.55f, 0.25f, 0.02f}));
    // A triangle faces the side it winds counter-clockwise towards.
    MeshData tri;
    tri.triangle({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0.5f, 0.5f, 0.5f});
    CHECK(tri.normals[2] == 1.0f && tri.indices.size() == 3);

    // The avatar's parts are boxes, so every face is a quad.
    CHECK(buildAvatar(false).indices.size() % 36 == 0 && buildAvatar(true).indices.size() % 36 == 0);
    // Its tunic colour is the one asked for.
    const Rgb red{0.6f, 0.1f, 0.1f};
    CHECK(verticesColored(buildAvatar(true, red), red) == 24);

    // A gold pennant on each shipped terrace's post, and on the summit's cairn once it is reached.
    const Rgb gold{0.95f, 0.66f, 0.12f};
    CHECK(verticesColored(buildMarkers(0), gold) == 0);
    for (int best = 1; best < hill::kSummit; ++best) CHECK(verticesColored(buildMarkers(best), gold) == static_cast<size_t>(best) * 24);
    CHECK(verticesColored(buildMarkers(hill::kSummit), gold) == static_cast<size_t>(hill::kSummit) * 24);
    for (int best = 0; best <= hill::kSummit; ++best) CHECK(wellFormed(buildMarkers(best)));

    // No cairns until the boulder first comes back down.
    World cw = newWorld(1);
    CHECK(buildCairns(cw).empty());
    CHECK(cairnsKey(cw) == 0);
    // A cairn is three stones, and a stone more for every eight modules.
    cw.cairnCount = 1;
    cw.cairns[0].major = 1;
    cw.cairns[0].modules = 0;
    const MeshData firstCairn = buildCairns(cw);
    CHECK(wellFormed(firstCairn));
    CHECK(firstCairn.indices.size() == 3 * 36);
    cw.cairns[0].modules = kMaxModules;
    CHECK(buildCairns(cw).indices.size() == static_cast<size_t>(3 + kMaxModules / 8) * 36);
    // It stands at its base, on the ground.
    const Vec3 base = cairnBase(0);
    for (size_t i = 0; i < firstCairn.positions.size(); i += 3) {
        CHECK(std::fabs(firstCairn.positions[i] - base.x) < 0.6f);
        CHECK(firstCairn.positions[i + 1] >= base.y - 0.1f);
        CHECK(std::fabs(firstCairn.positions[i + 2] - base.z) < 0.6f);
    }
    // The key changes with each cairn raised, and with the newest's version.
    const uint64_t one = cairnsKey(cw);
    CHECK(one != 0);
    cw.cairnCount = 2;
    cw.cairns[1].major = 2;
    const uint64_t two = cairnsKey(cw);
    CHECK(two != one);
    cw.cairns[1].major = 3;
    CHECK(cairnsKey(cw) != two);
    CHECK(wellFormed(buildCairns(cw)));

    // Each issue has its own tint, and a module with one shows it.
    for (int ia = 0; ia < kIssueKinds; ++ia)
        for (int ib = ia + 1; ib < kIssueKinds; ++ib) {
            const Rgb ca = issueColor(static_cast<Issue>(ia)), cb = issueColor(static_cast<Issue>(ib));
            CHECK(ca.r != cb.r || ca.g != cb.g || ca.b != cb.b);
        }
    Module plain;
    plain.active = true;
    Module flagged = plain;
    flagged.issue = Issue::Advisory;
    const Rgb p0 = moduleColor(2, plain), f0 = moduleColor(2, flagged);
    CHECK(f0.r > p0.r);
    // A module that is down is the same dark whatever its hue or issue.
    plain.health = 0;
    flagged.health = 0;
    const Rgb d0 = moduleColor(0, plain), d1 = moduleColor(5, flagged);
    CHECK(d0.r == d1.r && d0.g == d1.g && d0.b == d1.b);
    CHECK(d0.r + d0.g + d0.b < 0.2f);
    // A boulder with no active modules has nothing to draw, and a key of its own.
    World bare = newWorld(1);
    const uint64_t withModules = boulderKey(bare);
    for (Module& mod : bare.modules) mod.active = false;
    CHECK(buildBoulder(bare).empty());
    CHECK(boulderKey(bare) != withModules);
    TEST_MAIN_END();
}
