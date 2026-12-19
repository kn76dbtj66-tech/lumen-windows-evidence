#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::auddata {

enum class SampleFormat {
    pcm_s16,
    pcm_s24,
    pcm_s32,
    float_32
};

// Data only: no audio device is opened, nothing is recorded
// or played, no output path exists. Depth (S21.91): locked
// profiles/presets/captures refuse edit/remove/move/rename/
// batch (except explicit unlock)/import-replace; favorite
// filters/sorts; note is the operator annotation; tags drive
// search/batch/AI.
struct AudioDeviceProfile {
    std::string id;
    std::string name;
    std::string device_id;
    std::uint32_t sample_rate_hz{48000};
    std::uint16_t channels{2};
    std::uint32_t buffer_frames{512};
    SampleFormat sample_format{SampleFormat::pcm_s16};
    std::vector<std::string> tags;
    std::string note;
    bool locked{};
    bool favorite{};

    bool operator==(const AudioDeviceProfile&) const = default;
};

struct ProfilePreset {
    std::string id;
    std::string name;
    AudioDeviceProfile profile;
    bool locked{};
    bool favorite{};
    std::string note{};

    bool operator==(const ProfilePreset&) const = default;
};

struct CaptureEntry {
    std::string id;
    std::string title;
    std::string profile_id;
    std::uint64_t duration_ms{0};
    std::string notes;
    std::vector<std::string> tags;
    bool locked{};
    bool favorite{};

    bool operator==(const CaptureEntry&) const = default;
};

// Values 0..3 are the original C ABI sort indices; depth
// sorts are appended, never renumbered.
enum class CaptureSort {
    id,
    title,
    duration_ms,
    profile_id,
    registry,
    favorite
};

struct CaptureQuery {
    std::string text;
    std::optional<std::string> profile_id;
    std::optional<std::uint64_t> min_duration_ms;
    std::optional<std::uint64_t> max_duration_ms;
    std::vector<std::string> required_tags;
    CaptureSort sort_by{CaptureSort::id};
    bool descending{false};
    std::vector<std::string> tags_any;
    bool favorites_only{};
    bool locked_only{};
};

struct ProfileFilter {
    std::string text;
    std::optional<std::string> tag;
    std::optional<std::uint32_t> min_rate_hz;
    std::optional<std::uint32_t> max_rate_hz;
    std::optional<std::uint16_t> min_channels;
    std::vector<std::string> tags_any;
    bool favorites_only{};
    bool locked_only{};
};

enum class ProfileSort {
    id, name, rate, channels, buffer, registry, favorite
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked,
                          RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct AudStats { std::size_t profiles{}; std::size_t presets{};
    std::size_t captures{}; std::size_t locked{};
    std::size_t favorites{}; std::size_t issue_count{};
    std::vector<std::string> diagnostics; };

bool validate_profile(const AudioDeviceProfile& profile,
                     std::string* error = nullptr);

// AP1 fields are tab-separated; string fields use uppercase percent escapes.
std::string encode_profile(const AudioDeviceProfile& profile);
std::optional<AudioDeviceProfile> decode_profile(
    std::string_view encoded,
    std::string* error = nullptr);

class AudioDeviceProfileRegistry {
public:
    bool add(AudioDeviceProfile profile, std::string* error = nullptr);
    bool update(AudioDeviceProfile profile, std::string* error = nullptr);
    bool erase(std::string_view id, std::string* error = nullptr);

    const AudioDeviceProfile* find(std::string_view id) const;
    std::vector<AudioDeviceProfile> all() const;
    std::size_t size() const noexcept { return profiles_.size(); }

private:
    friend class Library;
    AudioDeviceProfile* find_mutable(std::string_view id);
    std::map<std::string, AudioDeviceProfile, std::less<>> profiles_;
};

class Library {
public:
    bool add_profile(AudioDeviceProfile profile,
                     std::string* error = nullptr);
    bool update_profile(AudioDeviceProfile profile,
                        std::string* error = nullptr);
    bool remove_profile(std::string_view id, std::string* error = nullptr);

    const AudioDeviceProfileRegistry& profiles() const;
    bool add_preset(ProfilePreset preset, std::string* error = nullptr);
    bool update_preset(ProfilePreset preset, std::string* error = nullptr);
    bool remove_preset(std::string_view id, std::string* error = nullptr);
    const ProfilePreset* find_preset(std::string_view id) const;
    std::vector<ProfilePreset> presets() const;

    bool apply_preset(std::string_view preset_id,
                      std::string profile_id,
                      std::string profile_name,
                      std::string device_id,
                      std::string* error = nullptr);

    bool add_capture(CaptureEntry capture, std::string* error = nullptr);
    bool update_capture(CaptureEntry capture, std::string* error = nullptr);
    bool remove_capture(std::string_view id, std::string* error = nullptr);
    const CaptureEntry* find_capture(std::string_view id) const;
    std::vector<CaptureEntry> captures() const;
    std::vector<CaptureEntry> search(const CaptureQuery& query) const;

    // Depth operations (locked-safe; explicit unlock reaches locked).
    std::vector<AudioDeviceProfile> profile_list() const;
    std::vector<std::string> registry_order() const;
    std::vector<std::string> preset_order() const;
    std::vector<std::string> capture_order() const;
    std::vector<AudioDeviceProfile> search_profiles(
        const ProfileFilter& filter = {},
        ProfileSort sort_by = ProfileSort::registry,
        bool descending = false) const;
    bool set_locked(std::string_view id, bool value,
                    std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value,
                      std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note,
                  std::string* error = nullptr);
    bool set_tags(std::string_view id, std::vector<std::string> tags,
                  std::string* error = nullptr);
    bool move_profile(std::string_view id, std::size_t new_index,
                      std::string* error = nullptr);
    bool rename_profile(std::string_view id, std::string new_id,
                        std::string* error = nullptr);
    bool duplicate_profile(std::string_view id, std::string new_id,
                           std::string* error = nullptr);
    bool set_preset_locked(std::string_view id, bool value,
                           std::string* error = nullptr);
    bool set_preset_favorite(std::string_view id, bool value,
                             std::string* error = nullptr);
    bool set_preset_note(std::string_view id, std::string note,
                         std::string* error = nullptr);
    bool move_preset(std::string_view id, std::size_t new_index,
                     std::string* error = nullptr);
    bool rename_preset(std::string_view id, std::string new_name,
                       std::string* error = nullptr);
    bool duplicate_preset(std::string_view id, std::string new_id,
                          std::string* error = nullptr);
    // User template = profile preset captured from a profile.
    bool add_preset_from_profile(std::string preset_id, std::string name,
                                 std::string_view profile_id,
                                 std::string* error = nullptr);
    bool set_capture_locked(std::string_view id, bool value,
                            std::string* error = nullptr);
    bool set_capture_favorite(std::string_view id, bool value,
                              std::string* error = nullptr);
    bool move_capture(std::string_view id, std::size_t new_index,
                      std::string* error = nullptr);
    bool rename_capture(std::string_view id, std::string new_id,
                        std::string* error = nullptr);
    bool duplicate_capture(std::string_view id, std::string new_id,
                           std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|
    //     shift-buffer-frames|set-buffer-frames (value_int)
    // Delete still refuses profiles used by a capture (skipped).
    BatchResult batch_profiles(const std::vector<std::string>& ids,
                               std::string_view op,
                               std::string_view value_text,
                               int value_int,
                               std::string* error = nullptr);
    AudStats stats() const;
    std::size_t favorite_tag_hits(
        const std::vector<std::string>& tags) const;
    std::optional<std::string> report(
        int format, std::string* error = nullptr) const;
    // Library codec v2 (meta+order+safety row
    // noAudioDevice/txOff true); v1 export_text/import_text
    // below still decode (meta defaults).
    std::string export_catalog() const;
    bool import_catalog(std::string_view text,
                        std::string* error = nullptr);
    bool import_policy(std::string_view text, ImportPolicy policy,
                       ImportResult* result = nullptr,
                       std::string* error = nullptr);

    std::string export_text() const;
    static std::optional<Library> import_text(
        std::string_view text,
        std::string* error = nullptr);

private:
    AudioDeviceProfileRegistry profiles_;
    std::map<std::string, ProfilePreset, std::less<>> presets_;
    std::map<std::string, CaptureEntry, std::less<>> captures_;
    std::vector<std::string> order_;
    std::vector<std::string> preset_order_;
    std::vector<std::string> capture_order_;
};

// AI hooks: deterministic device-profile proposal from a
// purpose keyword (live/studio/broadcast/podcast/rehearsal/
// measurement/custom), scored purpose recognition +
// favorite-tag overlap + free rate/channels slot fit;
// teach-rejected signatures excluded, variant shifts buffer
// one step. Apply = validated undoable insert at the bridge;
// registry data only, no audio device opened, nothing
// recorded or played, output blocked, TX OFF.
struct ProfileRequest { std::string purpose;
    std::vector<std::string> tags; bool favorite{}; };
struct ProfileProposal { bool valid{}; AudioDeviceProfile profile;
    int score{}; std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string profile_signature(const AudioDeviceProfile& profile);
ProfileProposal propose_profile(const Library& library,
                                const ProfileRequest& request,
                                const TeachFeedback& teach = {});
std::string preview_profile(const Library& library,
                            const AudioDeviceProfile& profile);

}  // namespace lumen::auddata
