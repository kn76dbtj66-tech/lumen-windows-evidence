#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::kioskpi {

enum class ExitPolicy { blocked, require_code, allowed };

struct DisplayProfile {
    std::string id;
    std::string name;
    std::string description;
    int width{1280};
    int height{720};
    int refresh_hz{60};
    int rotation{0};
    int scale_percent{100};
    bool fullscreen{true};
    bool lock_on_start{false};
    ExitPolicy exit_policy{ExitPolicy::blocked};
    std::string unlock_code;
    std::string exit_code;
    std::uint64_t watchdog_timeout_ms{5000};
    unsigned max_recoveries{2};
    std::vector<std::string> tags;
};

enum class Preset { visitor, ticketing, information };
enum class ImportMode { merge, replace };
enum class SessionState { stopped, running, locked, recovering, failed };
enum class WatchdogResult {
    inactive,
    healthy,
    recovery_required,
    failed,
    clock_regression
};
enum class SortBy { id, name, width };

struct SearchOptions {
    std::string query;
    // By default, searches match either the profile ID or name.
    bool search_id{true};
    bool search_name{true};
    bool fullscreen_only{false};
    std::optional<int> min_width;
    std::optional<int> max_width;
    SortBy sort_by{SortBy::id};
    bool descending{false};
};

class KioskPi {
public:
    bool add_profile(DisplayProfile profile, bool replace = false);
    bool add_preset(Preset preset, bool replace = false);
    bool remove_profile(std::string_view id);

    const DisplayProfile* find_profile(std::string_view id) const;
    std::vector<DisplayProfile> search_profiles(
        const SearchOptions& options = {}) const;

    std::string export_profiles() const;
    bool import_profiles(std::string_view json,
                         ImportMode mode = ImportMode::merge);
    static std::string encode_profile(const DisplayProfile& profile);
    static std::optional<DisplayProfile> decode_profile(
        std::string_view json);
    static DisplayProfile make_preset(Preset preset);
    static bool valid_profile(const DisplayProfile& profile);

    bool start(std::string_view profile_id, std::uint64_t now_ms);
    bool stop();
    bool lock();
    bool unlock(std::string_view code);
    bool request_exit(std::string_view code = {});
    bool heartbeat(std::uint64_t now_ms);
    WatchdogResult watchdog_check(std::uint64_t now_ms);
    bool recover(std::uint64_t now_ms);

    SessionState state() const noexcept { return state_; }
    std::string_view active_profile_id() const noexcept;
    std::uint64_t last_heartbeat_ms() const noexcept {
        return last_heartbeat_ms_;
    }
    unsigned recovery_count() const noexcept { return recovery_count_; }
    std::size_t profile_count() const noexcept { return profiles_.size(); }

private:
    std::map<std::string, DisplayProfile, std::less<>> profiles_;
    std::optional<std::string> active_profile_;
    SessionState state_{SessionState::stopped};
    SessionState resume_state_{SessionState::running};
    std::uint64_t last_heartbeat_ms_{0};
    unsigned recovery_count_{0};
};

}  // namespace lumen::kioskpi
