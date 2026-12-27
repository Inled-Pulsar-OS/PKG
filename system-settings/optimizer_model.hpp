// Pulsar OS Optimizer: parsing and formatting of the kernel's own numbers (/proc, /sys) and of the
// optimizer daemon's habit database. Pure functions, no UI and no I/O (except `readProcesses`), so the tests can
// feed them real files and captured samples.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace opt {

/// Aggregate "cpu" line of /proc/stat.
struct CpuSample {
    double idle = 0;
    double total = 0;
};
std::optional<CpuSample> parseCpuStat(const std::string& procStat);
/// Busy percentage (0..100) between two samples; 0 when no time has passed.
double cpuUsage(const CpuSample& prev, const CpuSample& now);

struct MemInfo {
    double totalKb = 0;
    double availKb = 0;
    [[nodiscard]] double usedKb() const { return totalKb > availKb ? totalKb - availKb : 0; }
    [[nodiscard]] double fraction() const { return totalKb > 0 ? usedKb() / totalKb : 0; }
};
MemInfo parseMeminfo(const std::string& text);

struct Zram {
    bool active = false;     ///< a zram device is in /proc/swaps
    double origMb = 0;       ///< uncompressed data held
    double comprMb = 0;      ///< what it takes in RAM
    double savedMb = 0;
    double diskMb = 0;       ///< size of the device
    double ratio = 1;        ///< orig / compressed
    std::string algorithm = "ZSTD";
    [[nodiscard]] double usedFraction() const { return diskMb > 0 ? origMb / diskMb : 0; }
};
/// `swaps` = /proc/swaps, `disksize` = zram0/disksize, `mmStat` = zram0/mm_stat, `algorithm` = zram0/comp_algorithm
/// (each may be empty when the file does not exist).
Zram parseZram(const std::string& swaps, const std::string& disksize, const std::string& mmStat, const std::string& algorithm);

/// Bar colour class: green below 60 %, orange to 80 %, red above (CPU and memory).
enum class Level { Normal, Warning, Critical };
Level usageLevel(double fraction);

/// Priority choices of the process list (index = what the optimizer stores as a pin).
enum Priority { Turbo = 0, High = 1, Normal = 2, Low = 3 };
int priorityFromNice(int nice);
const char* priorityName(int index);  ///< "Turbo", "High", "Normal", "Low"

struct Process {
    int pid = 0;
    std::string name;
    int nice = 0;
    double rssMb = 0;
    int priority = Normal;
    bool pinned = false;
    double focusMinutes = 0;
};

/// Fields of /proc/<pid>/stat that matter: `comm` may hold spaces and parentheses, so the text after the last ')'
/// is what gets split. Returns false for a line that is too short.
bool parseStat(const std::string& statLine, int& nice, double& rssPages);

struct Habit {
    std::string name;
    double score = 0;
    double focusSeconds = 0;
    int focusCount = 0;
};
struct HabitDb {
    std::vector<Habit> habits;               ///< as stored by the daemon
    std::map<std::string, int> overrides;    ///< manual pins: process name -> priority index
};
struct DbFile {
    double mtime = 0;
    std::string json;
};
/// Same merge the daemon does: habits from the first readable file, pins from every file (newest wins).
HabitDb mergeHabitDbs(const std::vector<DbFile>& files);
/// Profiles worth listing (pinned, scored >= 0.25 or focused more than 30 s): pinned first, then by score.
std::vector<Habit> rankedHabits(const HabitDb& db);

struct FocusStatus {
    bool active = false;
    int pid = 0;
    int ageSeconds = 0;
    enum Kind { Inactive, Active, Stale } kind = Inactive;
};
/// `reports` = contents of every /run/user/*/pulsaros-focused.json, `now` in epoch seconds.
FocusStatus focusStatus(const std::vector<std::string>& reports, double now);

/// "12.5m" / "1.5h".
std::string focusTime(double seconds);

/// Processes of this machine, sorted like the original window: pinned first, then non-normal, then by nice and RSS.
std::vector<Process> readProcesses(const HabitDb& db);
/// What the list shows when there is no filter: pinned and non-normal processes plus the ten biggest. With a
/// filter: name contains it (case-insensitive) or the pid equals it.
std::vector<Process> visibleProcesses(const std::vector<Process>& all, const std::string& filter);

/// Paths the optimizer daemon keeps the habit database in (daemon owns /var/lib, the user can only write home).
std::vector<std::string> habitPaths(const std::string& home);

}  // namespace opt
