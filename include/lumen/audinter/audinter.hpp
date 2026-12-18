#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::audinter {

struct Profile {
    std::string name = "Default";
    std::int32_t thresholdMilliDb = -18000;
    std::uint32_t attackMs = 10;
    std::uint32_t releaseMs = 100;
    std::uint32_t holdMs = 0;
};

struct InputSpec {
    std::string id;
    std::string name;
    std::uint32_t channels = 1;
    std::uint32_t sampleRate = 48000;
    bool available = true;
};

struct AnalysisReading {
    std::int32_t peakMilliDb = -120000;
    std::int32_t rmsMilliDb = -120000;
    std::uint64_t clippedSamples = 0;
};

struct InputView {
    std::string id;
    std::string name;
    std::uint32_t channels = 0;
    std::uint32_t sampleRate = 0;
    bool available = false;
    bool enabled = false;
    bool muted = false;
    bool capturing = false;
    bool selected = false;
    Profile profile;
    AnalysisReading reading;
};

struct InputFilter {
    std::string text;
    bool enabledOnly = false;
    bool availableOnly = false;
    bool capturingOnly = false;
};

struct AccessibilityNode {
    std::string id;
    std::string label;
    std::string role = "audio input";
    std::string state;
    std::vector<std::string> actions;
};

struct AccessibilityAnnouncement {
    std::string targetId;
    std::string message;
};

class Registry {
public:
    // This registry models simulated inputs only; it opens no audio devices.
    bool addSimulatedInput(const InputSpec& spec);
    bool removeInput(const std::string& id);
    bool setSimulatedAvailability(const std::string& id, bool available);

    std::optional<InputView> get(const std::string& id) const;
    std::vector<InputView> all() const;
    std::vector<InputView> search(const InputFilter& filter) const;

    bool selectMany(const std::vector<std::string>& ids, bool selected);
    std::vector<std::string> selectedIds() const;

    bool setEnabledMany(const std::vector<std::string>& ids, bool enabled);
    bool setMutedMany(const std::vector<std::string>& ids, bool muted);
    bool setCapturingMany(const std::vector<std::string>& ids, bool capturing);
    bool applyProfileMany(const std::vector<std::string>& ids,
                          const Profile& profile);
    bool setSimulatedAnalysis(const std::string& id,
                             const AnalysisReading& reading);

    std::vector<AccessibilityNode> accessibilitySnapshot() const;
    bool performAccessibleAction(const std::string& id,
                                 const std::string& action);
    std::vector<AccessibilityAnnouncement> takeAnnouncements();

private:
    struct Entry {
        InputSpec spec;
        bool enabled = true;
        bool muted = false;
        bool capturing = false;
        bool selected = false;
        Profile profile;
        AnalysisReading reading;
    };

    std::map<std::string, Entry> entries_;
    std::vector<AccessibilityAnnouncement> announcements_;

    bool containsAll(const std::vector<std::string>& ids) const;
    static InputView makeView(const Entry& entry);
    void announce(const std::string& id, const std::string& message);
};

std::string encodeProfile(const Profile& profile);
bool decodeProfile(const std::string& encoded, Profile& profile);

} // namespace lumen::audinter
