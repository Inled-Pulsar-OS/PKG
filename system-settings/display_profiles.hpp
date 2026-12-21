// Remembered display layouts and the rules for placing a newly connected monitor. Pure decision logic (no D-Bus,
// no toolkit) shared by the Settings panel and the pulsar-display-daemon, and covered by tests/test_display_logic.cpp.
//
// Mutter already restores the layout of a monitor set it has seen before (~/.config/monitors.xml), so the daemon
// only acts when mutter has nothing stored: it then applies the profile it saved earlier, or, for a monitor it has
// never seen, puts it to the right of the primary display.
#pragma once

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "display_layout.hpp"
#include "display_model.hpp"

namespace displaycfg {

struct ProfileMonitor {
    std::string id;  ///< DisplayMonitor::id()
    int width = 0;
    int height = 0;
    double refresh = 0;
    bool operator==(const ProfileMonitor& o) const {
        return id == o.id && width == o.width && height == o.height && std::abs(refresh - o.refresh) < 0.01;
    }
};

struct ProfileLogical {
    int x = 0;
    int y = 0;
    double scale = 1;
    unsigned transform = 0;
    bool primary = false;
    std::vector<ProfileMonitor> monitors;  ///< several: mirrored
    bool operator==(const ProfileLogical& o) const {
        return x == o.x && y == o.y && std::abs(scale - o.scale) < 0.001 && transform == o.transform &&
               primary == o.primary && monitors == o.monitors;
    }
};

struct Profile {
    std::vector<std::string> ids;  ///< sorted monitor identities this layout is for
    std::vector<ProfileLogical> logical;
    [[nodiscard]] bool mirror() const {
        for (const auto& l : logical) {
            if (l.monitors.size() > 1) return true;
        }
        return false;
    }
    /// Same layout, whatever the order of the logical monitors.
    [[nodiscard]] bool sameLayout(const Profile& o) const;
};

/// Sorted identities of the monitors that are currently turned on or connected (`onlyEnabled` = in a logical monitor).
[[nodiscard]] std::vector<std::string> monitorIds(const DisplayState& s, bool onlyEnabled = false);
/// The layout on screen now as ApplyMonitorsConfig input (current modes).
[[nodiscard]] std::vector<LogicalConfig> configFromState(const DisplayState& s);
/// What is on screen now, as a profile.
[[nodiscard]] Profile profileFromState(const DisplayState& s);
/// ApplyMonitorsConfig input for `p` on the monitors of `s`; nullopt when a monitor or mode is missing.
[[nodiscard]] std::optional<std::vector<LogicalConfig>> configFromProfile(const Profile& p, const DisplayState& s);
/// Stored profile for exactly this set of monitors.
[[nodiscard]] const Profile* findProfile(const std::vector<Profile>& profiles, const std::vector<std::string>& ids);
/// Replaces the profile for the same set of monitors, or adds it.
void upsertProfile(std::vector<Profile>& profiles, Profile p);

/// Monitor sets (identities) that have a stored configuration in mutter's monitors.xml.
[[nodiscard]] std::vector<std::vector<std::string>> monitorsXmlSets(const std::string& xml);

/// Identities in `current` that were not in `previous` and appear in no stored profile.
[[nodiscard]] std::vector<std::string> newMonitors(const std::vector<std::string>& previous,
                                                   const std::vector<std::string>& current,
                                                   const std::vector<Profile>& profiles);

/// Where a monitor of `size` goes among `others`: right of the primary (`primary` indexes `others`), top-aligned,
/// moved along the edge or to another side only as far as needed to avoid an overlap.
[[nodiscard]] displaylayout::Point placeNewMonitor(const std::vector<displaylayout::Rect>& others, size_t primary,
                                                   displaylayout::Size size);

enum class Action {
    Nothing,
    Remember,      ///< save the current layout as this set's profile
    ApplyProfile,  ///< apply the stored profile
    PlaceNew,      ///< put the new monitors to the right of the primary, apply and save
};

struct Decision {
    Action action = Action::Nothing;
    std::vector<std::string> fresh;  ///< PlaceNew: identities to place
};

/// What the daemon does for the current monitor set. `previous` is empty at start-up (nothing to compare with);
/// `mutterKnown` is monitorsXmlSets() of monitors.xml; `matchesProfile` says whether the layout on screen is
/// already the stored profile for this set.
[[nodiscard]] Decision decide(const std::optional<std::vector<std::string>>& previous, const std::vector<std::string>& current,
                              const std::vector<Profile>& profiles,
                              const std::vector<std::vector<std::string>>& mutterKnown, bool matchesProfile);

/// The layout of `s` with the monitors of `fresh` moved to the right of the primary, in connector order.
[[nodiscard]] std::vector<LogicalConfig> placeFresh(const DisplayState& s, const std::vector<std::string>& fresh);

// Storage ---------------------------------------------------------------------------------------------------

[[nodiscard]] std::string profilesToJson(const std::vector<Profile>& profiles);
[[nodiscard]] std::vector<Profile> profilesFromJson(const std::string& json);
/// $XDG_CONFIG_HOME/pulsar/display-profiles.json
[[nodiscard]] std::string profilesPath();
[[nodiscard]] std::vector<Profile> loadProfiles();
bool saveProfiles(const std::vector<Profile>& profiles);
/// Saves what is on screen as the profile of the current monitor set (the Settings panel after applying).
void rememberCurrent(const DisplayState& s);

}  // namespace displaycfg
