// S03.03 asset registry tests (Vega). CHECK PASS n/n, exit 0 iff all pass.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "lumen/assets/assets.hpp"
#include "lumen/assets/assets_c.h"

using namespace lumen::assets;
namespace fs = std::filesystem;

static int g_pass = 0, g_total = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++g_total;                                                      \
        if (cond) { ++g_pass; } else {                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);  \
        }                                                               \
    } while (0)

static std::span<const std::uint8_t> bytesOf(const std::string& s) {
    return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()};
}

int main() {
    // --- SHA-256 known vectors (FIPS 180-4 / NIST examples) ---
    CHECK(Sha256::hashHex(std::string_view("")) ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Sha256::hashHex(std::string_view("abc")) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Sha256::hashHex(std::string_view(
              "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(Sha256::hashHex(std::string_view(
              "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklm"
              "noijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu")) ==
          "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
    {
        Sha256 h;  // one million 'a', streamed in odd chunks
        const std::string chunk(997, 'a');
        for (int i = 0; i < 1000; ++i) h.update(std::string_view(chunk));
        h.update(std::string_view(std::string(3000, 'a')));
        CHECK(Sha256::toHex(h.final()) ==
              "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    }
    // Streaming == one-shot across padding/block boundaries.
    for (std::size_t len : {1u, 55u, 56u, 57u, 63u, 64u, 65u, 119u, 120u,
                            127u, 128u, 129u, 1000u}) {
        std::string data(len, '\0');
        for (std::size_t i = 0; i < len; ++i)
            data[i] = static_cast<char>((i * 31 + 7) & 0xFF);
        Sha256 h;
        for (char c : data) h.update(std::string_view(&c, 1));
        CHECK(Sha256::toHex(h.final()) ==
              Sha256::hashHex(std::string_view(data)));
    }
    // Hex round-trip + validation.
    {
        const auto d = Sha256::hash(std::string_view("lumen"));
        const auto back = Sha256::fromHex(Sha256::toHex(d));
        CHECK(back.has_value() && *back == d);
        CHECK(Sha256::isHexDigest(Sha256::toHex(d)));
        CHECK(!Sha256::isHexDigest("xyz"));
        CHECK(!Sha256::fromHex(std::string(63, 'a')).has_value());
        CHECK(!Sha256::fromHex(std::string(64, 'g')).has_value());
    }
    // Reuse after final() (auto-reset).
    {
        Sha256 h;
        h.update(std::string_view("abc"));
        const std::string first = Sha256::toHex(h.final());
        h.update(std::string_view("abc"));
        CHECK(Sha256::toHex(h.final()) == first);
    }

    // --- Registration, dedup, idempotence ---
    AssetRegistry reg;
    const std::string id1 = reg.registerText("wash", AssetKind::Fixture,
                                             "fixtures/wash.json", "wash-v1");
    const std::string id2 = reg.registerText("loop", AssetKind::Media,
                                             "media/loop.mp4", "frames-123");
    const std::string id3 = reg.registerText("loop-copy", AssetKind::Media,
                                             "media/backup/loop.mp4",
                                             "frames-123");
    CHECK(!id1.empty() && !id2.empty() && !id3.empty());
    CHECK(id1 != id2 && id2 != id3);
    CHECK(reg.registerText("loop", AssetKind::Media, "media/loop.mp4",
                           "frames-123") == id2);  // idempotent
    {
        const auto s = reg.stats();
        CHECK(s.entries == 3 && s.blobs == 2 && s.dedupHits == 1);
        CHECK(s.savedBytes == std::string("frames-123").size());
        CHECK(s.logicalBytes == s.storedBytes + s.savedBytes);
        CHECK(reg.duplicateHashes().size() == 1);
        CHECK(reg.findByHash(Sha256::hashHex(std::string_view("frames-123")))
                  .size() == 2);
        CHECK(reg.byKind(AssetKind::Media).size() == 2);
        CHECK(reg.search("LOOP").size() == 2);
        CHECK(reg.search("fixtures/").size() == 1);
        CHECK(reg.find(id1)->sha256 ==
              Sha256::hashHex(std::string_view("wash-v1")));
        CHECK(reg.find("ast-9999") == nullptr);
    }
    // Invalid registrations rejected.
    CHECK(reg.registerText("", AssetKind::Media, "media/x.mp4", "x").empty());
    CHECK(reg.registerText("x", AssetKind::Media, "../escape.mp4", "x")
              .empty());
    CHECK(reg.registerText("x", AssetKind::Media, "/abs/x.mp4", "x").empty());
    CHECK(reg.registerText("x", AssetKind::Media, "a//b.mp4", "x").empty());
    CHECK(reg.registerText("x", AssetKind::Media, "a\\b.mp4", "x").empty());
    CHECK(reg.registerExternal("x", AssetKind::Gobo, "gobos/x.png",
                               "not-a-hash", 3)
              .empty());
    CHECK(AssetRegistry::isSafeRelativePath("a/b-c_d.1.png"));
    CHECK(!AssetRegistry::isSafeRelativePath("a/./b.png"));
    CHECK(!AssetRegistry::isSafeRelativePath(""));

    // --- Reference counting ---
    const std::string loopHash =
        Sha256::hashHex(std::string_view("frames-123"));
    CHECK(reg.blobRefCount(loopHash) == 2);
    CHECK(reg.acquire(id2) && reg.acquire(id2));
    CHECK(reg.blobRefCount(loopHash) == 4);  // 2 entries + 2 pins
    CHECK(!reg.remove(id2));                 // pinned: refused
    CHECK(reg.release(id2) && reg.release(id2));
    CHECK(!reg.release(id2));  // below zero refused
    CHECK(!reg.acquire("ast-9999"));
    CHECK(reg.remove(id3));  // one entry left on the blob
    CHECK(reg.blobRefCount(loopHash) == 1);
    CHECK(reg.stats().blobs == 2);
    CHECK(reg.remove(id2));  // last ref: blob erased
    CHECK(reg.blobRefCount(loopHash) == -1);
    CHECK(reg.stats().blobs == 1);
    CHECK(!reg.remove(id2));  // already gone

    // --- External entries + file verification (temp dir) ---
    const fs::path root = fs::temp_directory_path() / "lumen_assets_test";
    fs::remove_all(root);
    fs::create_directories(root / "gobos");
    {
        std::ofstream out(root / "gobos" / "star.png", std::ios::binary);
        out << "star-bytes";
    }
    {
        std::ofstream out(root / "gobos" / "moon.png", std::ios::binary);
        out << "moon-BYTES";  // same length as expected, wrong content
    }
    AssetRegistry ext;
    const std::string star = ext.registerExternal(
        "star", AssetKind::Gobo, "gobos/star.png",
        Sha256::hashHex(std::string_view("star-bytes")), 10);
    const std::string moon = ext.registerExternal(
        "moon", AssetKind::Gobo, "gobos/moon.png",
        Sha256::hashHex(std::string_view("moon-bytes")), 10);
    const std::string sun = ext.registerExternal(
        "sun", AssetKind::Gobo, "gobos/sun.png",
        Sha256::hashHex(std::string_view("sun-bytes!")), 10);
    CHECK(ext.find(star)->status == Integrity::Unknown);
    CHECK(ext.verifyEntry(star, root.string()) == Integrity::Ok);
    CHECK(ext.verifyEntry(moon, root.string()) == Integrity::Corrupt);
    CHECK(ext.verifyEntry(sun, root.string()) == Integrity::Missing);
    CHECK(ext.verifyEntry("ast-9999", root.string()) == Integrity::Unknown);
    {
        const auto s = ext.verifyAll(root.string());
        CHECK(s.ok == 1 && s.corrupt == 1 && s.missing == 1 && s.unknown == 0);
        CHECK(ext.byStatus(Integrity::Missing).size() == 1);
    }
    // Size mismatch alone is corrupt; verifyBytes both ways.
    CHECK(ext.verifyBytes(star, bytesOf(std::string("star-bytes"))) ==
          Integrity::Ok);
    CHECK(ext.verifyBytes(star, bytesOf(std::string("star"))) ==
          Integrity::Corrupt);
    ext.verifyAll(root.string());  // restore ok/missing/corrupt
    // Prune missing (unpinned only).
    CHECK(ext.acquire(sun));
    CHECK(ext.pruneMissing() == 0);  // pinned missing entry kept
    CHECK(ext.release(sun));
    CHECK(ext.pruneMissing() == 1);
    CHECK(ext.stats().entries == 2);
    fs::remove_all(root);

    // External blob gains bytes when same content registered in memory.
    {
        AssetRegistry mix;
        const std::string a = mix.registerExternal(
            "ext", AssetKind::Audio, "audio/a.wav",
            Sha256::hashHex(std::string_view("tone")), 4);
        CHECK(!mix.find(a)->inMemory);
        mix.registerText("mem", AssetKind::Audio, "audio/b.wav", "tone");
        CHECK(mix.verifyEntry(a, "/nonexistent") == Integrity::Ok);
        CHECK(mix.find(a)->inMemory);
        // Hash/size contradiction rejected.
        CHECK(mix.registerExternal("bad", AssetKind::Audio, "audio/c.wav",
                                   Sha256::hashHex(std::string_view("tone")),
                                   999)
                  .empty());
    }

    // --- Manifest export/import round-trip + atomic failure ---
    AssetRegistry demo = makeDemoRegistry();
    {
        const auto s = demo.stats();
        CHECK(s.entries == 6 && s.blobs == 5 && s.dedupHits == 1);
        CHECK(s.ok == 4 && s.missing == 1 && s.corrupt == 1);
        CHECK(s.totalPins == 1 && s.pinnedEntries == 1);
        CHECK(s.savedBytes ==
              std::string("LUMEN-SIM-MEDIA-LOOP-FRAMES-0123456789").size());
    }
    const std::string manifest = demo.exportManifest();
    CHECK(manifest.rfind("LUMEN-ASSETS-MANIFEST\t1\n", 0) == 0);
    AssetRegistry restored;
    const ImportResult imp = restored.importManifest(manifest);
    CHECK(imp.ok && imp.imported == 6);
    CHECK(restored.stats().entries == 6 && restored.stats().blobs == 5);
    CHECK(restored.stats().unknown == 6);  // imported: not yet verified
    CHECK(restored.exportManifest() == manifest);  // stable round-trip
    // Escaped names survive.
    {
        AssetRegistry esc;
        esc.registerText("weird\tname\n", AssetKind::Other, "misc/w.bin", "w");
        AssetRegistry esc2;
        CHECK(esc2.importManifest(esc.exportManifest()).ok);
        CHECK(esc2.entries()[0].logicalName == "weird\tname\n");
    }
    // Bad manifests leave the registry untouched (atomic).
    const std::string before = restored.exportManifest();
    CHECK(!restored.importManifest("garbage\n").ok);
    CHECK(!restored.importManifest(
                   "LUMEN-ASSETS-MANIFEST\t1\nast-0001\tmedia\tx\t../evil\t3\t" +
                   std::string(64, 'a') + "\n")
               .ok);
    CHECK(!restored.importManifest(
                   "LUMEN-ASSETS-MANIFEST\t1\nast-0001\tmedia\tx\tm/x\t3\tzz\n")
               .ok);
    CHECK(!restored.importManifest(
                   "LUMEN-ASSETS-MANIFEST\t2\n")
               .ok);
    CHECK(restored.exportManifest() == before);
    CHECK(restored.importManifest("LUMEN-ASSETS-MANIFEST\t1\n").ok);
    CHECK(restored.stats().entries == 0);

    // --- C ABI demo ---
    lumen_assets* c = lumen_assets_create();
    CHECK(c != nullptr);
    CHECK(lumen_assets_entry_count(c) == 0);
    CHECK(lumen_assets_seed_demo(c) == 0);
    CHECK(lumen_assets_entry_count(c) == 6);
    CHECK(lumen_assets_blob_count(c) == 5);
    CHECK(lumen_assets_dedup_hits(c) == 1);
    CHECK(lumen_assets_ok_count(c) == 4);
    CHECK(lumen_assets_missing_count(c) == 1);
    CHECK(lumen_assets_corrupt_count(c) == 1);
    CHECK(lumen_assets_unknown_count(c) == 0);
    CHECK(lumen_assets_total_pins(c) == 1);
    CHECK(lumen_assets_saved_bytes(c) ==
          static_cast<int>(
              std::string("LUMEN-SIM-MEDIA-LOOP-FRAMES-0123456789").size()));
    CHECK(lumen_assets_logical_bytes(c) > lumen_assets_saved_bytes(c));
    char buf[8192];
    const int n = lumen_assets_summary(c, buf, sizeof buf);
    CHECK(n > 0 && std::string(buf).find("entries=6") != std::string::npos);
    const int m = lumen_assets_export_manifest(c, buf, sizeof buf);
    CHECK(m > 0 &&
          std::string(buf).rfind("LUMEN-ASSETS-MANIFEST", 0) == 0);
    char tiny[4];
    CHECK(lumen_assets_summary(c, tiny, sizeof tiny) == 3 && tiny[3] == '\0');
    CHECK(lumen_assets_summary(nullptr, buf, sizeof buf) == 0);
    CHECK(lumen_assets_seed_demo(nullptr) != 0);
    lumen_assets_destroy(c);
    lumen_assets_destroy(nullptr);

    std::printf("CHECK PASS %d/%d\n", g_pass, g_total);
    return g_pass == g_total ? 0 : 1;
}
