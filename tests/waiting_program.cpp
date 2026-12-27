// Stands in for an agent. It starts the program named by its arguments, if any, and then
// waits until its input ends. It does nothing else.
#include <cstdio>
#ifdef _WIN32
#include <process.h>
#else
#include <spawn.h>
extern char** environ;
#endif

int main(int count, char** arguments) {
    if (count > 1) {
#ifdef _WIN32
        if (_spawnv(_P_NOWAIT, arguments[1], arguments + 1) == -1) return 1;
#else
        pid_t child = 0;
        if (posix_spawn(&child, arguments[1], nullptr, nullptr, arguments + 1, environ) != 0) return 1;
#endif
    }
    while (std::getchar() != EOF) {}
    return 0;
}
