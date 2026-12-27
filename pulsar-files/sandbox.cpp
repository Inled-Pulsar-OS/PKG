#include "sandbox.hpp"

#include <fcntl.h>
#include <linux/seccomp.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>

#if __has_include(<linux/filter.h>)
#include <linux/audit.h>
#include <linux/filter.h>
#define FILES_HAVE_SECCOMP 1
#endif
#if __has_include(<linux/landlock.h>)
#include <linux/landlock.h>
#define FILES_HAVE_LANDLOCK 1
#endif

namespace finder {

namespace {

using Clock = std::chrono::steady_clock;

int msLeft(Clock::time_point deadline) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
    return left < 0 ? 0 : static_cast<int>(std::min<long long>(left, 1 << 30));
}

// --- Filters applied in the child (only async-signal-safe calls from here on) -------------------------------

bool applySeccompNoSockets() {
#if defined(FILES_HAVE_SECCOMP) && (defined(__x86_64__) || defined(__aarch64__))
#if defined(__x86_64__)
    constexpr std::uint32_t kArch = AUDIT_ARCH_X86_64;
#else
    constexpr std::uint32_t kArch = AUDIT_ARCH_AARCH64;
#endif
    // Wrong architecture: kill. socket(): EACCES. Everything else: allow. socketpair/pipes stay (the helper's own
    // children talk through them); what is gone is any way to reach a network, D-Bus or X/Wayland socket.
    sock_filter prog[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, kArch, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, static_cast<std::uint32_t>(SYS_socket), 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EACCES & SECCOMP_RET_DATA)),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    sock_fprog fprog{static_cast<unsigned short>(sizeof(prog) / sizeof(prog[0])), prog};
    return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &fprog) == 0;
#else
    return false;
#endif
}

// Landlock: writes only under `dir` (and the harmless /dev nodes). Reads are not restricted: the child has to read
// the document and the system's libraries and data.
bool applyLandlock(const char* dir) {
#ifdef FILES_HAVE_LANDLOCK
    const long abi = syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 1) return false;
    std::uint64_t write = LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
                          LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                          LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                          LANDLOCK_ACCESS_FS_MAKE_SYM;
#ifdef LANDLOCK_ACCESS_FS_REFER
    if (abi >= 2) write |= LANDLOCK_ACCESS_FS_REFER;
#endif
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
    if (abi >= 3) write |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
    landlock_ruleset_attr attr{};
    attr.handled_access_fs = write;
    const int ruleset = static_cast<int>(syscall(SYS_landlock_create_ruleset, &attr, sizeof(attr), 0));
    if (ruleset < 0) return false;
    auto allow = [&](const char* path, std::uint64_t access) {
        const int fd = open(path, O_PATH | O_CLOEXEC);
        if (fd < 0) return;
        landlock_path_beneath_attr rule{};
        rule.allowed_access = access & write;
        rule.parent_fd = fd;
        syscall(SYS_landlock_add_rule, ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
        close(fd);
    };
    if (dir && *dir) allow(dir, write);
    allow("/dev/null", LANDLOCK_ACCESS_FS_WRITE_FILE);
    const bool ok = syscall(SYS_landlock_restrict_self, ruleset, 0) == 0;
    close(ruleset);
    return ok;
#else
    (void)dir;
    return false;
#endif
}

struct Prepared {
    std::vector<std::string> argvStore, envStore;
    std::vector<char*> argv, envp;
    std::string exe, scratch;
    std::string uidMap, gidMap;
    SandboxLimits limits;
    bool pdeathsig = true;  // see SandboxedProcess::start: not for long-lived helpers
};

std::string findExecutable(const std::string& name) {
    if (name.find('/') != std::string::npos) return name;
    const char* path = std::getenv("PATH");
    std::string p = path ? path : "/usr/local/bin:/usr/bin:/bin";
    std::size_t at = 0;
    while (at <= p.size()) {
        auto end = p.find(':', at);
        if (end == std::string::npos) end = p.size();
        const std::string candidate = p.substr(at, end - at) + "/" + name;
        if (access(candidate.c_str(), X_OK) == 0) return candidate;
        at = end + 1;
    }
    return name;
}

Prepared prepare(const std::vector<std::string>& argv, const SandboxLimits& limits) {
    Prepared p;
    p.limits = limits;
    p.argvStore = argv;
    for (auto& a : p.argvStore) p.argv.push_back(a.data());
    p.argv.push_back(nullptr);
    p.exe = findExecutable(argv.empty() ? std::string() : argv[0]);
    p.scratch = limits.scratchDir;
    const char* lang = std::getenv("LANG");
    p.envStore = {"PATH=/usr/local/bin:/usr/bin:/bin", std::string("LANG=") + (lang ? lang : "C.UTF-8"), "OMP_THREAD_LIMIT=1",
                  "LC_ALL=" + std::string(lang ? lang : "C.UTF-8")};
    p.envStore.push_back("HOME=" + (p.scratch.empty() ? std::string("/nonexistent") : p.scratch));
    if (!p.scratch.empty()) p.envStore.push_back("PULSAR_FILES_SCRATCH=" + p.scratch);
    for (const auto& [k, v] : limits.env) p.envStore.push_back(k + "=" + v);
    for (auto& e : p.envStore) p.envp.push_back(e.data());
    p.envp.push_back(nullptr);
    p.uidMap = std::to_string(getuid()) + " " + std::to_string(getuid()) + " 1\n";
    p.gidMap = std::to_string(getgid()) + " " + std::to_string(getgid()) + " 1\n";
    return p;
}

void writeFile(const char* path, const std::string& text) {
    const int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    const ssize_t n = write(fd, text.data(), text.size());
    (void)n;
    close(fd);
}

// Runs in the forked child, before exec. Exits with 127 when it can't exec.
[[noreturn]] void childMain(const Prepared& p, int in, int out, int err) {
    setpgid(0, 0);
    if (p.pdeathsig) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() == 1) _exit(127);
    }
    dup2(in, 0);
    dup2(out, 1);
    dup2(err, 2);
    for (int fd = 3; fd < 256; ++fd) close(fd);

    auto lim = [](int what, rlim_t v) {
        const rlimit r{v, v};
        setrlimit(what, &r);
    };
    if (p.limits.memoryMb > 0) lim(RLIMIT_AS, static_cast<rlim_t>(p.limits.memoryMb) << 20);
    if (p.limits.cpuSeconds > 0) lim(RLIMIT_CPU, static_cast<rlim_t>(p.limits.cpuSeconds));
    lim(RLIMIT_FSIZE, static_cast<rlim_t>(std::max<long>(1, p.limits.fileMb)) << 20);
    lim(RLIMIT_NOFILE, 64);
    lim(RLIMIT_CORE, 0);

    if (!p.scratch.empty() && !p.limits.keepCurrentDir) {
        if (chdir(p.scratch.c_str()) != 0) _exit(126);
    } else if (!p.limits.keepCurrentDir) {
        if (chdir("/") != 0) _exit(126);
    }
    // A new user + network namespace: no interfaces at all. Best effort (some kernels forbid it): the seccomp filter
    // below is what is always applied.
    if (unshare(CLONE_NEWUSER | CLONE_NEWNET) == 0) {
        writeFile("/proc/self/setgroups", "deny");
        writeFile("/proc/self/uid_map", p.uidMap);
        writeFile("/proc/self/gid_map", p.gidMap);
    }
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    applyLandlock(p.scratch.c_str());
    if (!applySeccompNoSockets()) {
        // Without the filter a helper could open sockets; refuse to run it on a kernel that can't filter.
        // (x86_64 and aarch64 are the supported architectures.)
        _exit(125);
    }
    execve(p.exe.c_str(), p.argv.data(), p.envp.data());
    _exit(127);
}

struct Spawned {
    pid_t pid = -1;
    int in = -1, out = -1, err = -1;
};

Spawned spawn(const Prepared& p) {
    int inP[2], outP[2], errP[2];
    if (pipe2(inP, O_CLOEXEC) != 0) return {};
    if (pipe2(outP, O_CLOEXEC) != 0) { close(inP[0]); close(inP[1]); return {}; }
    if (pipe2(errP, O_CLOEXEC) != 0) { close(inP[0]); close(inP[1]); close(outP[0]); close(outP[1]); return {}; }
    const pid_t pid = fork();
    if (pid < 0) {
        for (int fd : {inP[0], inP[1], outP[0], outP[1], errP[0], errP[1]}) close(fd);
        return {};
    }
    if (pid == 0) childMain(p, inP[0], outP[1], errP[1]);
    close(inP[0]);
    close(outP[1]);
    close(errP[1]);
    Spawned s;
    s.pid = pid;
    s.in = inP[1];
    s.out = outP[0];
    s.err = errP[0];
    for (int fd : {s.out, s.err}) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    signal(SIGPIPE, SIG_IGN);
    return s;
}

void killGroup(pid_t pid) {
    if (pid > 0) {
        kill(-pid, SIGKILL);
        kill(pid, SIGKILL);
    }
}

void appendCapped(std::string& dst, const char* data, std::size_t n, std::size_t cap, bool keepTail) {
    dst.append(data, n);
    if (dst.size() > cap) {
        if (keepTail) dst.erase(0, dst.size() - cap);
        else dst.resize(cap);
    }
}

}  // namespace

SandboxCaps probeSandbox() {
    SandboxCaps caps;
    SandboxLimits l;
    l.timeoutMs = 4000;
    l.memoryMb = 512;
    const RunResult ok = runSandboxed({"true"}, l);
    caps.seccomp = ok.started && ok.exitCode == 0;  // the child exits 125 when it can't install the filter
    RunResult ns = runSandboxed({"readlink", "/proc/self/ns/net"}, l);
    char self[64] = {};
    const ssize_t n = readlink("/proc/self/ns/net", self, sizeof(self) - 1);
    const std::string mine = n > 0 ? std::string(self, static_cast<std::size_t>(n)) : std::string();
    while (!ns.out.empty() && ns.out.back() == '\n') ns.out.pop_back();
    caps.netNamespace = !mine.empty() && !ns.out.empty() && ns.out != mine;
#ifdef FILES_HAVE_LANDLOCK
    caps.landlock = syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION) >= 1;
#endif
    return caps;
}

RunResult runSandboxed(const std::vector<std::string>& argv, const SandboxLimits& limits, const std::string& input,
                       std::size_t maxOut) {
    RunResult res;
    if (argv.empty()) return res;
    const Prepared prep = prepare(argv, limits);
    Spawned s = spawn(prep);
    if (s.pid < 0) return res;
    res.started = true;
    const auto deadline = Clock::now() + std::chrono::milliseconds(std::max(100, limits.timeoutMs));

    std::size_t written = 0;
    if (input.empty()) {
        close(s.in);
        s.in = -1;
    } else {
        fcntl(s.in, F_SETFL, fcntl(s.in, F_GETFL) | O_NONBLOCK);
    }
    bool outOpen = true, errOpen = true;
    char buf[65536];
    while (outOpen || errOpen) {
        pollfd fds[3];
        int n = 0, iOut = -1, iErr = -1, iIn = -1;
        if (outOpen) { fds[n] = {s.out, POLLIN, 0}; iOut = n++; }
        if (errOpen) { fds[n] = {s.err, POLLIN, 0}; iErr = n++; }
        if (s.in >= 0) { fds[n] = {s.in, POLLOUT, 0}; iIn = n++; }
        const int left = msLeft(deadline);
        if (left == 0) { res.timedOut = true; killGroup(s.pid); break; }
        const int pr = poll(fds, static_cast<nfds_t>(n), left);
        if (pr < 0 && errno == EINTR) continue;
        if (pr == 0) { res.timedOut = true; killGroup(s.pid); break; }
        if (iIn >= 0 && (fds[iIn].revents & (POLLOUT | POLLERR | POLLHUP))) {
            const ssize_t w = write(s.in, input.data() + written, input.size() - written);
            if (w > 0) written += static_cast<std::size_t>(w);
            if (w < 0 && errno != EAGAIN) written = input.size();
            if (written >= input.size()) { close(s.in); s.in = -1; }
        }
        auto drain = [&](int idx, int fd, bool& open, std::string& dst, std::size_t cap, bool tail) {
            if (idx < 0 || !(fds[idx].revents & (POLLIN | POLLHUP | POLLERR))) return;
            const ssize_t r = read(fd, buf, sizeof(buf));
            if (r > 0) {
                const bool wasFull = dst.size() >= cap;
                appendCapped(dst, buf, static_cast<std::size_t>(r), cap, tail);
                if (!tail && (wasFull || dst.size() >= cap)) res.outputTruncated = true;
            } else if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) {
                open = false;
            }
        };
        drain(iOut, s.out, outOpen, res.out, maxOut, false);
        drain(iErr, s.err, errOpen, res.err, 64 * 1024, true);
        if (res.outputTruncated) { killGroup(s.pid); break; }
    }
    if (s.in >= 0) close(s.in);
    close(s.out);
    close(s.err);
    int status = 0;
    if (res.timedOut || res.outputTruncated) killGroup(s.pid);
    waitpid(s.pid, &status, 0);
    killGroup(s.pid);  // leftovers of the group
    if (WIFEXITED(status)) res.exitCode = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res.signal = WTERMSIG(status);
    return res;
}

// --- SandboxedProcess --------------------------------------------------------------------------------------

SandboxedProcess::~SandboxedProcess() { stop(200); }

bool SandboxedProcess::start(const std::vector<std::string>& argv, const SandboxLimits& limits, std::string* error) {
    stop(0);
    if (argv.empty()) { if (error) *error = "no program"; return false; }
    // No PDEATHSIG here: Linux ties it to the *thread* that forked, and sessions are started from worker threads that
    // end right after. A helper leaves when its stdin closes (Files exits, crashes, or stops the session).
    Prepared prep = prepare(argv, limits);
    prep.pdeathsig = false;
    Spawned s = spawn(prep);
    if (s.pid < 0) { if (error) *error = "can't start the helper"; return false; }
    m_pid = s.pid;
    m_in = s.in;
    m_out = s.out;
    m_errFd = s.err;
    m_buf.clear();
    m_err.clear();
    return true;
}

bool SandboxedProcess::writeLine(const std::string& line) {
    if (m_in < 0) return false;
    std::string data = line + "\n";
    std::size_t off = 0;
    while (off < data.size()) {
        const ssize_t w = write(m_in, data.data() + off, data.size() - off);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        off += static_cast<std::size_t>(w);
    }
    return true;
}

bool SandboxedProcess::readLine(std::string* line, int timeoutMs, bool* timedOut, std::size_t maxLine) {
    if (timedOut) *timedOut = false;
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        if (auto nl = m_buf.find('\n'); nl != std::string::npos) {
            *line = m_buf.substr(0, nl);
            m_buf.erase(0, nl + 1);
            return true;
        }
        if (m_buf.size() > maxLine || m_out < 0) return false;
        pollfd fds[2] = {{m_out, POLLIN, 0}, {m_errFd, POLLIN, 0}};
        const int left = msLeft(deadline);
        if (left == 0) { if (timedOut) *timedOut = true; return false; }
        const int pr = poll(fds, m_errFd >= 0 ? 2 : 1, left);
        if (pr < 0 && errno == EINTR) continue;
        if (pr == 0) { if (timedOut) *timedOut = true; return false; }
        char buf[65536];
        if (m_errFd >= 0 && (fds[1].revents & POLLIN)) {
            const ssize_t r = read(m_errFd, buf, sizeof(buf));
            if (r > 0) appendCapped(m_err, buf, static_cast<std::size_t>(r), 64 * 1024, true);
            else if (r == 0) { close(m_errFd); m_errFd = -1; }
        }
        if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            const ssize_t r = read(m_out, buf, sizeof(buf));
            if (r > 0) m_buf.append(buf, static_cast<std::size_t>(r));
            else if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) {
                if (m_buf.find('\n') == std::string::npos) return false;
            }
        }
    }
}

void SandboxedProcess::stop(int graceMs) {
    if (m_pid <= 0) return;
    if (m_in >= 0) { close(m_in); m_in = -1; }
    int status = 0;
    const auto deadline = Clock::now() + std::chrono::milliseconds(std::max(0, graceMs));
    bool reaped = false;
    while (Clock::now() < deadline) {
        if (waitpid(m_pid, &status, WNOHANG) == m_pid) { reaped = true; break; }
        usleep(5000);
    }
    killGroup(m_pid);
    if (!reaped) waitpid(m_pid, &status, 0);
    if (m_out >= 0) close(m_out);
    if (m_errFd >= 0) close(m_errFd);
    m_out = m_errFd = -1;
    m_pid = -1;
}

}  // namespace finder
