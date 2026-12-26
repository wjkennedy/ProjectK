#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
// Resolve the executable before changing directory. No shell interpolation.
static void spawn_program(const char *program, const char *arg, const char *cwd, int xfd) {
    pid_t child = fork();
    if (child < 0) {
        perror("fork");
        return;
    }
    if (child)
        return;
    close(xfd);
    signal(SIGCHLD, SIG_DFL);
    setsid();
    char path[4096] = {0};
    if (!strncmp(program, "k-", 2)) {
#ifdef __APPLE__
        uint32_t len = sizeof path;
        if (_NSGetExecutablePath(path, &len))
            path[0] = 0;
#else
        ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
        if (n <= 0)
            path[0] = 0;
#endif
        char *base = strrchr(path, '/');
        if (base && (size_t)(base - path) + strlen(program) + 2 <= sizeof path) {
            strcpy(base + 1, program);
            if (access(path, X_OK) == 0)
                program = path;
        }
    }
    char resolved[4096];
    if (program == path && realpath(path, resolved))
        program = resolved;
    if (cwd && chdir(cwd)) {
        perror(cwd);
        _exit(126);
    }
    execlp(program, program, arg, (char *)NULL);
    perror(program);
    _exit(127);
}
