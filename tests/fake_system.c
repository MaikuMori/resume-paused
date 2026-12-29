// Interposed into resume-paused to simulate paused processes, so the tests need
// neither root nor memory pressure. Controlled by environment variables:
//   FAKE_PAUSED=",1,2,"     pids reported as paused
//   FAKE_CLEAR=eperm|noop   resuming is refused, or succeeds without effect
//   FAKE_ROOT=1             report an effective uid of 0
//   FAKE_LIST_FAIL=1        listing processes fails
//   FAKE_SUDO_FAIL=1        launching sudo fails
#include <errno.h>
#include <libproc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define INTERPOSE(replacement, original)                                       \
    __attribute__((used, section("__DATA,__interpose"))) static struct {       \
        const void *new_function;                                              \
        const void *old_function;                                              \
    } interpose_##original = {(const void *)replacement, (const void *)original}

extern int proc_clear_vmpressure(pid_t pid);

static pid_t resumed[16];
static int resumed_count;

static int is_fake_paused(pid_t pid) {
    const char *paused = getenv("FAKE_PAUSED");
    char key[16];
    snprintf(key, sizeof key, ",%d,", pid);
    if (!paused || !strstr(paused, key)) {
        return 0;
    }
    for (int i = 0; i < resumed_count; i++) {
        if (resumed[i] == pid) {
            return 0;
        }
    }
    return 1;
}

static int fake_pidinfo(int pid, int flavor, uint64_t arg, void *buffer,
                        int size) {
    int result = proc_pidinfo(pid, flavor, arg, buffer, size);
    if (flavor == PROC_PIDTBSDINFO && result > 0 && is_fake_paused(pid)) {
        ((struct proc_bsdinfo *)buffer)->pbi_flags |= PROC_FLAG_PA_SUSP;
    }
    return result;
}

static int fake_listallpids(void *buffer, int size) {
    if (getenv("FAKE_LIST_FAIL")) {
        errno = EPERM;
        return -1;
    }
    return proc_listallpids(buffer, size);
}

static int fake_clear_vmpressure(pid_t pid) {
    const char *mode = getenv("FAKE_CLEAR");
    if (mode && !strcmp(mode, "eperm")) {
        errno = EPERM;
        return 1;
    }
    if (!mode && resumed_count < (int)(sizeof resumed / sizeof *resumed)) {
        resumed[resumed_count++] = pid;
    }
    return 0;
}

static uid_t fake_geteuid(void) {
    return getenv("FAKE_ROOT") ? 0 : geteuid();
}

// Runs the command sudo was given, skipping "sudo --".
static int fake_execv(const char *path, char *const args[]) {
    if (getenv("FAKE_SUDO_FAIL") || strcmp(path, "/usr/bin/sudo") != 0 ||
        strcmp(args[1], "--") != 0) {
        errno = ENOENT;
        return -1;
    }
    setenv("FAKE_ROOT", "1", 1);
    return execv(args[2], args + 2);
}

INTERPOSE(fake_pidinfo, proc_pidinfo);
INTERPOSE(fake_listallpids, proc_listallpids);
INTERPOSE(fake_clear_vmpressure, proc_clear_vmpressure);
INTERPOSE(fake_geteuid, geteuid);
INTERPOSE(fake_execv, execv);
