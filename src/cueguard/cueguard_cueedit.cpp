// CueListGuard: cueguard rules over the real cueedit list (see header).
// Model only, TX OFF (physical_output_enabled stays false).
#include "lumen/cueguard/cueguard_cueedit.hpp"

#include <cmath>
#include <cstdio>

namespace lumen::cueguard {
namespace {

bool in_range(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}

}  // namespace

std::string cue_display_id(const cueedit::Cue& cue) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.17g", cue.number);
    return std::string("Q") + buf;
}

CueListGuard::~CueListGuard() {
    if (editor_) editor_->set_history_observer(nullptr);
}

void CueListGuard::attach(cueedit::CueListEditor* editor) {
    if (editor == editor_) return;
    if (editor_) editor_->set_history_observer(nullptr);
    editor_ = editor;
    attrs_.clear();
    profile_ = SafetyProfile{};
    undo_.clear();
    redo_.clear();
    unified_undo_.clear();
    unified_redo_.clear();
    if (!editor_) return;
    // Seed unified history from the editor's existing stacks: every
    // pre-attach entry is a list edit. Redo entries seed in reverse so
    // the next redo step is on top. Only top labels are known.
    for (std::size_t i = 0; i < editor_->undo_depth(); ++i)
        unified_undo_.push_back({Side::List, "cue list edit"});
    if (!unified_undo_.empty() && !editor_->undo_label().empty())
        unified_undo_.back().label = editor_->undo_label();
    for (std::size_t i = 0; i < editor_->redo_depth(); ++i)
        unified_redo_.push_back({Side::List, "cue list edit"});
    if (!unified_redo_.empty() && !editor_->redo_label().empty())
        unified_redo_.back().label = editor_->redo_label();
    editor_->set_history_observer(
        [this](cueedit::HistoryEvent event, const std::string& label) {
            on_editor_history(event, label);
        });
}

void CueListGuard::on_editor_history(cueedit::HistoryEvent event,
                                     const std::string& label) {
    if (dispatching_ || !editor_) return;  // our own dispatch echo
    using cueedit::HistoryEvent;
    switch (event) {
        case HistoryEvent::Edit:
            // New list edit invalidates redo on both sides.
            unified_redo_.clear();
            redo_.clear();
            unified_undo_.push_back({Side::List, label});
            reconcile_list_counts();
            break;
        case HistoryEvent::Undo: {
            // Direct editor undo bypassing the guard: move the most
            // recent list entry to the unified redo stack (best-effort
            // reconciliation; chronological order is only guaranteed
            // for steps taken through this guard).
            for (std::size_t i = unified_undo_.size(); i-- > 0;) {
                if (unified_undo_[i].side == Side::List) {
                    UnifiedEntry entry = unified_undo_[i];
                    unified_undo_.erase(unified_undo_.begin() +
                                        static_cast<std::ptrdiff_t>(i));
                    if (!label.empty()) entry.label = label;
                    unified_redo_.push_back(std::move(entry));
                    break;
                }
            }
            break;
        }
        case HistoryEvent::Redo: {
            for (std::size_t i = unified_redo_.size(); i-- > 0;) {
                if (unified_redo_[i].side == Side::List) {
                    UnifiedEntry entry = unified_redo_[i];
                    unified_redo_.erase(unified_redo_.begin() +
                                        static_cast<std::ptrdiff_t>(i));
                    if (!label.empty()) entry.label = label;
                    unified_undo_.push_back(std::move(entry));
                    break;
                }
            }
            break;
        }
        case HistoryEvent::ClearHistory: {
            auto drop_list = [](std::vector<UnifiedEntry>& stack) {
                std::vector<UnifiedEntry> kept;
                for (auto& e : stack)
                    if (e.side != Side::List) kept.push_back(std::move(e));
                stack = std::move(kept);
            };
            drop_list(unified_undo_);
            drop_list(unified_redo_);
            break;
        }
    }
}

void CueListGuard::reconcile_list_counts() {
    if (!editor_) return;
    auto trim = [](std::vector<UnifiedEntry>& stack, std::size_t allowed) {
        std::size_t count = 0;
        for (const auto& e : stack)
            if (e.side == Side::List) ++count;
        while (count > allowed) {
            for (std::size_t i = 0; i < stack.size(); ++i) {
                if (stack[i].side == Side::List) {
                    stack.erase(stack.begin() +
                                static_cast<std::ptrdiff_t>(i));
                    --count;
                    break;
                }
            }
        }
    };
    trim(unified_undo_, editor_->undo_depth());
    trim(unified_redo_, editor_->redo_depth());
}

CueList CueListGuard::project() const {
    CueList list;
    list.id = "cueedit";
    list.name = "Cue list (cueedit)";
    if (!editor_) return list;
    const auto& cues = editor_->cues();
    list.cues.reserve(cues.size());
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const cueedit::Cue& src = cues[i];
        const auto resolved = editor_->resolve(i);
        const SafetyAttrs attrs = attrs_for(src.id);
        Cue cue;
        cue.id = cue_display_id(src);
        cue.name = src.label;
        if (resolved) {
            cue.fade_in_s = resolved->fade_in.value;
            cue.fade_out_s = resolved->fade_out.value;
        }
        // Next cue's follow is the wait after this cue (see header).
        if (i + 1 < cues.size()) {
            if (const auto next = editor_->resolve(i + 1);
                next && next->follow.value > 0.0)
                cue.follow_s = next->follow.value;
        }
        cue.strobe_hz = attrs.strobe_hz;
        cue.intensity_peak = attrs.intensity_peak;
        cue.blackout = attrs.blackout;
        list.cues.push_back(std::move(cue));
    }
    return list;
}

Evaluation CueListGuard::evaluate() const {
    return cueguard::evaluate(project(), profile_);
}

SafetyAttrs CueListGuard::attrs_for(std::uint64_t cue_id) const {
    const auto it = attrs_.find(cue_id);
    return it == attrs_.end() ? SafetyAttrs{} : it->second;
}

bool CueListGuard::has_attrs(std::uint64_t cue_id) const {
    return attrs_.contains(cue_id);
}

std::size_t CueListGuard::orphan_attrs() const {
    if (!editor_) return attrs_.size();
    std::size_t n = 0;
    for (const auto& [id, attrs] : attrs_) {
        (void)attrs;
        if (!editor_->find_id(id)) ++n;
    }
    return n;
}

bool CueListGuard::prune_orphans() {
    if (orphan_attrs() == 0) return false;
    push_guard_undo("prune orphan safety attributes");
    if (!editor_) {
        attrs_.clear();
        return true;
    }
    for (auto it = attrs_.begin(); it != attrs_.end();) {
        if (!editor_->find_id(it->first))
            it = attrs_.erase(it);
        else
            ++it;
    }
    return true;
}

void CueListGuard::push_guard_undo(std::string label) {
    undo_.push_back({attrs_, profile_});
    if (undo_.size() > 100) {
        undo_.erase(undo_.begin());
        // Drop the oldest guard entry from the unified stack too, so
        // unified depth never promises a step the snapshots lost.
        for (std::size_t i = 0; i < unified_undo_.size(); ++i) {
            if (unified_undo_[i].side == Side::Guard) {
                unified_undo_.erase(unified_undo_.begin() +
                                    static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
    }
    redo_.clear();
    unified_redo_.clear();
    if (editor_) editor_->clear_redo();  // redo invalidated on both sides
    unified_undo_.push_back({Side::Guard, std::move(label)});
}

SafetyAttrs* CueListGuard::attrs_at(std::size_t index) {
    if (!editor_ || index >= editor_->size()) return nullptr;
    return &attrs_[editor_->cues()[index].id];
}

bool CueListGuard::set_strobe(std::size_t index, double strobe_hz) {
    if (!in_range(strobe_hz, 0.0, 100.0)) return false;
    // Validate position before touching attrs/history: attrs_at inserts.
    if (!editor_ || index >= editor_->size()) return false;
    push_guard_undo("set strobe");
    attrs_at(index)->strobe_hz = strobe_hz;
    return true;
}

bool CueListGuard::set_intensity(std::size_t index, double intensity_peak) {
    if (!in_range(intensity_peak, 0.0, 1.0)) return false;
    if (!editor_ || index >= editor_->size()) return false;
    push_guard_undo("set intensity");
    attrs_at(index)->intensity_peak = intensity_peak;
    return true;
}

bool CueListGuard::set_blackout(std::size_t index, bool blackout) {
    if (!editor_ || index >= editor_->size()) return false;
    push_guard_undo("set blackout");
    attrs_at(index)->blackout = blackout;
    return true;
}

bool CueListGuard::set_profile(const SafetyProfile& profile) {
    if (!std::isfinite(profile.max_flashes_per_second) ||
        profile.max_flashes_per_second <= 0.0 ||
        profile.max_flashes_per_second > 60.0)
        return false;
    if (!in_range(profile.intensity_jump_threshold, 0.0, 1.0)) return false;
    if (!in_range(profile.low_intensity_threshold, 0.0, 1.0) ||
        !in_range(profile.high_intensity_threshold, 0.0, 1.0) ||
        profile.high_intensity_threshold <= profile.low_intensity_threshold)
        return false;
    push_guard_undo("set safety profile");
    profile_ = profile;
    return true;
}

std::string CueListGuard::undo_label() const {
    return unified_undo_.empty() ? "" : unified_undo_.back().label;
}
std::string CueListGuard::redo_label() const {
    return unified_redo_.empty() ? "" : unified_redo_.back().label;
}

bool CueListGuard::undo_guard_snapshot() {
    if (undo_.empty()) return false;
    redo_.push_back({attrs_, profile_});
    Snapshot s = std::move(undo_.back());
    undo_.pop_back();
    attrs_ = std::move(s.attrs);
    profile_ = s.profile;
    return true;
}

bool CueListGuard::redo_guard_snapshot() {
    if (redo_.empty()) return false;
    undo_.push_back({attrs_, profile_});
    Snapshot s = std::move(redo_.back());
    redo_.pop_back();
    attrs_ = std::move(s.attrs);
    profile_ = s.profile;
    return true;
}

bool CueListGuard::undo() {
    while (!unified_undo_.empty()) {
        UnifiedEntry entry = unified_undo_.back();
        unified_undo_.pop_back();
        bool ok = false;
        if (entry.side == Side::Guard) {
            ok = undo_guard_snapshot();
        } else if (editor_) {
            dispatching_ = true;
            ok = editor_->undo();
            dispatching_ = false;
        }
        if (ok) {
            unified_redo_.push_back(std::move(entry));
            return true;
        }
        // Stale entry (native stack trimmed/cleared outside the
        // coordinator): drop it and try the next chronological step.
    }
    return false;
}

bool CueListGuard::redo() {
    while (!unified_redo_.empty()) {
        UnifiedEntry entry = unified_redo_.back();
        unified_redo_.pop_back();
        bool ok = false;
        if (entry.side == Side::Guard) {
            ok = redo_guard_snapshot();
        } else if (editor_) {
            dispatching_ = true;
            ok = editor_->redo();
            dispatching_ = false;
        }
        if (ok) {
            unified_undo_.push_back(std::move(entry));
            return true;
        }
    }
    return false;
}

void CueListGuard::clear_history() {
    undo_.clear();
    redo_.clear();
    unified_undo_.clear();
    unified_redo_.clear();
    if (editor_) {
        // One history cleared as one; suppress the observer echo (the
        // unified stacks are already empty).
        dispatching_ = true;
        editor_->clear_history();
        dispatching_ = false;
    }
}

}  // namespace lumen::cueguard
