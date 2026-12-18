#pragma once
// LUMEN macros: record / play back sequences of console commands.
// Commands are plain data (verb + args); execution is via a caller callback,
// so macros never touch hardware directly. Pure C++20, no deps.
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::show {

struct Command {
    std::string verb;                    // e.g. "GO", "SET", "FADE"
    std::vector<std::string> args;       // e.g. {"cue=3"} or {"\"my cue\""} unquoted
    double delayBeforeSec = 0.0;         // wait before executing (playback)
    bool operator==(const Command& o) const {
        return verb == o.verb && args == o.args && delayBeforeSec == o.delayBeforeSec;
    }
    // '@1.500 GO cue=3 "label with spaces"'  (delay prefix optional)
    [[nodiscard]] std::string serialize() const;
    static std::optional<Command> parse(const std::string& line);
};

struct Macro {
    std::string name;
    std::vector<Command> commands;
    int repeatCount = 1;                 // 1 = once, -1 = loop forever
    [[nodiscard]] double totalDurationSec() const;
    [[nodiscard]] std::string serialize() const;   // header + one command/line
    static std::optional<Macro> parse(const std::string& text);
};

class MacroRecorder {
public:
    void start(std::string name, double nowSec);
    // Record a command issued at nowSec; delay = gap since previous command.
    bool record(Command cmd, double nowSec);
    [[nodiscard]] bool recording() const { return recording_; }
    [[nodiscard]] std::size_t recordedCount() const { return macro_.commands.size(); }
    std::optional<Macro> stop();         // nullopt if not recording
    void cancel();
private:
    bool recording_ = false;
    double lastSec_ = 0.0;
    Macro macro_;
};

enum class MacroState { Idle, Playing, Paused, Finished, Stopped, Failed };
enum class MacroErrorPolicy { StopOnError, ContinueOnError };

class MacroPlayer {
public:
    using Executor = std::function<bool(const Command&)>;
    void load(Macro macro) { macro_ = std::move(macro); reset(); }
    [[nodiscard]] const Macro& macro() const { return macro_; }
    [[nodiscard]] MacroState state() const { return state_; }
    void play(double speed = 1.0);
    void pause();
    void resume();
    void stop();
    void reset();
    void setErrorPolicy(MacroErrorPolicy p) { policy_ = p; }
    // Advance playback clock; executes every command whose time has come.
    // Returns number executed in this call.
    int advance(double dtSec, const Executor& exec);
    // Execute the next command immediately, ignoring its delay.
    bool step(const Executor& exec);
    [[nodiscard]] std::size_t nextIndex() const { return index_; }
    [[nodiscard]] int completedLoops() const { return loops_; }
    [[nodiscard]] double progress() const;  // 0..1 within current pass
private:
    bool executeNext(const Executor& exec);
    Macro macro_;
    MacroState state_ = MacroState::Idle;
    MacroErrorPolicy policy_ = MacroErrorPolicy::StopOnError;
    std::size_t index_ = 0;
    int loops_ = 0;
    double waitRemaining_ = 0.0;
    double speed_ = 1.0;
    bool waiting_ = false;
};

class MacroLibrary {
public:
    bool add(Macro macro);               // false on empty/duplicate name
    bool remove(const std::string& name);
    [[nodiscard]] const Macro* find(const std::string& name) const;
    [[nodiscard]] std::vector<std::string> names() const;
    [[nodiscard]] std::size_t size() const { return macros_.size(); }
    [[nodiscard]] std::string serializeAll() const;
    int parseAll(const std::string& text);  // returns macros loaded
private:
    std::map<std::string, Macro> macros_;
};

}  // namespace lumen::show
