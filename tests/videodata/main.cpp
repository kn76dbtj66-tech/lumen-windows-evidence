#include "lumen/videodata/videodata.hpp"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::videodata;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (!(condition)) {                                                \
            ++failures;                                                    \
            std::cerr << "CHECK FAIL: " #condition << '\n';                \
        }                                                                  \
    } while (false)

VideoLayer make_layer(
    std::string id,
    std::string name,
    std::string source,
    std::uint32_t order,
    std::uint64_t first,
    std::uint64_t last) {
    VideoLayer layer;
    layer.id = std::move(id);
    layer.name = std::move(name);
    layer.source = std::move(source);
    layer.stack_order = order;
    layer.first_frame = first;
    layer.last_frame = last;
    return layer;
}

} // namespace


int bench() {
    using Clock = std::chrono::steady_clock;
    for (const std::size_t n : {1000U, 5000U}) {
        VideoDocument doc;
        doc.title = "Bench";
        for (std::size_t i = 0; i < n; ++i) {
            VideoLayer layer;
            layer.id = "layer-" + std::to_string(i);
            layer.name = "Layer " + std::to_string(i);
            layer.source = "demo:bench";
            layer.last_frame = 900;
            layer.stack_order = static_cast<std::uint32_t>(i);
            layer.tags = {"show", "bench"};
            layer.favorite = i % 10U == 0U;
            if (!doc.layers.insert(layer)) return 1;
        }
        Preset preset; preset.name = "bench"; preset.profile = doc.profile;
        (void)doc.presets.insert(preset);
        doc.order = registry_order(doc);
        auto measure = [&](const char* label, auto&& fn) {
            double ms = 1e18;
            for (int rep = 0; rep < 3; ++rep) {
                const auto start = Clock::now();
                fn();
                ms = std::min(ms,
                    std::chrono::duration<double, std::milli>(
                        Clock::now() - start).count());
            }
            std::cout << "bench N=" << n << ' ' << label << ' ' << ms
                      << " ms/op\n";
        };
        SearchQuery query; query.text = "layer-99";
        query.order = SortOrder::Registry;
        measure("search", [&] {
            if (search_entries_ex(doc, query).empty()) std::exit(2);
        });
        measure("registry", [&] {
            if (registry_order(doc).size() != n + 1U) std::exit(2);
        });
        measure("propose", [&] {
            auto proposal = propose_layer(
                doc, LayerRequest{"background", {"show"}, true});
            if (!proposal.valid) std::exit(2);
        });
        std::vector<std::string> ids;
        for (std::size_t i = 0; i < n; ++i)
            ids.push_back("layer:layer-" + std::to_string(i));
        measure("batch-add-tag", [&] {
            auto result = batch_entries(doc, ids, "add-tag",
                                        "serata", 0);
            if (result.changed != n) std::exit(2);
        });
        measure("report-csv", [&] {
            if (report(doc, 1).empty()) std::exit(2);
        });
        std::string encoded;
        measure("export", [&] { encoded = export_document(doc); });
        measure("import", [&] {
            VideoDocument restored;
            if (!import_document(encoded, restored)) std::exit(2);
        });
    }
    std::cout << "bench done best-of-3 (sync import/report/export declared, "
                 "no frame claim at N=5000)\n";
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) {
        return bench();
    }
    Profile profile;
    profile.codec = Codec::raw;
    profile.pixel_format = PixelFormat::rgb8;
    profile.width = 2;
    profile.height = 1;
    profile.fps_numerator = 30;
    profile.fps_denominator = 1;

    const std::vector<std::uint8_t> frame{1, 2, 3, 4, 5, 6};
    const auto raw_packet = encode(profile, std::span<const std::uint8_t>(frame));
    CHECK(raw_packet.ok);
    const auto raw_decoded =
        decode(profile, std::span<const std::uint8_t>(raw_packet.data));
    CHECK(raw_decoded.ok);
    CHECK(raw_decoded.data == frame);

    auto rle_profile = profile;
    rle_profile.codec = Codec::rle;
    const std::vector<std::uint8_t> repeated{7, 7, 7, 7, 9, 9};
    const auto rle_packet =
        encode(rle_profile, std::span<const std::uint8_t>(repeated));
    CHECK(rle_packet.ok);
    const auto rle_decoded =
        decode(rle_profile, std::span<const std::uint8_t>(rle_packet.data));
    CHECK(rle_decoded.ok);
    CHECK(rle_decoded.data == repeated);
    CHECK(!encode(profile, std::span<const std::uint8_t>(repeated.data(), 5)).ok);
    CHECK(!decode(profile, std::span<const std::uint8_t>(rle_packet.data)).ok);

    VideoLayerRegistry registry;
    auto wash = make_layer("wash", "Warm Wash", "media/a", 2, 0, 20);
    auto key = make_layer("key", "Key Light", "media/b", 1, 10, 30);
    CHECK(registry.insert(wash));
    CHECK(registry.insert(key));
    CHECK(!registry.insert(wash));
    CHECK(registry.size() == 2U);
    CHECK(registry.find("wash") != nullptr);
    CHECK(registry.find("missing") == nullptr);

    LayerFilter filter;
    filter.text = "WARM";
    auto found = registry.query(filter, LayerSort::name);
    CHECK(found.size() == 1U);
    CHECK(found.front().id == "wash");

    filter = LayerFilter{};
    filter.visible = true;
    filter.first_frame = 15;
    filter.last_frame = 25;
    found = registry.query(filter, LayerSort::stack_order);
    CHECK(found.size() == 2U);

    found = registry.query(LayerFilter{}, LayerSort::name, false);
    CHECK(found.size() == 2U);
    CHECK(found.front().name == "Warm Wash");

    auto updated = wash;
    updated.name = "Updated Wash";
    CHECK(registry.update(updated));
    CHECK(registry.find("wash")->name == "Updated Wash");
    CHECK(!registry.erase("absent"));
    CHECK(registry.erase("wash"));
    CHECK(!registry.contains("wash"));

    VideoDocument document;
    document.title = "Studio\n:Scene";
    document.profile = profile;
    CHECK(document.layers.insert(key));
    CHECK(document.layers.insert(wash));
    CHECK(document.presets.insert(Preset{"compact", profile}));
    CHECK(!document.presets.insert(Preset{"compact", profile}));
    CHECK(document.presets.find("compact") != nullptr);

    VideoTemplate video_template;
    video_template.name = "starter";
    video_template.profile = rle_profile;
    video_template.layers.push_back(
        make_layer("base", "Base Video", "media/base", 0, 0, 100));
    CHECK(document.templates.insert(video_template));
    CHECK(document.templates.find("starter") != nullptr);

    std::string export_error;
    const auto serialized = export_document(document, &export_error);
    CHECK(!serialized.empty());
    CHECK(export_error.empty());
    CHECK(serialized == export_document(document));

    VideoDocument restored;
    std::string import_error;
    CHECK(import_document(serialized, restored, &import_error));
    CHECK(import_error.empty());
    CHECK(restored.title == document.title);
    CHECK(restored.profile == document.profile);
    CHECK(restored.layers.size() == document.layers.size());
    CHECK(restored.presets.find("compact") != nullptr);
    CHECK(restored.templates.find("starter") != nullptr);
    CHECK(restored.templates.find("starter")->layers.size() == 1U);
    CHECK(export_document(restored) == serialized);

    const auto saved_title = restored.title;
    CHECK(!import_document("not a document", restored));
    CHECK(restored.title == saved_title);

    // ---- Depth (S20.91) ----
    {
        VideoDocument doc;
        doc.title = "Depth";
        doc.profile = profile;
        auto bg = make_layer("bg", "Background", "demo:bg", 0, 0, 900);
        bg.tags = {"show", "ambient"};
        bg.favorite = true;
        auto key2 = make_layer("key", "Key", "demo:key", 1, 0, 600);
        auto logo = make_layer("logo", "Logo", "demo:logo", 2, 0, 300);
        logo.locked = true;
        CHECK(doc.layers.insert(bg));
        CHECK(doc.layers.insert(key2));
        CHECK(doc.layers.insert(logo));
        Preset hd; hd.name = "hd"; hd.profile = profile;
        hd.tags = {"show"}; hd.favorite = true;
        CHECK(doc.presets.insert(hd));
        VideoTemplate starter; starter.name = "starter";
        starter.profile = profile; starter.layers = {bg, logo};
        starter.tags = {"show"};
        CHECK(doc.templates.insert(starter));
        doc.order = registry_order(doc);
        CHECK(doc.order.size() == 5U);
        CHECK(doc.order.front() == "layer:bg");

        // search/filter/sort
        SearchQuery q; q.text = "back";
        CHECK(search_entries_ex(doc, q).size() == 1U);
        q = SearchQuery{}; q.tags_any = {"show"};
        CHECK(search_entries_ex(doc, q).size() == 3U);
        q = SearchQuery{}; q.favorites_only = true;
        CHECK(search_entries_ex(doc, q).size() == 2U);
        q = SearchQuery{}; q.locked_only = true;
        auto locked_hits = search_entries_ex(doc, q);
        CHECK(locked_hits.size() == 1U &&
              locked_hits.front().name == "logo");
        q = SearchQuery{}; q.order = SortOrder::Favorite;
        CHECK(search_entries_ex(doc, q).front().favorite);
        q = SearchQuery{}; q.order = SortOrder::NameDescending;
        CHECK(search_entries_ex(doc, q).front().name == "starter");

        // locked-safe meta/edit/remove/move/rename
        bool threw = false;
        try { set_note(doc, EntryKind::Layer, "logo", "x"); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        threw = false;
        try { remove_entry(doc, EntryKind::Layer, "logo"); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        threw = false;
        try { move_entry(doc, EntryKind::Layer, "logo", 0); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        set_favorite(doc, EntryKind::Layer, "logo", true);
        CHECK(doc.layers.find("logo")->favorite);
        set_locked(doc, EntryKind::Layer, "logo", false);
        set_note(doc, EntryKind::Layer, "logo", "nota logo");
        set_tags(doc, EntryKind::Layer, "logo", {"Logo", "show"});
        CHECK(doc.layers.find("logo")->tags.size() == 2U);
        threw = false;
        try { set_tags(doc, EntryKind::Layer, "logo", {"bad tag!"}); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        set_locked(doc, EntryKind::Layer, "logo", true);

        // rename layer rewrites template copies; locked
        // template holder refuses
        rename_entry(doc, EntryKind::Layer, "bg", "background");
        CHECK(doc.layers.contains("background"));
        CHECK(doc.templates.find("starter")->layers.front().id ==
              "background");
        set_locked(doc, EntryKind::Template, "starter", true);
        threw = false;
        try { rename_entry(doc, EntryKind::Layer, "background", "bg2"); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        CHECK(doc.layers.contains("background"));
        set_locked(doc, EntryKind::Template, "starter", false);
        rename_entry(doc, EntryKind::Preset, "hd", "hd30");
        CHECK(doc.presets.find("hd30") != nullptr);

        // duplicate (copy unlocked), move registry
        duplicate_entry(doc, EntryKind::Layer, "logo", "logo2");
        CHECK(doc.layers.contains("logo2"));
        CHECK(!doc.layers.find("logo2")->locked);
        move_entry(doc, EntryKind::Template, "starter", 0);
        CHECK(registry_order(doc).front() == "template:starter");

        // user templates
        add_preset_from_document(doc, "captured");
        CHECK(doc.presets.find("captured") != nullptr);
        add_template_from_layers(doc, "snapshot");
        CHECK(doc.templates.find("snapshot")->layers.size() ==
              doc.layers.size());
        const auto before_layers = doc.layers.size();
        CHECK(instantiate_template(doc, "starter", "act2") == 2U);
        CHECK(doc.layers.size() == before_layers + 2U);
        CHECK(doc.layers.contains("act2-background"));

        // batch counted locked/missing/skipped/dedupe
        auto batch = batch_entries(
            doc,
            {"layer:key", "layer:logo", "layer:missing",
             "layer:key", "bogus:x"},
            "add-tag", "serata", 0);
        CHECK(batch.valid && batch.changed == 1U &&
              batch.locked == 1U && batch.missing == 2U &&
              batch.skipped == 1U);
        batch = batch_entries(doc, {"layer:key", "preset:hd30"},
                              "visible", "", 0);
        CHECK(batch.changed == 1U && batch.skipped == 1U);
        CHECK(!doc.layers.find("key")->visible);
        batch = batch_entries(doc, {"layer:logo"}, "lock", "", 0);
        CHECK(batch.changed == 1U);
        CHECK(!doc.layers.find("logo")->locked);
        threw = false;
        try { (void)batch_entries(doc, {"layer:key"}, "explode", "", 0); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);

        // stats/diagnostics + report formats
        const auto summary = stats(doc);
        CHECK(summary.layers == doc.layers.size());
        CHECK(summary.issue_count == summary.diagnostics.size());
        CHECK(report(doc, 0).find("TX OFF") != std::string::npos);
        CHECK(report(doc, 1).starts_with("kind,name"));
        CHECK(report(doc, 2).find("| layer |") != std::string::npos);
        threw = false;
        try { (void)report(doc, 9); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);

        // codec v2 meta+order+safety; txOff false refused;
        // v1 still decodes
        const auto encoded2 = export_document(doc);
        CHECK(encoded2.starts_with("LUMEN-VD 2\n"));
        CHECK(encoded2.find("safety noOutput=1 txOff=1") !=
              std::string::npos);
        VideoDocument restored2;
        CHECK(import_document(encoded2, restored2));
        CHECK(restored2.layers.find("logo")->note == "nota logo");
        CHECK(registry_order(restored2) == registry_order(doc));
        auto tampered = encoded2;
        const auto at = tampered.find("txOff=1");
        tampered.replace(at, 7, "txOff=0");
        VideoDocument untouched;
        untouched.title = "keep";
        CHECK(!import_document(tampered, untouched));
        CHECK(untouched.title == "keep");
        const std::string v1 =
            "LUMEN-VD 1\ntitle 3:Old \nprofile 0 1 2 1 30 1\n"
            "presets 0\ntemplates 0\nlayers 1\n"
            "layer 2:bg 10:Background 4:demo 0 90 0 1 0 1000\n";
        VideoDocument legacy;
        CHECK(import_document(v1, legacy));
        CHECK(legacy.layers.size() == 1U);

        // import policies
        auto rejected = import_policy(doc, encoded2,
                                      ImportPolicy::Reject);
        CHECK(!rejected.valid && rejected.skipped >= 1U);
        auto skipped = import_policy(doc, encoded2,
                                     ImportPolicy::SkipExisting);
        CHECK(skipped.valid && skipped.added == 0U &&
              skipped.skipped >= 1U);
        set_locked(doc, EntryKind::Layer, "key", true);
        auto replaced = import_policy(
            doc, encoded2, ImportPolicy::ReplaceUnlocked);
        CHECK(replaced.valid && replaced.skipped >= 1U);
        CHECK(doc.layers.find("key")->locked);
        set_locked(doc, EntryKind::Layer, "key", false);
        const auto layers_before = doc.layers.size();
        auto renamed = import_policy(doc, encoded2,
                                     ImportPolicy::RenameIncoming);
        CHECK(renamed.valid && renamed.renamed >= 1U);
        CHECK(doc.layers.size() > layers_before);

        // AI propose/preview/teach variant/explain
        auto proposal = propose_layer(
            doc, LayerRequest{"background", {"show"}, true});
        CHECK(proposal.valid && proposal.score > 50);
        CHECK(proposal.layer.source.rfind("ai-proposal:", 0) == 0U);
        CHECK(proposal.explain.find("TX OFF") != std::string::npos);
        CHECK(preview_layer(doc, proposal.layer)
                  .find("undoable") != std::string::npos);
        TeachFeedback teach;
        teach.rejected_signatures.push_back(
            layer_signature(proposal.layer));
        auto variant = propose_layer(
            doc, LayerRequest{"background", {"show"}, true}, teach);
        CHECK(variant.valid);
        CHECK(layer_signature(variant.layer) !=
              layer_signature(proposal.layer));
        auto generic = propose_layer(doc, LayerRequest{"xyzzy", {}, false});
        CHECK(generic.valid && generic.score < proposal.score);
    }

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
