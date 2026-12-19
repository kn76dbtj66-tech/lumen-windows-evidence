#include "lumen/cueedit/cueedit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace lumen::cueedit {
namespace {
constexpr std::size_t kNone = static_cast<std::size_t>(-1);
bool timing_ok(const Timing& t) {
    for (auto f : {TimingField::FadeIn, TimingField::FadeOut,
                   TimingField::Delay, TimingField::Follow}) {
        const auto& v = t.slot(f);
        if (v && !valid_timing_value(*v)) return false;
    }
    return true;
}
double system_default(TimingField f) {
    switch (f) {
        case TimingField::FadeIn: return kSystemFadeIn;
        case TimingField::FadeOut: return kSystemFadeOut;
        case TimingField::Delay: return kSystemDelay;
        case TimingField::Follow: return kSystemFollow;
    }
    return 0.0;
}
std::string fmt(double v) {  // round-trip exact
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string esc(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
            o += static_cast<char>(c);
        else {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", c);
            o += buf;
        }
    }
    return o;
}
bool unesc(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return false;
        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
        if (hi < 0 || lo < 0) return false;
        out += static_cast<char>(hi * 16 + lo);
        i += 2;
    }
    return true;
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> parts;
    std::size_t b = 0;
    while (true) {
        auto p = s.find(sep, b);
        if (p == std::string::npos) { parts.push_back(s.substr(b)); break; }
        parts.push_back(s.substr(b, p - b));
        b = p + 1;
    }
    return parts;
}
bool parse_double(const std::string& s, double& v) {
    if (s.empty()) return false;
    char* end = nullptr;
    v = std::strtod(s.c_str(), &end);
    return end == s.c_str() + s.size() && std::isfinite(v);
}
bool parse_u64(const std::string& s, std::uint64_t& v) {
    if (s.empty()) return false;
    v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<std::uint64_t>(c - '0');
        if (v > (1ull << 62)) return false;
    }
    return true;
}
std::string timing_enc(const Timing& t) {
    std::string o;
    for (auto f : {TimingField::FadeIn, TimingField::FadeOut,
                   TimingField::Delay, TimingField::Follow}) {
        if (!o.empty()) o += ',';
        o += t.slot(f) ? fmt(*t.slot(f)) : "-";
    }
    return o;
}
bool timing_dec(const std::string& s, Timing& t) {
    auto parts = split(s, ',');
    if (parts.size() != 4) return false;
    Timing tmp;
    std::size_t i = 0;
    for (auto f : {TimingField::FadeIn, TimingField::FadeOut,
                   TimingField::Delay, TimingField::Follow}) {
        if (parts[i] != "-") {
            double v;
            if (!parse_double(parts[i], v) || !valid_timing_value(v))
                return false;
            tmp.slot(f) = v;
        }
        ++i;
    }
    t = tmp;
    return true;
}
}  // namespace

std::optional<double>& Timing::slot(TimingField f) {
    switch (f) {
        case TimingField::FadeIn: return fade_in;
        case TimingField::FadeOut: return fade_out;
        case TimingField::Delay: return delay;
        case TimingField::Follow: return follow;
    }
    return fade_in;
}
const std::optional<double>& Timing::slot(TimingField f) const {
    switch (f) {
        case TimingField::FadeIn: return fade_in;
        case TimingField::FadeOut: return fade_out;
        case TimingField::Delay: return delay;
        case TimingField::Follow: return follow;
    }
    return fade_in;
}
const ResolvedField& ResolvedTiming::field(TimingField f) const {
    switch (f) {
        case TimingField::FadeIn: return fade_in;
        case TimingField::FadeOut: return fade_out;
        case TimingField::Delay: return delay;
        case TimingField::Follow: return follow;
    }
    return fade_in;
}

bool valid_number(double n) {
    return std::isfinite(n) && n > 0.0 && n <= kMaxCueNumber;
}
bool valid_timing_value(double v) {
    return std::isfinite(v) && v >= 0.0 && v <= kMaxTimingSec;
}
bool valid_label(const std::string& s) {
    if (s.size() > kMaxLabelLen) return false;
    for (unsigned char c : s)
        if (c < 0x20 || c == 0x7f) return false;
    return true;
}
bool valid_cue(const Cue& c) {
    return valid_number(c.number) && valid_label(c.label) && timing_ok(c.timing);
}

EditOp EditOp::insert(std::size_t pos, Cue c) {
    EditOp o; o.kind = OpKind::Insert; o.index = pos; o.cue = std::move(c); return o;
}
EditOp EditOp::erase(std::size_t pos) {
    EditOp o; o.kind = OpKind::Erase; o.index = pos; return o;
}
EditOp EditOp::move(std::size_t from, std::size_t to) {
    EditOp o; o.kind = OpKind::Move; o.index = from; o.index2 = to; return o;
}
EditOp EditOp::duplicate(std::size_t pos, double n) {
    EditOp o; o.kind = OpKind::Duplicate; o.index = pos; o.number = n; return o;
}
EditOp EditOp::renumber(double start, double step) {
    EditOp o; o.kind = OpKind::Renumber; o.start = start; o.step = step; return o;
}
EditOp EditOp::set_number(std::size_t pos, double n) {
    EditOp o; o.kind = OpKind::SetNumber; o.index = pos; o.number = n; return o;
}
EditOp EditOp::set_label(std::size_t pos, std::string s) {
    EditOp o; o.kind = OpKind::SetLabel; o.index = pos; o.label = std::move(s); return o;
}
EditOp EditOp::set_timing(std::size_t pos, TimingField f, double v) {
    EditOp o; o.kind = OpKind::SetTiming; o.index = pos; o.field = f; o.value = v; return o;
}
EditOp EditOp::clear_timing(std::size_t pos, TimingField f) {
    EditOp o; o.kind = OpKind::ClearTiming; o.index = pos; o.field = f; return o;
}
EditOp EditOp::set_defaults(Timing t) {
    EditOp o; o.kind = OpKind::SetDefaults; o.defaults = t; return o;
}

CueListEditor::CueListEditor(std::size_t undo_cap) : undo_cap_(undo_cap) {}

// State + history copy/move; observer_ deliberately excluded (see header).
CueListEditor::CueListEditor(const CueListEditor& o)
    : cues_(o.cues_), defaults_(o.defaults_), next_id_(o.next_id_),
      undo_(o.undo_), redo_(o.redo_), undo_cap_(o.undo_cap_),
      tx_active_(o.tx_active_), tx_ops_(o.tx_ops_),
      tx_snapshot_(o.tx_snapshot_) {}
CueListEditor& CueListEditor::operator=(const CueListEditor& o) {
    if (this != &o) {
        cues_ = o.cues_; defaults_ = o.defaults_; next_id_ = o.next_id_;
        undo_ = o.undo_; redo_ = o.redo_; undo_cap_ = o.undo_cap_;
        tx_active_ = o.tx_active_; tx_ops_ = o.tx_ops_;
        tx_snapshot_ = o.tx_snapshot_;
    }
    return *this;
}
CueListEditor::CueListEditor(CueListEditor&& o) noexcept
    : cues_(std::move(o.cues_)), defaults_(o.defaults_),
      next_id_(o.next_id_), undo_(std::move(o.undo_)),
      redo_(std::move(o.redo_)), undo_cap_(o.undo_cap_),
      tx_active_(o.tx_active_), tx_ops_(o.tx_ops_),
      tx_snapshot_(std::move(o.tx_snapshot_)) {}
CueListEditor& CueListEditor::operator=(CueListEditor&& o) noexcept {
    if (this != &o) {
        cues_ = std::move(o.cues_); defaults_ = o.defaults_;
        next_id_ = o.next_id_; undo_ = std::move(o.undo_);
        redo_ = std::move(o.redo_); undo_cap_ = o.undo_cap_;
        tx_active_ = o.tx_active_; tx_ops_ = o.tx_ops_;
        tx_snapshot_ = std::move(o.tx_snapshot_);
    }
    return *this;
}

void CueListEditor::notify_history(HistoryEvent event,
                                   const std::string& label) const {
    if (observer_) observer_(event, label);
}

const char* op_kind_name(OpKind kind) {
    switch (kind) {
        case OpKind::Insert: return "insert cue";
        case OpKind::Erase: return "erase cue";
        case OpKind::Move: return "move cue";
        case OpKind::Duplicate: return "duplicate cue";
        case OpKind::Renumber: return "renumber cues";
        case OpKind::SetNumber: return "set cue number";
        case OpKind::SetLabel: return "set cue label";
        case OpKind::SetTiming: return "set cue timing";
        case OpKind::ClearTiming: return "clear cue timing";
        case OpKind::SetDefaults: return "set list defaults";
    }
    return "edit cue list";
}

const Cue* CueListEditor::at(std::size_t i) const {
    return i < cues_.size() ? &cues_[i] : nullptr;
}
const Cue* CueListEditor::find_id(std::uint64_t id) const {
    auto i = index_of_id(id);
    return i ? &cues_[*i] : nullptr;
}
const Cue* CueListEditor::find_number(double n) const {
    for (const auto& c : cues_)
        if (c.number == n) return &c;
    return nullptr;
}
std::optional<std::size_t> CueListEditor::index_of_id(std::uint64_t id) const {
    for (std::size_t i = 0; i < cues_.size(); ++i)
        if (cues_[i].id == id) return i;
    return std::nullopt;
}
bool CueListEditor::number_taken(double n, std::size_t except) const {
    for (std::size_t i = 0; i < cues_.size(); ++i)
        if (i != except && cues_[i].number == n) return true;
    return false;
}

CueListEditor::Snapshot CueListEditor::snapshot(std::string label) const {
    return {cues_, defaults_, next_id_, std::move(label)};
}
void CueListEditor::restore(const Snapshot& s) {
    cues_ = s.cues; defaults_ = s.defaults; next_id_ = s.next_id;
}
void CueListEditor::push_undo(Snapshot s) {
    redo_.clear();
    if (undo_cap_ == 0) return;
    undo_.push_back(std::move(s));
    while (undo_.size() > undo_cap_) undo_.erase(undo_.begin());
}
void CueListEditor::before_mutation(const std::string& label) {
    if (tx_active_) { ++tx_ops_; return; }
    push_undo(snapshot(label));
}

// --- raw mutators (validate fully before mutating where practical) ---
bool CueListEditor::raw_insert(std::size_t pos, Cue cue) {
    if (pos > cues_.size() || cues_.size() >= kMaxCues) return false;
    if (!valid_cue(cue) || number_taken(cue.number, kNone)) return false;
    if (cue.id != 0 && find_id(cue.id)) return false;
    if (cue.id == 0) cue.id = next_id_;
    next_id_ = std::max(next_id_, cue.id + 1);
    cues_.insert(cues_.begin() + static_cast<std::ptrdiff_t>(pos), std::move(cue));
    return true;
}
bool CueListEditor::raw_erase(std::size_t pos) {
    if (pos >= cues_.size()) return false;
    cues_.erase(cues_.begin() + static_cast<std::ptrdiff_t>(pos));
    return true;
}
bool CueListEditor::raw_move(std::size_t from, std::size_t to) {
    if (from >= cues_.size() || to >= cues_.size()) return false;
    if (from == to) return true;
    Cue c = cues_[from];
    cues_.erase(cues_.begin() + static_cast<std::ptrdiff_t>(from));
    cues_.insert(cues_.begin() + static_cast<std::ptrdiff_t>(to), std::move(c));
    return true;
}
bool CueListEditor::raw_duplicate(std::size_t pos, double new_number) {
    if (pos >= cues_.size() || cues_.size() >= kMaxCues) return false;
    Cue copy = cues_[pos];
    if (new_number == 0.0) {
        if (pos + 1 < cues_.size() && cues_[pos + 1].number > copy.number)
            new_number = (copy.number + cues_[pos + 1].number) / 2.0;
        else
            new_number = copy.number + 1.0;
    }
    if (!valid_number(new_number) || number_taken(new_number, kNone)) return false;
    copy.number = new_number;
    copy.id = next_id_++;
    if (copy.label.size() + 5 <= kMaxLabelLen) copy.label += " copy";
    cues_.insert(cues_.begin() + static_cast<std::ptrdiff_t>(pos + 1),
                 std::move(copy));
    return true;
}
bool CueListEditor::raw_renumber(double start, double step) {
    if (!valid_number(start) || !std::isfinite(step) || step <= 0.0) return false;
    if (!cues_.empty() &&
        !valid_number(start + step * static_cast<double>(cues_.size() - 1)))
        return false;
    for (std::size_t i = 0; i < cues_.size(); ++i)
        cues_[i].number = start + step * static_cast<double>(i);
    return true;
}
bool CueListEditor::raw_apply(const EditOp& op) {
    switch (op.kind) {
        case OpKind::Insert: return raw_insert(op.index, op.cue);
        case OpKind::Erase: return raw_erase(op.index);
        case OpKind::Move: return raw_move(op.index, op.index2);
        case OpKind::Duplicate: return raw_duplicate(op.index, op.number);
        case OpKind::Renumber: return raw_renumber(op.start, op.step);
        case OpKind::SetNumber:
            if (op.index >= cues_.size() || !valid_number(op.number) ||
                number_taken(op.number, op.index)) return false;
            cues_[op.index].number = op.number; return true;
        case OpKind::SetLabel:
            if (op.index >= cues_.size() || !valid_label(op.label)) return false;
            cues_[op.index].label = op.label; return true;
        case OpKind::SetTiming:
            if (op.index >= cues_.size() || !valid_timing_value(op.value))
                return false;
            cues_[op.index].timing.slot(op.field) = op.value; return true;
        case OpKind::ClearTiming:
            if (op.index >= cues_.size()) return false;
            cues_[op.index].timing.slot(op.field).reset(); return true;
        case OpKind::SetDefaults:
            if (!timing_ok(op.defaults)) return false;
            defaults_ = op.defaults; return true;
    }
    return false;
}

// --- public ops: validate on a probe copy so failures never push undo ---
bool CueListEditor::apply(const EditOp& op) {
    CueListEditor probe = *this;
    probe.undo_.clear(); probe.redo_.clear();
    if (!probe.raw_apply(op)) return false;
    const bool in_tx = tx_active_;
    before_mutation(op_kind_name(op.kind));
    cues_ = std::move(probe.cues_);
    defaults_ = probe.defaults_;
    next_id_ = probe.next_id_;
    if (!in_tx) notify_history(HistoryEvent::Edit, op_kind_name(op.kind));
    return true;
}
bool CueListEditor::insert(std::size_t pos, Cue cue) {
    return apply(EditOp::insert(pos, std::move(cue)));
}
bool CueListEditor::erase(std::size_t pos) { return apply(EditOp::erase(pos)); }
bool CueListEditor::erase_id(std::uint64_t id) {
    auto i = index_of_id(id);
    return i && erase(*i);
}
bool CueListEditor::move(std::size_t from, std::size_t to) {
    return apply(EditOp::move(from, to));
}
bool CueListEditor::duplicate(std::size_t pos, double n) {
    return apply(EditOp::duplicate(pos, n));
}
bool CueListEditor::renumber(double start, double step) {
    return apply(EditOp::renumber(start, step));
}
bool CueListEditor::set_number(std::size_t pos, double n) {
    return apply(EditOp::set_number(pos, n));
}
bool CueListEditor::set_label(std::size_t pos, std::string s) {
    return apply(EditOp::set_label(pos, std::move(s)));
}
bool CueListEditor::set_timing(std::size_t pos, TimingField f, double v) {
    return apply(EditOp::set_timing(pos, f, v));
}
bool CueListEditor::clear_timing(std::size_t pos, TimingField f) {
    return apply(EditOp::clear_timing(pos, f));
}
bool CueListEditor::set_defaults(Timing t) {
    return apply(EditOp::set_defaults(t));
}

bool CueListEditor::apply_batch(const std::vector<EditOp>& ops,
                                std::string label) {
    if (ops.empty()) return false;
    CueListEditor probe = *this;
    probe.undo_.clear(); probe.redo_.clear(); probe.tx_active_ = false;
    for (const auto& op : ops)
        if (!probe.raw_apply(op)) return false;  // atomic: nothing changed
    if (!probe.validate()) return false;
    const bool in_tx = tx_active_;
    const std::string entry_label = label.empty() ? "batch" : label;
    before_mutation(entry_label);
    if (tx_active_) tx_ops_ += ops.size() - 1;  // before_mutation counted 1
    cues_ = std::move(probe.cues_);
    defaults_ = probe.defaults_;
    next_id_ = probe.next_id_;
    if (!in_tx) notify_history(HistoryEvent::Edit, entry_label);
    return true;
}

bool CueListEditor::begin_transaction(std::string label) {
    if (tx_active_) return false;
    tx_active_ = true;
    tx_ops_ = 0;
    tx_snapshot_ = snapshot(label.empty() ? "transaction" : std::move(label));
    return true;
}
bool CueListEditor::commit_transaction() {
    if (!tx_active_) return false;
    tx_active_ = false;
    const bool had_ops = tx_ops_ > 0;
    const std::string label = tx_snapshot_.label;
    if (had_ops) push_undo(tx_snapshot_);
    tx_ops_ = 0;
    if (had_ops) notify_history(HistoryEvent::Edit, label);
    return true;
}
bool CueListEditor::rollback_transaction() {
    if (!tx_active_) return false;
    tx_active_ = false;
    tx_ops_ = 0;
    restore(tx_snapshot_);
    return true;
}

std::optional<ResolvedTiming> CueListEditor::resolve(std::size_t pos) const {
    if (pos >= cues_.size()) return std::nullopt;
    ResolvedTiming r;
    auto resolve_one = [&](TimingField f) -> ResolvedField {
        if (const auto& v = cues_[pos].timing.slot(f))
            return {*v, Provenance::Explicit, cues_[pos].id};
        for (std::size_t i = pos; i-- > 0;)
            if (const auto& v = cues_[i].timing.slot(f))
                return {*v, Provenance::PreviousCue, cues_[i].id};
        if (const auto& v = defaults_.slot(f))
            return {*v, Provenance::ListDefault, 0};
        return {system_default(f), Provenance::SystemDefault, 0};
    };
    r.fade_in = resolve_one(TimingField::FadeIn);
    r.fade_out = resolve_one(TimingField::FadeOut);
    r.delay = resolve_one(TimingField::Delay);
    r.follow = resolve_one(TimingField::Follow);
    return r;
}
std::optional<ResolvedTiming> CueListEditor::resolve_id(std::uint64_t id) const {
    auto i = index_of_id(id);
    return i ? resolve(*i) : std::nullopt;
}

std::string CueListEditor::undo_label() const {
    return undo_.empty() ? "" : undo_.back().label;
}
std::string CueListEditor::redo_label() const {
    return redo_.empty() ? "" : redo_.back().label;
}
bool CueListEditor::undo() {
    if (tx_active_ || undo_.empty()) return false;
    const std::string label = undo_.back().label;
    redo_.push_back(snapshot(label));
    restore(undo_.back());
    undo_.pop_back();
    notify_history(HistoryEvent::Undo, label);
    return true;
}
bool CueListEditor::redo() {
    if (tx_active_ || redo_.empty()) return false;
    const std::string label = redo_.back().label;
    undo_.push_back(snapshot(label));
    restore(redo_.back());
    redo_.pop_back();
    notify_history(HistoryEvent::Redo, label);
    return true;
}
void CueListEditor::clear_history() {
    undo_.clear();
    redo_.clear();
    notify_history(HistoryEvent::ClearHistory, "");
}
void CueListEditor::set_undo_cap(std::size_t cap) {
    undo_cap_ = cap;
    while (undo_.size() > undo_cap_) undo_.erase(undo_.begin());
}

bool CueListEditor::validate() const {
    if (cues_.size() > kMaxCues || !timing_ok(defaults_)) return false;
    for (std::size_t i = 0; i < cues_.size(); ++i) {
        if (cues_[i].id == 0 || !valid_cue(cues_[i])) return false;
        for (std::size_t j = i + 1; j < cues_.size(); ++j)
            if (cues_[i].id == cues_[j].id ||
                cues_[i].number == cues_[j].number) return false;
    }
    return true;
}

std::string CueListEditor::encode() const {
    std::string o = "LUMEN-CUEEDIT 1\n";
    o += "next " + std::to_string(next_id_) + "\n";
    o += "defaults " + timing_enc(defaults_) + "\n";
    for (const auto& c : cues_) {
        o += "cue " + std::to_string(c.id) + " " + fmt(c.number) + " " +
             timing_enc(c.timing) + " " + esc(c.label) + "\n";
    }
    o += "end\n";
    return o;
}

bool CueListEditor::decode(const std::string& text, CueListEditor& out) {
    auto lines = split(text, '\n');
    if (!lines.empty() && lines.back().empty()) lines.pop_back();
    if (lines.size() < 4 || lines[0] != "LUMEN-CUEEDIT 1" ||
        lines.back() != "end") return false;
    CueListEditor tmp(out.undo_cap_);
    {
        auto p = split(lines[1], ' ');
        if (p.size() != 2 || p[0] != "next" || !parse_u64(p[1], tmp.next_id_) ||
            tmp.next_id_ == 0) return false;
        auto d = split(lines[2], ' ');
        if (d.size() != 2 || d[0] != "defaults" ||
            !timing_dec(d[1], tmp.defaults_)) return false;
    }
    for (std::size_t i = 3; i + 1 < lines.size(); ++i) {
        auto p = split(lines[i], ' ');
        if (p.size() != 5 || p[0] != "cue") return false;
        Cue c;
        if (!parse_u64(p[1], c.id) || c.id == 0) return false;
        if (!parse_double(p[2], c.number)) return false;
        if (!timing_dec(p[3], c.timing)) return false;
        if (!unesc(p[4], c.label)) return false;
        if (!tmp.raw_insert(tmp.cues_.size(), c)) return false;
    }
    // next_id must stay ahead of every decoded id (raw_insert advanced it;
    // restore the encoded value only if it is still ahead).
    std::uint64_t encoded_next = 0;
    parse_u64(split(lines[1], ' ')[1], encoded_next);
    if (encoded_next < tmp.next_id_) return false;
    tmp.next_id_ = encoded_next;
    if (!tmp.validate()) return false;
    out = std::move(tmp);  // observer survives (excluded from move-assign)
    // History was replaced wholesale: let a coordinator drop stale
    // list entries instead of discovering them at undo time.
    out.notify_history(HistoryEvent::ClearHistory, "");
    return true;
}

const char* provenance_name(Provenance p) {
    switch (p) {
        case Provenance::Explicit: return "explicit";
        case Provenance::PreviousCue: return "previous-cue";
        case Provenance::ListDefault: return "list-default";
        case Provenance::SystemDefault: return "system-default";
    }
    return "?";
}
const char* field_name(TimingField f) {
    switch (f) {
        case TimingField::FadeIn: return "fade-in";
        case TimingField::FadeOut: return "fade-out";
        case TimingField::Delay: return "delay";
        case TimingField::Follow: return "follow";
    }
    return "?";
}

}  // namespace lumen::cueedit
