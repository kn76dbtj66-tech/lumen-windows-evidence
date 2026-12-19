#include "lumen/cueedit/cueedit.hpp"
#include "lumen/cueguard/cueguard.hpp"
#include "lumen/cueguard/cueguard_cueedit.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::cueguard;

namespace {

void check(bool condition, const char* expression, int line, int& passed, int& total) {
    ++total;
    if (condition) {
        ++passed;
    } else {
        std::cerr << "CHECK FAIL line " << line << ": " << expression << '\n';
    }
}

CueList named_list(std::string id, std::string name, std::vector<std::string> tags) {
    CueList list;
    list.id = std::move(id);
    list.name = std::move(name);
    list.tags = std::move(tags);
    return list;
}

} // namespace

#define CHECK(expression) check((expression), #expression, __LINE__, passed, total)

int main() {
    int passed = 0;
    int total = 0;

    CHECK(!physical_output_enabled);

    CueList encoded_list;
    encoded_list.id = "list\t1";
    encoded_list.name = "Amber\nCue";
    encoded_list.tags = {"zeta", "alpha"};

    Cue cue;
    cue.id = "cue-1";
    cue.name = "Main";
    cue.fade_in_s = 0.25;
    cue.fade_out_s = 0.5;
    cue.follow_s = 0.75;
    cue.strobe_hz = 0.0;
    cue.intensity_peak = 1.0;
    cue.tags = {"z", "a"};
    encoded_list.cues.push_back(cue);

    const std::string expected_encoding =
        "LUMEN-CUEGUARD\t1\n"
        "L\tlist\\t1\tAmber\\nCue\t2\talpha\tzeta\n"
        "C\tcue-1\tMain\t0.25\t0.5\t0.75\t\t0\t1\t0\t2\ta\tz";
    const std::string actual_encoding = encode(encoded_list);
    CHECK(actual_encoding == expected_encoding);

    std::string decode_error;
    const auto decoded = decode(actual_encoding, &decode_error);
    CHECK(decoded.has_value());
    if (decoded) {
        const std::vector<std::string> expected_list_tags{"alpha", "zeta"};
        const std::vector<std::string> expected_cue_tags{"a", "z"};
        CHECK(decoded->id == encoded_list.id);
        CHECK(decoded->name == encoded_list.name);
        CHECK(decoded->tags == expected_list_tags);
        CHECK(decoded->cues.size() == 1);
        if (!decoded->cues.empty()) {
            CHECK(decoded->cues[0].tags == expected_cue_tags);
            CHECK(decoded->cues[0].follow_s == cue.follow_s);
            CHECK(decoded->cues[0].hang_s == cue.hang_s);
        }
    }

    CueList unsafe;
    unsafe.id = "unsafe";
    unsafe.name = "Rapid Sequence";
    Cue high_first;
    high_first.id = "high-1";
    high_first.intensity_peak = 0.9;
    high_first.strobe_hz = 4.0;
    high_first.follow_s = 0.1;
    Cue low;
    low.id = "low";
    low.intensity_peak = 0.1;
    low.follow_s = 0.1;
    Cue high_last;
    high_last.id = "high-2";
    high_last.intensity_peak = 0.9;
    unsafe.cues = {high_first, low, high_last};

    const Evaluation blocked = evaluate(unsafe);
    CHECK(blocked.blocked);
    CHECK(std::any_of(blocked.findings.begin(), blocked.findings.end(),
        [](const Finding& finding) { return finding.rule == "strobe.rate"; }));
    CHECK(std::any_of(blocked.findings.begin(), blocked.findings.end(),
        [](const Finding& finding) { return finding.rule == "flash.sequence"; }));

    SafetyProfile warning_profile;
    warning_profile.strobe_mode = GuardMode::warn;
    warning_profile.rapid_sequence_mode = GuardMode::warn;
    const Evaluation warned = evaluate(unsafe, warning_profile);
    CHECK(!warned.blocked);
    CHECK(warned.has_warnings());

    CueList blackout_list;
    blackout_list.id = "blackout";
    Cue blackout;
    blackout.id = "cue-blackout";
    blackout.blackout = true;
    blackout.intensity_peak = 0.0;
    blackout_list.cues.push_back(blackout);
    const Evaluation blackout_result = evaluate(blackout_list);
    CHECK(!blackout_result.blocked);
    CHECK(std::any_of(blackout_result.findings.begin(), blackout_result.findings.end(),
        [](const Finding& finding) { return finding.rule == "blackout"; }));

    CueList amber = named_list("fixture-z", "Amber Lamp", {"amber-mark", "keep"});
    CueList blue = named_list("fixture-b", "Blue Lamp", {"keep"});
    CueList twin_c = named_list("fixture-c", "Twin Lamp", {"keep"});
    CueList twin_a = named_list("fixture-a", "Twin Lamp", {"keep"});

    CueList copied = amber;
    CHECK(copied == amber);
    copied.tags.push_back("changed");
    CHECK(amber.tags.size() == 2);
    CHECK(copied.tags.size() == 3);

    Registry source;
    CHECK(source.insert(amber));
    CHECK(source.insert(blue));
    CHECK(source.insert(twin_c));
    CHECK(source.insert(twin_a));

    const auto default_search = source.search();
    CHECK(default_search.size() == 4);
    CHECK(default_search.front().name == "Amber Lamp");

    SearchOptions descending;
    descending.sort_by = SortField::name;
    descending.descending = true;
    const auto descending_search = source.search(descending);
    CHECK(descending_search.size() == 4);
    CHECK(descending_search.front().id == "fixture-a");

    descending.query = "amber-mark";
    descending.tag = "keep";
    const auto filtered_descending = source.search(descending);
    CHECK(filtered_descending.size() == 1);
    CHECK(filtered_descending.front().id == "fixture-z");

    Registry merged;
    CueList old_amber = named_list("fixture-z", "Old Name", {});
    CHECK(merged.insert(old_amber));
    merged.merge(source);
    const std::vector<std::string> expected_ids{
        "fixture-a", "fixture-b", "fixture-c", "fixture-z"};
    CHECK(merged.ids() == expected_ids);
    CHECK(merged.find("fixture-z") != nullptr);
    CHECK(merged.find("fixture-z")->name == "Amber Lamp");

    const std::string exported = merged.export_text();
    Registry imported;
    CHECK(imported.import_text(exported, &decode_error));
    CHECK(imported.ids() == expected_ids);
    const auto before_bad_import = imported.ids();
    CHECK(!imported.import_text("not a cue list", &decode_error));
    CHECK(imported.ids() == before_bad_import);

    Registry preset_registry;
    const auto presets = built_in_presets();
    CHECK(presets.size() == 2);
    CHECK(preset_registry.add_preset("safe_fade", "my-safe", "My Safe Demo"));
    CHECK(preset_registry.find("my-safe") != nullptr);
    CHECK(preset_registry.find("my-safe")->name == "My Safe Demo");
    CHECK(built_in_templates().size() == 1);

    CueTemplate cue_template;
    cue_template.required_tags = {"required"};
    cue_template.min_cues = 2;
    cue_template.max_strobe_hz = 3.0;
    CueList template_candidate;
    template_candidate.id = "candidate";
    Cue template_cue;
    template_cue.id = "candidate-cue";
    template_candidate.cues.push_back(template_cue);
    const TemplateEvaluation template_result =
        evaluate_template(template_candidate, cue_template);
    CHECK(!template_result.matches);
    CHECK(template_result.failed_count() == 2);
    CHECK(template_result.missing_count() == 0);
    CHECK(std::all_of(template_result.checks.begin(), template_result.checks.end(),
        [](const TemplateCheck& item) { return item.present; }));

    // --- CueListGuard over the real cueedit list (no virtual model) ---
    {
        using namespace lumen::cueedit;
        CueListEditor ed;
        Timing def; def.fade_out = 4.0;
        CHECK(ed.set_defaults(def));
        lumen::cueedit::Cue a; a.number = 1; a.label = "Intro"; a.timing.fade_in = 2.0;
        lumen::cueedit::Cue b; b.number = 2; b.label = "Verse";
        lumen::cueedit::Cue c; c.number = 3.5; c.label = "Chorus";
        CHECK(ed.append(a) && ed.append(b) && ed.append(c));
        ed.clear_history();

        CueListGuard guard;
        CHECK(!guard.attached() && guard.project().cues.empty());
        CHECK(!guard.set_strobe(0, 12.0));  // detached: refused
        guard.attach(&ed);
        CHECK(guard.attached());
        CueList proj = guard.project();
        CHECK(proj.cues.size() == 3);
        CHECK(proj.cues[0].id == "Q1" && proj.cues[2].id == "Q3.5");
        CHECK(proj.cues[0].name == "Intro" && proj.cues[2].name == "Chorus");
        // Resolved timing: explicit fade-in, inherited fade-in, list
        // default fade-out.
        CHECK(proj.cues[0].fade_in_s == 2.0 && proj.cues[1].fade_in_s == 2.0);
        CHECK(proj.cues[0].fade_out_s == 4.0);
        CHECK(!guard.evaluate().blocked && guard.evaluate().findings.empty());

        // Safety intent by position, keyed by stable id: follows the cue
        // across move/renumber, finding names the operator number.
        CHECK(guard.set_strobe(2, 12.0));
        Evaluation ev = guard.evaluate();
        CHECK(ev.blocked && ev.findings.size() == 1);
        CHECK(ev.findings[0].rule == "strobe.rate");
        CHECK(ev.findings[0].cue_id == "Q3.5");
        CHECK(ed.move(2, 0));
        CHECK(guard.project().cues[0].strobe_hz == 12.0);
        CHECK(ed.renumber(10, 10));
        CHECK(guard.evaluate().findings[0].cue_id == "Q10");
        CHECK(ed.undo() && ed.undo());  // list undo: back to Q1,Q2,Q3.5
        CHECK(guard.evaluate().findings[0].cue_id == "Q3.5");

        // Invalid intents change nothing, history included.
        const bool could_undo = guard.can_undo();
        CHECK(!guard.set_strobe(2, 500.0) && !guard.set_intensity(2, 1.5));
        CHECK(!guard.set_strobe(99, 1.0) && guard.can_undo() == could_undo);
        CHECK(guard.project().cues[2].strobe_hz == 12.0);

        // Unified undo: list steps already undone above, so the next
        // chronological step is the guard strobe; list stays intact.
        CHECK(guard.undo() && !guard.evaluate().blocked);
        CHECK(ed.size() == 3 && guard.can_redo());
        CHECK(guard.redo() && guard.evaluate().blocked);

        // Erase in cueedit: finding leaves with the cue; undoing the
        // erase restores cue AND its safety attributes (orphan kept).
        CHECK(ed.erase(2));
        CHECK(guard.project().cues.size() == 2);
        CHECK(!guard.evaluate().blocked && guard.orphan_attrs() == 1);
        CHECK(ed.undo());
        CHECK(guard.evaluate().blocked && guard.orphan_attrs() == 0);

        // Duplicate: new stable id, default attrs (no strobe inherited).
        CHECK(ed.duplicate(2));
        proj = guard.project();
        CHECK(proj.cues.size() == 4 && proj.cues[3].strobe_hz == 0.0);
        CHECK(ed.undo());

        // Timing edit in cueedit is live in the projection.
        CHECK(ed.set_timing(0, TimingField::FadeIn, 0.5));
        CHECK(guard.project().cues[0].fade_in_s == 0.5);
        CHECK(ed.undo());

        // Follow mapping: follow on cue i+1 is the interval after cue i.
        CHECK(ed.set_timing(1, TimingField::Follow, 0.25));
        proj = guard.project();
        CHECK(proj.cues[0].follow_s && *proj.cues[0].follow_s == 0.25);
        CHECK(ed.undo());

        // Intensity jump + blackout warnings on real cues.
        CHECK(guard.set_strobe(2, 0.0));
        CHECK(guard.set_intensity(2, 0.1));
        ev = guard.evaluate();
        CHECK(!ev.blocked && ev.has_warnings());
        CHECK(guard.set_blackout(2, true));
        CHECK(guard.evaluate().findings.size() >= 2);
        CHECK(guard.undo() && guard.undo() && guard.undo());
        CHECK(guard.evaluate().blocked);  // strobe 12 back via guard undo

        // Profile intent validated; warn mode downgrades the block.
        SafetyProfile warn = guard.profile();
        warn.strobe_mode = GuardMode::warn;
        CHECK(guard.set_profile(warn) && !guard.evaluate().blocked);
        SafetyProfile bad = warn; bad.max_flashes_per_second = 0.0;
        CHECK(!guard.set_profile(bad));
        CHECK(guard.profile().strobe_mode == GuardMode::warn);
        CHECK(guard.undo() && guard.evaluate().blocked);

        // Prune orphans is undoable; re-attach to another list resets.
        CHECK(ed.erase(2) && guard.prune_orphans());
        CHECK(guard.orphan_attrs() == 0 && !guard.prune_orphans());
        CHECK(guard.undo() && guard.orphan_attrs() == 1);
        CueListEditor other;
        lumen::cueedit::Cue x; x.number = 1; x.label = "Altra";
        CHECK(other.append(x));
        guard.attach(&other);
        CHECK(guard.project().cues.size() == 1);
        CHECK(guard.project().cues[0].strobe_hz == 0.0);
        // Unified history seeds from the editor stack (the append).
        CHECK(guard.can_undo() && guard.undo_depth() == 1);
        CHECK(guard.orphan_attrs() == 0);
        CHECK(guard.undo() && other.size() == 0);
        CHECK(guard.redo() && other.size() == 1);
        guard.detach();
        CHECK(!guard.attached() && guard.project().cues.empty());
    }


    // --- Unified chronological undo across list + guard edits ---
    {
        using namespace lumen::cueedit;
        auto mk = [](double n, const char* label) {
            lumen::cueedit::Cue c; c.number = n; c.label = label; return c;
        };
        CueListEditor ed;
        CHECK(ed.append(mk(1, "Intro")) && ed.append(mk(2, "Verse")));
        ed.clear_history();
        CueListGuard guard;
        guard.attach(&ed);
        CHECK(!guard.can_undo() && guard.undo_depth() == 0);
        CHECK(ed.has_history_observer());

        // Interleave list / guard / list; undo walks back in order.
        CHECK(ed.append(mk(3, "Chorus")));            // list
        CHECK(guard.set_strobe(2, 12.0));             // guard -> blocked
        CHECK(guard.evaluate().blocked);
        CHECK(ed.set_label(0, "Apertura"));           // list
        CHECK(guard.undo_depth() == 3);
        CHECK(guard.undo_label() == "set cue label");
        CHECK(guard.undo() && ed.at(0)->label == "Intro");
        CHECK(guard.evaluate().blocked);              // guard edit intact
        CHECK(guard.undo_label() == "set strobe");
        CHECK(guard.undo() && !guard.evaluate().blocked);
        CHECK(ed.size() == 3);                        // list intact
        CHECK(guard.undo() && ed.size() == 2);
        CHECK(!guard.can_undo() && guard.redo_depth() == 3);
        CHECK(guard.redo_label() == "insert cue");
        CHECK(guard.redo() && ed.size() == 3);
        CHECK(guard.redo() && guard.evaluate().blocked);
        CHECK(guard.redo() && ed.at(0)->label == "Apertura");
        CHECK(!guard.can_redo());

        // A new edit on either side invalidates redo on both.
        CHECK(guard.undo());                          // label undone
        CHECK(guard.can_redo() && ed.can_redo());
        CHECK(guard.set_intensity(0, 0.5));           // guard edit
        CHECK(!guard.can_redo() && !ed.can_redo());
        CHECK(guard.undo());                          // intensity undone
        CHECK(guard.can_redo());
        CHECK(ed.append(mk(4, "Finale")));            // list edit
        CHECK(!guard.can_redo());

        // Failed intents add no step on either side.
        const std::size_t depth = guard.undo_depth();
        CHECK(!guard.set_strobe(0, 999.0) && guard.undo_depth() == depth);
        CHECK(!ed.append(mk(4, "Dup")) && guard.undo_depth() == depth);

        // Batch and transaction commit are one chronological step each;
        // rollback is none.
        CHECK(ed.apply_batch({EditOp::set_label(0, "A"),
                              EditOp::set_label(1, "B")}, "batch-x"));
        CHECK(guard.undo_depth() == depth + 1);
        CHECK(guard.undo_label() == "batch-x");
        CHECK(guard.undo() && ed.at(0)->label == "Intro" &&
              ed.at(1)->label == "Verse");
        CHECK(ed.begin_transaction("tx-x"));
        CHECK(ed.set_label(0, "T1") && ed.set_label(1, "T2"));
        CHECK(guard.undo_depth() == depth);           // nothing yet
        CHECK(ed.commit_transaction());
        CHECK(guard.undo_depth() == depth + 1 &&
              guard.undo_label() == "tx-x");
        CHECK(guard.undo() && ed.at(0)->label == "Intro");
        CHECK(ed.begin_transaction());
        CHECK(ed.set_label(0, "Nope"));
        CHECK(ed.rollback_transaction());
        CHECK(guard.undo_depth() == depth && ed.at(0)->label == "Intro");

        // Direct editor undo bypassing the guard is reconciled.
        CHECK(ed.append(mk(5, "Extra")));
        CHECK(ed.undo() && ed.size() == 4);
        CHECK(guard.can_redo() && guard.redo_label() == "insert cue");
        CHECK(guard.redo() && ed.size() == 5);

        // Profile steps interleave too.
        SafetyProfile warn = guard.profile();
        warn.strobe_mode = GuardMode::warn;
        CHECK(guard.set_profile(warn) && !guard.evaluate().blocked);
        CHECK(guard.undo_label() == "set safety profile");
        CHECK(guard.undo() && guard.evaluate().blocked);

        // clear_history clears the one unified history on both sides.
        guard.clear_history();
        CHECK(!guard.can_undo() && !ed.can_undo() && !guard.can_redo());

        // Detach removes the observer; later list edits are not recorded.
        guard.detach();
        CHECK(!ed.has_history_observer());
        CHECK(ed.append(mk(6, "Solo")) && !guard.can_undo());
    }
    {
        // Editor undo cap trims oldest: unified depth follows, no
        // phantom steps at the bottom of the stack.
        using namespace lumen::cueedit;
        CueListEditor ed(3);
        CueListGuard guard;
        guard.attach(&ed);
        for (int i = 1; i <= 5; ++i) {
            lumen::cueedit::Cue c; c.number = i; c.label = "c";
            CHECK(ed.append(c));
        }
        CHECK(guard.undo_depth() == 3);
        CHECK(guard.undo() && guard.undo() && guard.undo());
        CHECK(!guard.undo() && ed.size() == 2);
    }

    if (passed != total) {
        return 1;
    }
    std::cout << "CHECK PASS " << passed << '/' << total << '\n';
    return 0;
}
