// S07.05 multi-break patching tests (standalone, no CMake needed):
//   g++ -std=c++20 -O1 -Wall -Wextra -Iinclude
//       src/multibreak/multibreak.cpp tests/multibreak/main.cpp -o /tmp/mb
//   /tmp/mb   (also run under -fsanitize=address,undefined)
#include "lumen/multibreak/multibreak.hpp"

#include <cstdio>
#include <string>

using namespace lumen::multibreak;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_ERR(expr, err) do { ++g_checks; auto r_ = (expr); \
    if (r_.ok || r_.error != (err)) { ++g_fail; \
        std::printf("FAIL %s:%d %s -> ok=%d err=%s want %s\n", __FILE__, \
            __LINE__, #expr, (int)r_.ok, errorName(r_.error), \
            errorName(err)); } } while (0)

static PatchRequest pixelBar(int id, int mainU, int mainA, int pixU,
                             int pixA, int auxU, int auxA) {
    return {id, "lumen-pixelbar-x", "Main+Pixel", "Bar " + std::to_string(id),
            {{"main", mainU, mainA}, {"pixel", pixU, pixA}, {"aux", auxU, auxA}}};
}

int main() {
    // --- demo catalog + existing patch ---
    auto p = makeDemo();
    CHECK(p.types().size() == 3);
    CHECK(p.findType("lumen-pixelbar-x") != nullptr);
    CHECK(p.findType("nope") == nullptr);
    CHECK(p.existing().size() == 2);
    CHECK(p.usedChannels(1) == 16);          // existing beam U1.1-16
    CHECK(p.usedChannels(2) == 24);          // existing wash U2.1-24
    CHECK(p.instances().empty());
    CHECK(p.nextInstanceId() == 701);
    CHECK(!p.canUndo() && !p.canRedo());

    // --- happy path: 3 breaks, split across universes ---
    CHECK(p.patch(pixelBar(701, 1, 17, 2, 25, 1, 100)));
    const Instance* i701 = p.findInstance(701);
    CHECK(i701 != nullptr && i701->breaks.size() == 3);
    CHECK(i701->breaks[0].breakId == "main" && i701->breaks[0].end() == 32);
    CHECK(i701->breaks[1].breakId == "pixel" && i701->breaks[1].universe == 2
          && i701->breaks[1].end() == 72);
    CHECK(i701->breaks[2].breakId == "aux" && i701->breaks[2].end() == 103);
    CHECK(p.usedChannels(1) == 16 + 16 + 4);
    CHECK(p.usedChannels(2) == 24 + 48);
    CHECK(p.occupancy(1).size() == 3);
    CHECK(p.occupancy(1)[0].kind == "existing");
    CHECK(p.occupancy(1)[1].label == "701 main");
    CHECK(p.canUndo());

    // --- virtual DMX snapshot: values land per break ---
    CHECK(p.setBreakValues(701, "main", {255, 128, 7}));
    CHECK(p.setBreakValues(701, "pixel", {9, 8, 7, 6}));
    CHECK(p.setBreakValues(701, "aux", {42}));
    auto snap = p.snapshot();
    CHECK(snap.count(1) == 1 && snap.count(2) == 1);
    CHECK(snap[1][16] == 255 && snap[1][17] == 128 && snap[1][18] == 7);
    CHECK(snap[1][19] == 0);                // untouched main channel
    CHECK(snap[1][0] == 0);                 // existing range stays dark
    CHECK(snap[1][99] == 42);               // aux U1.100
    CHECK(snap[2][24] == 9 && snap[2][27] == 6);   // pixel U2.25-28
    CHECK(snap[2][0] == 0);
    CHECK_ERR(p.setBreakValues(701, "main",
              std::vector<std::uint8_t>(17, 1)), Error::InvalidValue);
    CHECK_ERR(p.setBreakValues(701, "nope", {1}), Error::UnknownBreak);
    CHECK_ERR(p.setBreakValues(999, "main", {1}), Error::UnknownInstance);
    CHECK(p.setDemoValues(701));
    snap = p.snapshot();
    CHECK(snap[1][16] == 255);              // main pattern head
    CHECK(snap[2][24] == 191);              // pixel pattern head differs
    CHECK(snap[1][99] == 127);              // aux pattern head differs

    // --- typed rejections, state unchanged ---
    const std::size_t before = p.instances().size();
    CHECK_ERR(p.patch(pixelBar(702, 1, 10, 3, 1, 3, 100)), Error::Overlap);
    //   ^ main overlaps existing U1.1-16
    CHECK_ERR(p.patch(pixelBar(702, 1, 30, 3, 1, 3, 100)), Error::Overlap);
    //   ^ main overlaps 701 main U1.17-32
    CHECK_ERR(p.patch(pixelBar(702, 3, 1, 3, 10, 3, 200)), Error::Overlap);
    //   ^ pixel overlaps own main in same universe
    CHECK_ERR(p.patch(pixelBar(702, 3, 500, 3, 1, 3, 100)), Error::Overflow);
    // pixel 48ch at 465 ends exactly at 512 (legal, below); 466 overflows:
    CHECK_ERR(p.patch(pixelBar(702, 3, 1, 3, 466, 4, 1)), Error::Overflow);
    CHECK_ERR(p.patch(pixelBar(702, 0, 1, 3, 100, 3, 200)),
              Error::InvalidUniverse);
    CHECK_ERR(p.patch(pixelBar(702, 3, 0, 3, 100, 3, 200)),
              Error::InvalidAddress);
    CHECK_ERR(p.patch({702, "nope", "Main+Pixel", "", {}}),
              Error::UnknownFixture);
    CHECK_ERR(p.patch({702, "lumen-pixelbar-x", "Nope", "", {}}),
              Error::UnknownMode);
    CHECK_ERR(p.patch({702, "lumen-pixelbar-x", "Main+Pixel", "",
                       {{"main", 3, 1}, {"main", 3, 100}, {"aux", 3, 200}}}),
              Error::DuplicateBreak);
    CHECK_ERR(p.patch({702, "lumen-pixelbar-x", "Main+Pixel", "",
                       {{"main", 3, 1}, {"pixel", 3, 100}}}),
              Error::MissingBreak);
    CHECK_ERR(p.patch({702, "lumen-pixelbar-x", "Main+Pixel", "",
                       {{"main", 3, 1}, {"pixel", 3, 100}, {"zzz", 3, 200}}}),
              Error::UnknownBreak);
    CHECK_ERR(p.patch(pixelBar(701, 3, 1, 3, 100, 3, 200)),
              Error::DuplicateFixture);
    CHECK(p.instances().size() == before);
    CHECK(p.findInstance(702) == nullptr);

    // boundary: pixel ending exactly at 512 is legal
    CHECK(p.patch(pixelBar(702, 3, 1, 3, 465, 4, 1)));
    CHECK(p.findInstance(702)->breaks[1].end() == 512);
    CHECK(p.unpatch(702));
    CHECK(p.findInstance(702) == nullptr);
    CHECK_ERR(p.unpatch(702), Error::UnknownInstance);

    // --- atomic batch patch: one bad request poisons none ---
    auto good1 = pixelBar(710, 5, 1, 5, 100, 5, 200);
    auto good2 = PatchRequest{711, "lumen-spot-dual", "Standard", "Spot",
                              {{"main", 5, 300}, {"aux", 6, 1}}};
    auto bad = pixelBar(712, 5, 10, 6, 100, 6, 200);  // main hits 710 main
    CHECK_ERR(p.patchBatch({good1, good2, bad}), Error::Overlap);
    CHECK(p.findInstance(710) == nullptr && p.findInstance(711) == nullptr);
    CHECK_ERR(p.patchBatch({}), Error::EmptyBatch);
    CHECK_ERR(p.patchBatch({good1, good1}), Error::DuplicateFixture);
    CHECK(p.findInstance(710) == nullptr);
    CHECK(p.patchBatch({good1, good2}));
    CHECK(p.findInstance(710) && p.findInstance(711));
    CHECK(p.usedChannels(5) == 16 + 48 + 4 + 20);
    CHECK(p.usedChannels(6) == 8);

    // --- atomic batch unpatch ---
    CHECK_ERR(p.unpatchBatch({710, 999}), Error::UnknownInstance);
    CHECK(p.findInstance(710) != nullptr);   // nothing removed
    CHECK_ERR(p.unpatchBatch({710, 710}), Error::DuplicateFixture);
    CHECK_ERR(p.unpatchBatch({}), Error::EmptyBatch);
    CHECK(p.unpatchBatch({710, 711}));
    CHECK(!p.findInstance(710) && !p.findInstance(711));
    CHECK(p.usedChannels(5) == 0);

    // --- repatch: merge split breaks into one universe, values kept ---
    CHECK(p.repatch(701, {{"main", 7, 1}, {"pixel", 7, 17}, {"aux", 7, 65}}));
    i701 = p.findInstance(701);
    CHECK(i701->breaks[0].universe == 7 && i701->breaks[1].address == 17
          && i701->breaks[2].end() == 68);
    snap = p.snapshot();
    CHECK(snap[7][0] == 255 && snap[7][16] == 191 && snap[7][64] == 127);
    CHECK(snap.count(1) == 0 || snap[1][16] == 0);  // old home dark
    // repatch onto itself is fine; onto existing is not, atomically
    CHECK(p.repatch(701, {{"main", 7, 1}, {"pixel", 7, 17}, {"aux", 7, 65}}));
    CHECK_ERR(p.repatch(701, {{"main", 1, 1}, {"pixel", 7, 17}, {"aux", 7, 65}}),
              Error::Overlap);
    CHECK(p.findInstance(701)->breaks[0].universe == 7);  // unchanged
    CHECK_ERR(p.repatch(999, {{"main", 7, 1}}), Error::UnknownInstance);
    CHECK_ERR(p.repatch(701, {{"main", 7, 1}, {"pixel", 7, 17}}),
              Error::MissingBreak);

    // --- undo/redo across patch, batch, unpatch, repatch ---
    auto q = makeDemo();
    CHECK_ERR(q.undo(), Error::NothingToUndo);
    CHECK_ERR(q.redo(), Error::NothingToRedo);
    CHECK(q.patch(pixelBar(701, 1, 17, 2, 25, 1, 100)));
    CHECK(q.patchBatch({pixelBar(702, 3, 1, 3, 100, 3, 200),
                        {703, "lumen-wash-quad", "Cells", "Wash",
                         {{"main", 4, 1}, {"cells", 4, 100}}}}));
    CHECK(q.instances().size() == 3);
    CHECK(q.undo());                          // batch gone as one step
    CHECK(q.instances().size() == 1 && !q.findInstance(702));
    CHECK(q.redo());
    CHECK(q.instances().size() == 3 && q.findInstance(703));
    CHECK(q.unpatchBatch({702, 703}));
    CHECK(q.instances().size() == 1);
    CHECK(q.undo());
    CHECK(q.instances().size() == 3);
    CHECK(q.repatch(701, {{"main", 8, 1}, {"pixel", 8, 17}, {"aux", 8, 65}}));
    CHECK(!q.canRedo());                      // new op clears redo
    CHECK(q.undo());
    CHECK(q.findInstance(701)->breaks[0].universe == 1);
    CHECK(q.redo());
    CHECK(q.findInstance(701)->breaks[0].universe == 8);
    // failed op does not consume/create undo steps
    CHECK_ERR(q.patch(pixelBar(704, 8, 1, 9, 1, 9, 100)), Error::Overlap);
    CHECK(q.undo());
    CHECK(q.findInstance(701)->breaks[0].universe == 1);

    // --- catalog validation ---
    MultiBreakPatch c;
    CHECK_ERR(c.registerType({"", "x", {{"M", {{"main", 4, {}}}}}}),
              Error::InvalidTypeDef);
    CHECK_ERR(c.registerType({"t", "x", {}}), Error::InvalidTypeDef);
    CHECK_ERR(c.registerType({"t", "x", {{"M", {}}}}), Error::InvalidTypeDef);
    CHECK_ERR(c.registerType({"t", "x", {{"M", {{"main", 0, {}}}}}}),
              Error::InvalidTypeDef);
    CHECK_ERR(c.registerType({"t", "x", {{"M", {{"main", 513, {}}}}}}),
              Error::InvalidTypeDef);
    CHECK_ERR(c.registerType({"t", "x",
              {{"M", {{"main", 4, {}}, {"main", 2, {}}}}}}),
              Error::DuplicateBreak);
    CHECK(c.registerType({"t", "x", {{"M", {{"main", 512, {}}}}}}));
    CHECK_ERR(c.registerType({"t", "y", {{"M", {{"main", 4, {}}}}}}),
              Error::InvalidTypeDef);
    CHECK(c.patch({1, "t", "M", "Full", {{"main", 1, 1}}}));
    CHECK(c.usedChannels(1) == 512);
    CHECK_ERR(c.addExisting({"x", 1, 1, 1}), Error::Overlap);
    CHECK_ERR(c.addExisting({"x", 2, 510, 4}), Error::Overflow);
    CHECK_ERR(c.addExisting({"x", 0, 1, 1}), Error::InvalidUniverse);
    CHECK(c.addExisting({"x", 2, 1, 4}));

    // --- state JSON shape (bridge contract) ---
    const std::string j = q.stateJson();
    CHECK(j.find("\"types\"") != std::string::npos);
    CHECK(j.find("lumen-pixelbar-x") != std::string::npos);
    CHECK(j.find("\"instances\"") != std::string::npos);
    CHECK(j.find("\"occupancy\"") != std::string::npos);
    CHECK(j.find("\"snapshot\"") != std::string::npos);
    CHECK(j.find("\"canUndo\":true") != std::string::npos);
    CHECK(j.find("nessun output fisico") != std::string::npos);

    // --- C ABI smoke (bridge path) ---
    void* eng = lumen_multibreak_create_demo();
    CHECK(eng != nullptr);
    CHECK(lumen_multibreak_patch(eng, 701, "lumen-pixelbar-x", "Main+Pixel",
          "Bar", "main:1:17,pixel:2:25,aux:1:100") == 1);
    CHECK(lumen_multibreak_patch(eng, 702, "lumen-pixelbar-x", "Main+Pixel",
          "Bar2", "main:1:17,pixel:2:100,aux:1:200") == 0);
    CHECK(lumen_multibreak_last_error_code(eng) ==
          static_cast<int>(Error::Overlap));
    CHECK(std::string(lumen_multibreak_last_error(eng)).size() > 0);
    CHECK(lumen_multibreak_patch_batch(eng,
          "710|lumen-spot-dual|Standard|S1|main:5:1,aux:5:100;"
          "711|lumen-wash-quad|Cells|W1|main:6:1,cells:6:100") == 1);
    CHECK(lumen_multibreak_demo_values(eng, 701) == 1);
    CHECK(lumen_multibreak_set_values(eng, 701, "aux", "1,2,3,4") == 1);
    CHECK(lumen_multibreak_set_values(eng, 701, "aux", "1,2,3,4,5") == 0);
    CHECK(lumen_multibreak_repatch(eng, 701,
          "main:7:1,pixel:7:17,aux:7:65") == 1);
    CHECK(lumen_multibreak_unpatch_batch(eng, "710,711") == 1);
    CHECK(lumen_multibreak_undo(eng) == 1);
    CHECK(lumen_multibreak_redo(eng) == 1);
    CHECK(std::string(lumen_multibreak_state_json(eng))
              .find("\"id\":701") != std::string::npos);
    lumen_multibreak_destroy(eng);
    CHECK(lumen_multibreak_patch(nullptr, 1, "x", "y", "", "main:1:1") == 0);

    std::printf("multibreak: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
