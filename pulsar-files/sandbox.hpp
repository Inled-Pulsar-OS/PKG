#pragma once

// Runs untrusted parsers (PDF, images, OCR, third-party helpers) in a restricted child process. See
// docs/files-plugins.md section 5 for the contract; this is the implementation of it.
//
// What the child gets, in order: its own process group and PDEATHSIG, resource limits, a scratch directory as the
// only place it may write (Landlock, where the kernel has it), no network (a new network namespace where unprivileged
// user namespaces are allowed, and always a seccomp filter that refuses socket()), no_new_privs, a clean environment.

#include <sys/types.h>

#include <cstdint>
#include <string>
#include <vector>

namespace finder {

struct SandboxLimits {
    int timeoutMs = 15000;      ///< wall clock for the whole run (or for each request of a SandboxedProcess)
    long memoryMb = 1024;       ///< RLIMIT_AS
    int cpuSeconds = 20;        ///< RLIMIT_CPU
    long fileMb = 256;          ///< RLIMIT_FSIZE: the biggest file the child may write
    std::string scratchDir;     ///< working directory and the only writable place; "" = no writes at all
    std::vector<std::pair<std::string, std::string>> env;  ///< extra variables (PATH/LANG are always set)
    bool keepCurrentDir = false;
};

/// What the host managed to apply (reported by tests and `--list-plugins`).
struct SandboxCaps {
    bool seccomp = false;
    bool landlock = false;
    bool netNamespace = false;
};
SandboxCaps probeSandbox();

struct RunResult {
    bool started = false;
    int exitCode = -1;        ///< -1 when it died from a signal
    int signal = 0;
    bool timedOut = false;
    bool outputTruncated = false;
    std::string out;
    std::string err;          ///< last 64 KiB of stderr
};

/// Runs argv[0] (searched in PATH) with `input` on its stdin, collecting stdout (at most `maxOut` bytes).
RunResult runSandboxed(const std::vector<std::string>& argv, const SandboxLimits& limits, const std::string& input = {},
                       std::size_t maxOut = 64u << 20);

/// A long-lived helper speaking line-delimited JSON (the helper protocol). Not thread safe: use one thread at a
/// time (the document session serialises calls).
class SandboxedProcess {
public:
    SandboxedProcess() = default;
    ~SandboxedProcess();
    SandboxedProcess(const SandboxedProcess&) = delete;
    SandboxedProcess& operator=(const SandboxedProcess&) = delete;

    bool start(const std::vector<std::string>& argv, const SandboxLimits& limits, std::string* error);
    /// Writes `line` + "\n".
    bool writeLine(const std::string& line);
    /// Reads one line (without the newline), waiting at most `timeoutMs`. False on timeout, EOF, or a line over
    /// `maxLine` bytes; `timedOut` tells the first apart.
    bool readLine(std::string* line, int timeoutMs, bool* timedOut = nullptr, std::size_t maxLine = 1u << 20);
    bool alive() const { return m_pid > 0; }
    /// Asks the helper to leave (closes stdin), waits `graceMs`, then SIGKILLs the group.
    void stop(int graceMs = 2000);
    const std::string& stderrText() const { return m_err; }

private:
    pid_t m_pid = -1;
    int m_in = -1, m_out = -1, m_errFd = -1;
    std::string m_buf, m_err;
};

}  // namespace finder
