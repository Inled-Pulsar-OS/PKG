// Sandbox checks: limits, no network, writes only in the scratch directory, timeouts, output caps, protocol pipe.
#include "../sandbox.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace finder;
static int failures = 0;
#define CHECK(c, msg)                                                       \
    do {                                                                    \
        if (!(c)) { std::printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } \
        else std::printf("ok:   %s\n", msg);                                \
    } while (0)

int main() {
    namespace fs = std::filesystem;
    char tmpl[] = "/tmp/files-sbx-XXXXXX";
    const std::string scratch = mkdtemp(tmpl);
    SandboxLimits l;
    l.scratchDir = scratch;
    l.timeoutMs = 5000;

    const SandboxCaps caps = probeSandbox();
    std::printf("caps: seccomp=%d landlock=%d netns=%d\n", caps.seccomp, caps.landlock, caps.netNamespace);
    CHECK(caps.seccomp, "seccomp filter installs");

    auto r = runSandboxed({"sh", "-c", "echo hello; echo oops >&2"}, l);
    CHECK(r.started && r.exitCode == 0 && r.out == "hello\n" && r.err == "oops\n", "stdout/stderr captured");

    r = runSandboxed({"cat"}, l, "from stdin");
    CHECK(r.out == "from stdin", "stdin delivered");

    // Network: python opens a TCP socket to a local listener that exists; it must fail.
    r = runSandboxed({"python3", "-I", "-c",
                      "import socket,sys\n"
                      "try:\n s=socket.socket(); print('SOCKET-OK')\n"
                      "except OSError as e: print('DENIED', e.errno)\n"}, l);
    CHECK(r.out.find("DENIED") == 0, "socket() is refused (no network, no D-Bus, no X)");

    // Writes: only in scratch.
    const std::string outside = "/tmp/files-sbx-outside-" + std::to_string(getpid());
    r = runSandboxed({"sh", "-c", "echo x > inside.txt; echo $?; echo x > " + outside + "; echo $?"}, l);
    CHECK(fs::exists(scratch + "/inside.txt"), "can write in the scratch directory");
    if (caps.landlock) CHECK(!fs::exists(outside), "can NOT write outside the scratch directory (landlock)");
    else std::printf("skip: landlock unavailable\n");
    std::remove(outside.c_str());

    // Timeout.
    SandboxLimits t = l;
    t.timeoutMs = 400;
    r = runSandboxed({"sleep", "30"}, t);
    CHECK(r.timedOut, "wall clock timeout kills the child");

    // Memory limit: allocating 600 MiB with a 128 MiB cap fails.
    SandboxLimits m = l;
    m.memoryMb = 128;
    r = runSandboxed({"python3", "-I", "-c", "b=bytearray(600*1024*1024)\nprint('ALLOCATED')"}, m);
    CHECK(r.out.find("ALLOCATED") == std::string::npos, "memory limit stops a big allocation");

    // CPU limit.
    SandboxLimits c = l;
    c.cpuSeconds = 1;
    c.timeoutMs = 8000;
    r = runSandboxed({"python3", "-I", "-c", "while True: pass"}, c);
    CHECK(!r.timedOut && r.signal != 0, "CPU limit ends a busy loop by signal");

    // Output cap.
    r = runSandboxed({"sh", "-c", "yes | head -c 5000000"}, l, {}, 100000);
    CHECK(r.outputTruncated && r.out.size() <= 100000, "output is capped");

    // Environment is clean.
    setenv("SECRET_TOKEN", "abc", 1);
    r = runSandboxed({"sh", "-c", "echo [$SECRET_TOKEN] $PULSAR_FILES_SCRATCH"}, l);
    CHECK(r.out == "[] " + scratch + "\n", "environment is scrubbed, scratch is announced");

    // Line protocol.
    SandboxedProcess p;
    std::string err, line;
    CHECK(p.start({"python3", "-I", "-u", "-c",
                   "import sys\nprint('{\"hello\":1}')\nfor l in sys.stdin: print('echo:'+l.strip())"}, l, &err), "helper starts");
    CHECK(p.readLine(&line, 3000) && line == "{\"hello\":1}", "helper hello line");
    p.writeLine("ping");
    CHECK(p.readLine(&line, 3000) && line == "echo:ping", "request/reply line");
    bool to = false;
    CHECK(!p.readLine(&line, 150, &to) && to, "read timeout is reported");
    p.stop();
    CHECK(!p.alive(), "helper stopped");

    fs::remove_all(scratch);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
