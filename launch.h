#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
static const char *sibling_program(const char *program, char path[4096]) {
    if (!strncmp(program, "k-", 2) || !strcmp(program, "greenbox")) {
#ifdef __APPLE__
        uint32_t len = 4096;
        if (_NSGetExecutablePath(path, &len))
            path[0] = 0;
#else
        ssize_t n = readlink("/proc/self/exe", path, 4096 - 1);
        if (n <= 0)
            path[0] = 0;
#endif
        char *base = strrchr(path, '/');
        if (base && (size_t)(base - path) + strlen(program) + 2 <= 4096) {
            strcpy(base + 1, program);
            if (access(path, X_OK) == 0)
                program = path;
        }
    }
    return program;
}
// Resolve the executable before changing directory. No shell interpolation.
static void spawn_program_args(const char *program, const char *arg, const char *second, const char *cwd, int xfd) {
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
    program = sibling_program(program, path);
    char resolved[4096];
    if (program == path && realpath(path, resolved))
        program = resolved;
    if (cwd && chdir(cwd)) {
        perror(cwd);
        _exit(126);
    }
    execlp(program, program, arg, second, (char *)NULL);
    perror(program);
    _exit(127);
}

static void spawn_program(const char *program, const char *arg, const char *cwd, int xfd) {
    spawn_program_args(program, arg, NULL, cwd, xfd);
}
