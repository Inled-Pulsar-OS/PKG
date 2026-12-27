// Running a backend command as root from Settings. Polkit does the asking (pkexec), the same way the old stand-alone
// apps did; when Settings itself runs as root (the isolated test sessions use `unshare -r`) the command runs directly.
#pragma once

#include <unistd.h>

#include <cstdlib>
#include <string>
#include <vector>

namespace ss {

/// `argv` prefixed with pkexec unless we already are root.
inline std::vector<std::string> asRoot(std::vector<std::string> argv) {
    if (geteuid() != 0) argv.insert(argv.begin(), "pkexec");
    return argv;
}

/// Path of a backend tool, overridable by an environment variable (tests and screenshot runs point it at fixtures).
inline std::string tool(const char* envName, const char* fallback) {
    const char* v = std::getenv(envName);
    return v && *v ? v : fallback;
}

}  // namespace ss
