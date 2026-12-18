// LUMEN surface mapping. See mapping.hpp.
#include "lumen/surface/mapping.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::surface {

const char* targetKindName(TargetKind k) {
    switch (k) {
        case TargetKind::ExecutorFader: return "executor-fader";
        case TargetKind::ExecutorGo: return "executor-go";
        case TargetKind::ExecutorFlash: return "executor-flash";
        case TargetKind::ExecutorSelect: return "executor-select";
        case TargetKind::GrandMaster: return "grandmaster";
        case TargetKind::Blackout: return "blackout";
        case TargetKind::AttributeEncoder: return "attribute";
        case TargetKind::CueGo: return "cue-go";
        case TargetKind::CueBack: return "cue-back";
        case TargetKind::PageNext: return "page-next";
        case TargetKind::PagePrev: return "page-prev";
        case TargetKind::ProgrammerClear: return "programmer-clear";
        case TargetKind::Custom: return "custom";
    }
    return "custom";
}

bool Target::operator<(const Target& o) const {
    if (kind != o.kind) return kind < o.kind;
    if (index != o.index) return index < o.index;
    return attribute < o.attribute;
}

std::string Target::toString() const {
    switch (kind) {
        case TargetKind::ExecutorFader: return "executor.fader." + std::to_string(index);
        case TargetKind::ExecutorGo: return "executor.go." + std::to_string(index);
        case TargetKind::ExecutorFlash: return "executor.flash." + std::to_string(index);
        case TargetKind::ExecutorSelect: return "executor.select." + std::to_string(index);
        case TargetKind::GrandMaster: return "grandmaster";
        case TargetKind::Blackout: return "blackout";
        case TargetKind::AttributeEncoder: return "attribute." + attribute;
        case TargetKind::CueGo: return "cue.go";
        case TargetKind::CueBack: return "cue.back";
        case TargetKind::PageNext: return "page.next";
        case TargetKind::PagePrev: return "page.prev";
        case TargetKind::ProgrammerClear: return "programmer.clear";
        case TargetKind::Custom: return "custom." + attribute;
    }
    return "custom." + attribute;
}

std::optional<Target> Target::parse(const std::string& text) {
    auto split = [&]() {
        std::vector<std::string> parts;
        std::string cur;
        for (char ch : text) {
            if (ch == '.') { parts.push_back(cur); cur.clear(); }
            else cur += ch;
        }
        parts.push_back(cur);
        return parts;
    };
    const auto p = split();
    auto indexOf = [&](const std::string& s) -> std::optional<int> {
        if (s.empty()) return std::nullopt;
        for (char ch : s)
            if (ch < '0' || ch > '9') return std::nullopt;
        const int v = std::stoi(s);
        return v >= 1 ? std::optional<int>(v) : std::nullopt;
    };
    if (p.size() == 3 && p[0] == "executor") {
        auto idx = indexOf(p[2]);
        if (!idx) return std::nullopt;
        if (p[1] == "fader") return Target{TargetKind::ExecutorFader, *idx, ""};
        if (p[1] == "go") return Target{TargetKind::ExecutorGo, *idx, ""};
        if (p[1] == "flash") return Target{TargetKind::ExecutorFlash, *idx, ""};
        if (p[1] == "select") return Target{TargetKind::ExecutorSelect, *idx, ""};
        return std::nullopt;
    }
    if (p.size() == 1) {
        if (p[0] == "grandmaster") return Target{TargetKind::GrandMaster, 0, ""};
        if (p[0] == "blackout") return Target{TargetKind::Blackout, 0, ""};
        return std::nullopt;
    }
    if (p.size() == 2) {
        if (p[0] == "attribute" && !p[1].empty())
            return Target{TargetKind::AttributeEncoder, 0, p[1]};
        if (p[0] == "custom" && !p[1].empty()) return Target{TargetKind::Custom, 0, p[1]};
        if (p[0] == "cue" && p[1] == "go") return Target{TargetKind::CueGo, 0, ""};
        if (p[0] == "cue" && p[1] == "back") return Target{TargetKind::CueBack, 0, ""};
        if (p[0] == "page" && p[1] == "next") return Target{TargetKind::PageNext, 0, ""};
        if (p[0] == "page" && p[1] == "prev") return Target{TargetKind::PagePrev, 0, ""};
        if (p[0] == "programmer" && p[1] == "clear")
            return Target{TargetKind::ProgrammerClear, 0, ""};
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
bool SurfaceMapper::bind(Binding b, bool replace) {
    if (b.controlId == kInvalidControl) return false;
    for (auto& existing : bindings_) {
        if (existing.controlId == b.controlId && existing.bank == b.bank &&
            existing.shift == b.shift) {
            if (!replace) return false;
            existing = std::move(b);
            return true;
        }
    }
    bindings_.push_back(std::move(b));
    return true;
}

bool SurfaceMapper::unbind(ControlId id, int bank, bool shift) {
    const auto before = bindings_.size();
    std::erase_if(bindings_, [&](const Binding& b) {
        return b.controlId == id && b.bank == bank && b.shift == shift;
    });
    return bindings_.size() != before;
}

const Binding* SurfaceMapper::findBinding(ControlId id) const {
    // Exact bank+shift wins, then bank-only, then any-bank, then plain.
    const Binding* fallback = nullptr;
    for (const auto& b : bindings_) {
        if (b.controlId != id) continue;
        if (b.bank == bank_ && b.shift == shift_) return &b;
        if (b.bank == bank_ && !b.shift) fallback = &b;
        else if (b.bank == -1 && b.shift == shift_ && !fallback) fallback = &b;
        else if (b.bank == -1 && !b.shift && !fallback) fallback = &b;
    }
    return fallback;
}
const Binding* SurfaceMapper::bindingFor(ControlId id) const { return findBinding(id); }

std::vector<Binding> SurfaceMapper::bindingsForTarget(const Target& t) const {
    std::vector<Binding> out;
    for (const auto& b : bindings_)
        if (b.target == t) out.push_back(b);
    return out;
}

std::vector<std::string> SurfaceMapper::conflicts() const {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < bindings_.size(); ++i)
        for (std::size_t j = i + 1; j < bindings_.size(); ++j) {
            const auto& a = bindings_[i];
            const auto& b = bindings_[j];
            if (a.controlId == b.controlId && a.bank == b.bank && a.shift == b.shift)
                out.push_back("control " + std::to_string(a.controlId) +
                              " bound twice in bank " + std::to_string(a.bank));
        }
    return out;
}

void SurfaceMapper::setHostValue(const Target& t, double value01) {
    const double v = clamp01(value01);
    const auto prev = hostValues_.find(t);
    if (prev != hostValues_.end() && std::fabs(prev->second - v) < 1e-12) return;
    hostValues_[t] = v;
    // Re-arm takeover for faders bound to this target in the current layer.
    for (const auto& b : bindings_) {
        if (!(b.target == t)) continue;
        SlotKey key{b.controlId, b.bank, b.shift};
        auto& tk = takeovers_[key];
        tk.setMode(b.takeover);
        tk.hostValueChanged(v);
    }
}
std::optional<double> SurfaceMapper::hostValue(const Target& t) const {
    const auto it = hostValues_.find(t);
    return it == hostValues_.end() ? std::nullopt : std::optional<double>(it->second);
}

std::vector<MappedAction> SurfaceMapper::process(const ControlEvent& e, double dtMs) {
    std::vector<MappedAction> out;
    if (learnTarget_) {
        Binding b;
        b.controlId = e.controlId;
        b.target = *learnTarget_;
        b.bank = bank_;
        learnTarget_.reset();
        bind(std::move(b), /*replace=*/true);
        return out;  // learned, no action this time
    }
    const Binding* b = findBinding(e.controlId);
    if (!b) return out;

    MappedAction a;
    a.target = b->target;
    a.controlId = e.controlId;
    switch (e.kind) {
        case EventKind::EncoderTurn:
        case EventKind::JogTurn: {
            const double accel = encoderAcceleration(e.delta, dtMs);
            a.isDelta = true;
            a.delta = double(e.delta) * b->encoderStep * accel * (b->invert ? -1.0 : 1.0);
            out.push_back(a);
            break;
        }
        case EventKind::FaderMove:
        case EventKind::TouchStripMove: {
            double physical = clamp01(e.value01);
            if (b->invert) physical = 1.0 - physical;
            SlotKey key{b->controlId, b->bank, b->shift};
            auto& tk = takeovers_[key];
            tk.setMode(b->takeover);
            const auto applied = tk.update(physical);
            if (!applied) break;  // pickup not caught yet: stay silent
            a.value01 = applyCurve(b->curve, *applied);
            out.push_back(a);
            break;
        }
        case EventKind::ButtonPress:
        case EventKind::EncoderPush:
            if (e.kind == EventKind::EncoderPush && !e.pressed) break;
            a.pressed = true;
            a.value01 = 1.0;
            out.push_back(a);
            break;
        case EventKind::ButtonRelease:
            // Only flash-style targets care about release; emit for all so
            // the host can decide (momentary semantics).
            a.pressed = false;
            a.value01 = 0.0;
            out.push_back(a);
            break;
        case EventKind::FaderTouch:
            break;  // touch is state, not an action (motor hold-off is local)
    }
    return out;
}

std::vector<FeedbackCommand> SurfaceMapper::feedbackFor(const Target& t, double value01,
                                                        const std::string& label) const {
    std::vector<FeedbackCommand> out;
    const double v = clamp01(value01);
    for (const auto& b : bindings_) {
        if (!(b.target == t)) continue;
        if (b.bank != -1 && b.bank != bank_) continue;  // only visible layer
        double shown = b.invert ? 1.0 - v : v;
        switch (t.kind) {
            case TargetKind::ExecutorFader:
            case TargetKind::GrandMaster:
                out.push_back(FeedbackCommand::motor(b.controlId, shown));
                out.push_back(FeedbackCommand::led(b.controlId, v > 0.001,
                                                   99, 102, 241));  // Photon indigo
                break;
            case TargetKind::AttributeEncoder:
                out.push_back(FeedbackCommand::ring(b.controlId, shown));
                break;
            case TargetKind::Blackout:
                out.push_back(FeedbackCommand::led(b.controlId, v > 0.5, 239, 68, 68));
                break;
            default:
                out.push_back(FeedbackCommand::led(b.controlId, v > 0.5, 34, 211, 238));
                break;
        }
        if (!label.empty() && t.kind == TargetKind::ExecutorFader) {
            const int strip = (t.index - 1) % 8;  // scribble strip per column
            out.push_back(FeedbackCommand::display(
                ControlId(ids::kStripDisplayFirst + strip), label, 0));
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%d%%", int(v * 100.0 + 0.5));
            out.push_back(FeedbackCommand::display(
                ControlId(ids::kStripDisplayFirst + strip), buf, 1));
        }
    }
    return out;
}

std::vector<FeedbackCommand> SurfaceMapper::feedbackSnapshot() const {
    std::vector<FeedbackCommand> out;
    for (const auto& [target, value] : hostValues_) {
        auto cmds = feedbackFor(target, value);
        out.insert(out.end(), cmds.begin(), cmds.end());
    }
    return out;
}

std::string SurfaceMapper::serialize() const {
    std::string out = "# LUMEN surface mapping v1\n";
    for (const auto& b : bindings_) {
        out += "bind " + std::to_string(b.controlId) + " " + b.target.toString();
        if (b.bank != -1) out += " bank=" + std::to_string(b.bank);
        if (b.shift) out += " shift";
        if (b.curve != Curve::Linear) out += " curve=" + std::string(curveName(b.curve));
        if (b.invert) out += " invert";
        if (b.takeover != TakeoverMode::Pickup)
            out += " takeover=" + std::string(takeoverName(b.takeover));
        if (b.encoderStep != 0.01) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), " step=%.4g", b.encoderStep);
            out += buf;
        }
        out += "\n";
    }
    return out;
}

bool SurfaceMapper::deserialize(const std::string& text, std::string* error) {
    std::vector<Binding> parsed;
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    auto failAt = [&](const std::string& msg) {
        if (error) *error = "line " + std::to_string(lineNo) + ": " + msg;
        return false;
    };
    while (std::getline(in, line)) {
        ++lineNo;
        std::istringstream ls(line);
        std::string head;
        if (!(ls >> head) || head.rfind('#', 0) == 0) continue;
        if (head != "bind") return failAt("expected 'bind'");
        long id = 0;
        std::string targetText;
        if (!(ls >> id >> targetText) || id < 1 || id > 65535)
            return failAt("bad control id or target");
        auto target = Target::parse(targetText);
        if (!target) return failAt("unknown target '" + targetText + "'");
        Binding b;
        b.controlId = ControlId(id);
        b.target = *target;
        std::string opt;
        while (ls >> opt) {
            if (opt == "shift") b.shift = true;
            else if (opt == "invert") b.invert = true;
            else if (opt.rfind("bank=", 0) == 0) b.bank = std::stoi(opt.substr(5));
            else if (opt.rfind("curve=", 0) == 0) {
                auto c = curveFromName(opt.substr(6));
                if (!c) return failAt("unknown curve");
                b.curve = *c;
            } else if (opt.rfind("takeover=", 0) == 0) {
                auto t = takeoverFromName(opt.substr(9));
                if (!t) return failAt("unknown takeover mode");
                b.takeover = *t;
            } else if (opt.rfind("step=", 0) == 0) {
                b.encoderStep = std::stod(opt.substr(5));
                if (b.encoderStep <= 0.0) return failAt("step must be positive");
            } else {
                return failAt("unknown option '" + opt + "'");
            }
        }
        parsed.push_back(std::move(b));
    }
    // All-or-nothing: a bad file never leaves a half-loaded mapping.
    bindings_.clear();
    takeovers_.clear();
    for (auto& b : parsed) bind(std::move(b), /*replace=*/true);
    return true;
}

SurfaceMapper defaultMapper(const SurfaceDescriptor& descriptor) {
    SurfaceMapper m;
    const bool reference = descriptor.find(ids::kExecutorFaderFirst) != nullptr;
    if (!reference) {
        // Generic surface: bind controls in descriptor order to executors.
        int exec = 1;
        for (const auto& c : descriptor.controls) {
            if (exec > 64) break;
            if (c.kind == ControlKind::Fader || c.kind == ControlKind::MotorFader) {
                Binding b;
                b.controlId = c.id;
                b.target = Target{TargetKind::ExecutorFader, exec++, ""};
                b.takeover = c.motorized ? TakeoverMode::Jump : TakeoverMode::Pickup;
                m.bind(b);
            }
        }
        return m;
    }
    for (int bank = 0; bank < 4; ++bank) {
        for (int i = 1; i <= 8; ++i) {
            const int exec = bank * 8 + i;
            Binding fader;
            fader.controlId = ControlId(ids::kExecutorFaderFirst + i - 1);
            fader.target = Target{TargetKind::ExecutorFader, exec, ""};
            fader.bank = bank;
            fader.takeover = TakeoverMode::Jump;  // motors keep position honest
            m.bind(fader);
            Binding go;
            go.controlId = ControlId(ids::kExecutorGoFirst + i - 1);
            go.target = Target{TargetKind::ExecutorGo, exec, ""};
            go.bank = bank;
            m.bind(go);
            Binding flash;
            flash.controlId = ControlId(ids::kExecutorFlashFirst + i - 1);
            flash.target = Target{TargetKind::ExecutorFlash, exec, ""};
            flash.bank = bank;
            m.bind(flash);
        }
    }
    auto simple = [&](ControlId id, Target t) {
        Binding b;
        b.controlId = id;
        b.target = std::move(t);
        m.bind(b);
    };
    Binding gm;
    gm.controlId = ids::kGrandMasterFader;
    gm.target = Target{TargetKind::GrandMaster, 0, ""};
    gm.takeover = TakeoverMode::Jump;
    m.bind(gm);
    simple(ids::kGo, Target{TargetKind::CueGo, 0, ""});
    simple(ids::kBack, Target{TargetKind::CueBack, 0, ""});
    simple(ids::kBlackout, Target{TargetKind::Blackout, 0, ""});
    simple(ids::kPagePrev, Target{TargetKind::PagePrev, 0, ""});
    simple(ids::kPageNext, Target{TargetKind::PageNext, 0, ""});
    simple(ids::kClear, Target{TargetKind::ProgrammerClear, 0, ""});
    static const char* kAttrs[8] = {"DIMMER", "PAN", "TILT", "ZOOM",
                                    "FOCUS", "IRIS", "COLORWHEEL", "GOBO"};
    for (int i = 0; i < 8; ++i) {
        Binding e;
        e.controlId = ControlId(ids::kEncoderFirst + i);
        e.target = Target{TargetKind::AttributeEncoder, 0, kAttrs[i]};
        e.encoderStep = (i == 1 || i == 2) ? 0.002 : 0.01;  // pan/tilt finer
        m.bind(e);
    }
    Binding jog;
    jog.controlId = ids::kJogWheel;
    jog.target = Target{TargetKind::AttributeEncoder, 0, "DIMMER"};
    jog.encoderStep = 0.001;
    m.bind(jog);
    return m;
}

}  // namespace lumen::surface
