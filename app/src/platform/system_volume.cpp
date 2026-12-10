#include "system_volume.h"

#include <atomic>
#include <cstdlib>
#include <string>
#include <thread>

#if !USE_DESKTOP
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace platform::volume {
namespace {

std::atomic<int> reported{-1};
std::atomic<bool> busy{false};

#if !USE_DESKTOP
// Run a program (no shell) and capture its stdout.
bool run(const char* const argv[], std::string* out) {
    int fds[2];
    if (pipe(fds) != 0) return false;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&fa, fds[0]);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, argv[0], &fa, nullptr, const_cast<char* const*>(argv), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fds[1]);
    if (rc != 0) {
        close(fds[0]);
        return false;
    }
    char buf[256];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof buf)) > 0)
        if (out) out->append(buf, size_t(n));
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif

}  // namespace

void step(int percent) {
#if USE_DESKTOP
    (void)percent;
#else
    if (busy.exchange(true)) return;  // one change at a time; extra presses are dropped
    std::thread([percent] {
        const std::string amount = std::to_string(std::abs(percent)) + (percent >= 0 ? "%+" : "%-");
        const char* set[] = {"wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@", amount.c_str(), nullptr};
        const char* get[] = {"wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", nullptr};
        std::string out;
        if (run(set, nullptr) && run(get, &out)) {
            // "Volume: 0.65" (optionally followed by " [MUTED]")
            const auto colon = out.find(':');
            if (colon != std::string::npos) reported = int(std::atof(out.c_str() + colon + 1) * 100 + 0.5);
        }
        busy = false;
    }).detach();
#endif
}

bool take_report(int& percent) {
    const int v = reported.exchange(-1);
    if (v < 0) return false;
    percent = v;
    return true;
}

}  // namespace platform::volume
