// LUMEN macros implementation. See macros.hpp.
#include "lumen/show/macros.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

namespace lumen::show {
namespace {
std::string trim(const std::string& s) {
    auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
std::string quoteArg(const std::string& a) {
    if (!a.empty() && a.find_first_of(" \t\"") == std::string::npos) return a;
    std::string out = "\"";
    for (char c : a) { if (c == '"') out += '\\'; out += c; }
    return out + '"';
}
// Split respecting "quoted args" and \" escapes. nullopt on unterminated quote.
std::optional<std::vector<std::string>> tokenize(const std::string& line) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
        if (i >= line.size()) break;
        std::string tok;
        if (line[i] == '"') {
            ++i;
            bool closed = false;
            while (i < line.size()) {
                if (line[i] == '\\' && i + 1 < line.size()) { tok += line[i + 1]; i += 2; }
                else if (line[i] == '"') { closed = true; ++i; break; }
                else tok += line[i++];
            }
            if (!closed) return std::nullopt;
        } else {
            while (i < line.size() && !std::isspace((unsigned char)line[i])) tok += line[i++];
        }
        out.push_back(tok);
    }
    return out;
}
}  // namespace

std::string Command::serialize() const {
    std::string out;
    if (delayBeforeSec > 0) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "@%.3f ", delayBeforeSec);
        out += buf;
    }
    out += verb;
    for (auto& a : args) { out += ' '; out += quoteArg(a); }
    return out;
}

std::optional<Command> Command::parse(const std::string& line) {
    auto toks = tokenize(trim(line));
    if (!toks || toks->empty()) return std::nullopt;
    Command cmd;
    std::size_t i = 0;
    if ((*toks)[0].starts_with('@')) {
        try { cmd.delayBeforeSec = std::stod((*toks)[0].substr(1)); }
        catch (...) { return std::nullopt; }
        if (cmd.delayBeforeSec < 0) return std::nullopt;
        i = 1;
        if (toks->size() < 2) return std::nullopt;
    }
    cmd.verb = (*toks)[i++];
    for (; i < toks->size(); ++i) cmd.args.push_back((*toks)[i]);
    return cmd;
}

double Macro::totalDurationSec() const {
    double t = 0;
    for (auto& c : commands) t += c.delayBeforeSec;
    return t;
}

std::string Macro::serialize() const {
    std::string out = "MACRO " + quoteArg(name) + " repeat=" + std::to_string(repeatCount) + "\n";
    for (auto& c : commands) out += c.serialize() + "\n";
    out += "END\n";
    return out;
}

std::optional<Macro> Macro::parse(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    Macro macro;
    bool haveHeader = false;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line.starts_with('#')) continue;
        if (!haveHeader) {
            auto toks = tokenize(line);
            if (!toks || toks->size() < 2 || (*toks)[0] != "MACRO") return std::nullopt;
            macro.name = (*toks)[1];
            for (std::size_t i = 2; i < toks->size(); ++i)
                if ((*toks)[i].starts_with("repeat=")) {
                    try { macro.repeatCount = std::stoi((*toks)[i].substr(7)); }
                    catch (...) { return std::nullopt; }
                }
            haveHeader = true;
            continue;
        }
        if (line == "END") return macro;
        auto cmd = Command::parse(line);
        if (!cmd) return std::nullopt;
        macro.commands.push_back(*cmd);
    }
    return haveHeader ? std::optional<Macro>(macro) : std::nullopt;
}

// ---- recorder ---------------------------------------------------------------
void MacroRecorder::start(std::string name, double nowSec) {
    macro_ = Macro{};
    macro_.name = std::move(name);
    lastSec_ = nowSec;
    recording_ = true;
}
bool MacroRecorder::record(Command cmd, double nowSec) {
    if (!recording_) return false;
    cmd.delayBeforeSec = std::max(0.0, nowSec - lastSec_);
    lastSec_ = nowSec;
    macro_.commands.push_back(std::move(cmd));
    return true;
}
std::optional<Macro> MacroRecorder::stop() {
    if (!recording_) return std::nullopt;
    recording_ = false;
    return macro_;
}
void MacroRecorder::cancel() { recording_ = false; macro_ = Macro{}; }

// ---- player ------------------------------------------------------------------
void MacroPlayer::reset() {
    state_ = MacroState::Idle;
    index_ = 0; loops_ = 0; waitRemaining_ = 0; waiting_ = false;
}
void MacroPlayer::play(double speed) {
    if (state_ == MacroState::Paused) { state_ = MacroState::Playing; speed_ = speed; return; }
    reset();
    speed_ = speed <= 0 ? 1.0 : speed;
    state_ = macro_.commands.empty() ? MacroState::Finished : MacroState::Playing;
}
void MacroPlayer::pause() { if (state_ == MacroState::Playing) state_ = MacroState::Paused; }
void MacroPlayer::resume() { if (state_ == MacroState::Paused) state_ = MacroState::Playing; }
void MacroPlayer::stop() { if (state_ == MacroState::Playing || state_ == MacroState::Paused) state_ = MacroState::Stopped; }

bool MacroPlayer::executeNext(const Executor& exec) {
    const Command& cmd = macro_.commands[index_];
    const bool ok = exec ? exec(cmd) : true;
    ++index_;
    waiting_ = false;
    if (!ok && policy_ == MacroErrorPolicy::StopOnError) { state_ = MacroState::Failed; return false; }
    if (index_ >= macro_.commands.size()) {
        ++loops_;
        if (macro_.repeatCount < 0 || loops_ < macro_.repeatCount) index_ = 0;
        else state_ = MacroState::Finished;
    }
    return ok;
}

int MacroPlayer::advance(double dtSec, const Executor& exec) {
    if (state_ != MacroState::Playing) return 0;
    double budget = dtSec * speed_;
    int executed = 0;
    // Guard against zero-delay infinite loops (repeat=-1 with no delays).
    for (int guard = 0; guard < 100000 && state_ == MacroState::Playing; ++guard) {
        if (!waiting_) {
            waitRemaining_ = macro_.commands[index_].delayBeforeSec;
            waiting_ = true;
        }
        if (waitRemaining_ > budget) { waitRemaining_ -= budget; break; }
        budget -= waitRemaining_;
        waitRemaining_ = 0;
        executeNext(exec);
        ++executed;
        if (budget <= 0 && state_ == MacroState::Playing &&
            macro_.commands[index_].delayBeforeSec > 0)
            break;
    }
    return executed;
}

bool MacroPlayer::step(const Executor& exec) {
    if (macro_.commands.empty()) return false;
    if (state_ == MacroState::Finished || state_ == MacroState::Failed) reset();
    state_ = MacroState::Paused;  // stepping implies manual control
    const bool ok = executeNext(exec);
    if (state_ != MacroState::Finished && state_ != MacroState::Failed)
        state_ = MacroState::Paused;
    return ok;
}

double MacroPlayer::progress() const {
    if (macro_.commands.empty()) return 1.0;
    if (state_ == MacroState::Finished) return 1.0;
    return double(index_) / double(macro_.commands.size());
}

// ---- library -----------------------------------------------------------------
bool MacroLibrary::add(Macro macro) {
    if (macro.name.empty() || macros_.count(macro.name)) return false;
    macros_.emplace(macro.name, std::move(macro));
    return true;
}
bool MacroLibrary::remove(const std::string& name) { return macros_.erase(name) > 0; }
const Macro* MacroLibrary::find(const std::string& name) const {
    auto it = macros_.find(name);
    return it == macros_.end() ? nullptr : &it->second;
}
std::vector<std::string> MacroLibrary::names() const {
    std::vector<std::string> out;
    for (auto& [n, _] : macros_) out.push_back(n);
    return out;
}
std::string MacroLibrary::serializeAll() const {
    std::string out;
    for (auto& [_, m] : macros_) out += m.serialize();
    return out;
}
int MacroLibrary::parseAll(const std::string& text) {
    int loaded = 0;
    std::size_t pos = 0;
    while (true) {
        auto start = text.find("MACRO ", pos);
        if (start == std::string::npos) break;
        auto end = text.find("\nEND", start);
        const std::size_t chunkEnd = end == std::string::npos ? text.size() : end + 4;
        if (auto m = Macro::parse(text.substr(start, chunkEnd - start)))
            if (add(*m)) ++loaded;
        pos = chunkEnd;
    }
    return loaded;
}

}  // namespace lumen::show
