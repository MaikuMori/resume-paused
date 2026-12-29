// Lists and resumes processes macOS suspended because memory ran out.
#include <errno.h>
#include <libproc.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/proc_info.h>
#include <unistd.h>

enum { EXIT_USAGE = 2 };

enum state { GONE, RUNNING, PAUSED };

// Exported by libproc but absent from the public headers. Requires root.
extern int proc_clear_vmpressure(pid_t pid);

static const char usage_text[] =
    "Usage: resume-paused [--list]\n\n"
    "Resume apps macOS paused because memory ran out.\n"
    "  -l, --list  Show paused apps without resuming them\n"
    "  -h, --help  Show this help\n";

static enum state process_state(pid_t pid) {
    struct proc_bsdinfo info;
    if (proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &info, sizeof info) !=
        (int)sizeof info) {
        return GONE;
    }
    return info.pbi_flags & PROC_FLAG_PA_SUSP ? PAUSED : RUNNING;
}

static void app_name(pid_t pid, char *out, size_t size) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(pid, path, sizeof path) <= 0) {
        snprintf(out, size, "unknown");
        return;
    }
    char *end = strstr(path, ".app/");
    if (end) {
        *end = '\0';
    }
    char *slash = strrchr(path, '/');
    snprintf(out, size, "%s", slash ? slash + 1 : path);
}

static int parse_pid(const char *text, pid_t *pid) {
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno || end == text || *end || value <= 0 || value > INT_MAX) {
        return 0;
    }
    *pid = (pid_t)value;
    return 1;
}

static int resume_one(pid_t pid) {
    char name[256];
    app_name(pid, name, sizeof name);

    switch (process_state(pid)) {
    case GONE:
        printf("Skipped pid %d: no longer running\n", pid);
        return 1;
    case RUNNING:
        printf("Skipped %s: already running\n", name);
        return 1;
    case PAUSED:
        break;
    }

    errno = 0;
    if (proc_clear_vmpressure(pid) != 0) {
        fprintf(stderr, "Could not resume %s (pid %d): %s\n", name, pid,
                errno ? strerror(errno) : "unknown error");
        return 0;
    }
    if (process_state(pid) == PAUSED) {
        fprintf(stderr, "%s (pid %d) is still paused\n", name, pid);
        return 0;
    }
    printf("Resumed %s\n", name);
    return 1;
}

static int resume_all(int count, char **args) {
    if (geteuid() != 0) {
        fputs("resume-paused: --resume needs root; run resume-paused without "
              "options\n",
              stderr);
        return EXIT_FAILURE;
    }
    int status = EXIT_SUCCESS;
    for (int i = 0; i < count; i++) {
        pid_t pid;
        if (!parse_pid(args[i], &pid)) {
            fprintf(stderr, "resume-paused: invalid pid '%s'\n", args[i]);
            status = EXIT_USAGE;
        } else if (!resume_one(pid) && status == EXIT_SUCCESS) {
            status = EXIT_FAILURE;
        }
    }
    return status;
}

static pid_t *all_pids(int *count) {
    int estimate = proc_listallpids(NULL, 0);
    if (estimate <= 0) {
        return NULL;
    }
    int capacity = estimate + 1024;
    pid_t *pids = calloc((size_t)capacity, sizeof *pids);
    if (!pids) {
        return NULL;
    }
    *count = proc_listallpids(pids, capacity * (int)sizeof *pids);
    if (*count <= 0) {
        free(pids);
        return NULL;
    }
    return pids;
}

static void print_app(pid_t pid) {
    char name[256];
    struct rusage_info_v4 usage;
    app_name(pid, name, sizeof name);
    if (proc_pid_rusage(pid, RUSAGE_INFO_V4, (rusage_info_t *)&usage) == 0) {
        printf("  %-28s %6llu MB  pid %d\n", name,
               usage.ri_phys_footprint >> 20, pid);
    } else {
        printf("  %-28s %6s MB  pid %d\n", name, "?", pid);
    }
}

static int confirm(int count) {
    char answer[16];
    printf("\nClose something large first, or they may be paused "
           "again.\nResume all %d? [y/N] ",
           count);
    fflush(stdout);
    if (!fgets(answer, sizeof answer, stdin)) {
        putchar('\n');
        return 0;
    }
    answer[strcspn(answer, "\n")] = '\0';
    return !strcasecmp(answer, "y") || !strcasecmp(answer, "yes");
}

// Replaces this process with a root copy of itself; returns only on failure.
static int resume_as_root(const pid_t *pids, int count) {
    char self[PATH_MAX];
    uint32_t size = sizeof self;
    if (_NSGetExecutablePath(self, &size) != 0) {
        fputs("resume-paused: could not find its own path\n", stderr);
        return EXIT_FAILURE;
    }
    char **args = calloc((size_t)count + 5, sizeof *args);
    char (*text)[12] = calloc((size_t)count, sizeof *text);
    if (!args || !text) {
        perror("resume-paused");
        return EXIT_FAILURE;
    }
    args[0] = "sudo";
    args[1] = "--";
    args[2] = self;
    args[3] = "--resume";
    for (int i = 0; i < count; i++) {
        snprintf(text[i], sizeof text[i], "%d", pids[i]);
        args[4 + i] = text[i];
    }
    fflush(stdout);
    execv("/usr/bin/sudo", args);
    perror("resume-paused: could not run sudo");
    return EXIT_FAILURE;
}

int main(int argc, char **argv) {
    int list_only = 0;
    if (argc > 1) {
        if (!strcmp(argv[1], "--resume") && argc > 2) {
            return resume_all(argc - 2, argv + 2);
        }
        if (argc == 2 &&
            (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
            fputs(usage_text, stdout);
            return EXIT_SUCCESS;
        }
        list_only =
            argc == 2 && (!strcmp(argv[1], "--list") || !strcmp(argv[1], "-l"));
        if (!list_only) {
            fputs(usage_text, stderr);
            return EXIT_USAGE;
        }
    }

    int total = 0;
    pid_t *pids = all_pids(&total);
    if (!pids) {
        fputs("resume-paused: could not list processes\n", stderr);
        return EXIT_FAILURE;
    }
    int paused = 0;
    for (int i = 0; i < total; i++) {
        if (process_state(pids[i]) == PAUSED) {
            pids[paused++] = pids[i];
        }
    }

    if (!paused) {
        puts("No apps are paused.");
        return EXIT_SUCCESS;
    }
    puts("Paused by macOS:");
    for (int i = 0; i < paused; i++) {
        print_app(pids[i]);
    }
    if (list_only) {
        return EXIT_SUCCESS;
    }

    if (!confirm(paused)) {
        puts("Nothing resumed.");
        return EXIT_SUCCESS;
    }
    return resume_as_root(pids, paused);
}
