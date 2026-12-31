// The log (synced after every line) and the record of the step in progress.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

char work_dir[64];
int pass_count, fail_count;
static int log_file = -1;
static char state_path[128], skipped[1024];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

void out(const char *format, ...)
{
    static char line[640];
    va_list args;
    pthread_mutex_lock(&lock);
    va_start(args, format);
    int n = vsnprintf(line, sizeof line - 1, format, args);
    va_end(args);
    if (n > (int)sizeof line - 2) n = sizeof line - 2;
    if (n >= 0)
    {
        line[n++] = '\n';
        line[n] = 0;
        if (log_file >= 0 && write(log_file, line, (size_t)n) == n) (void)fsync(log_file);
#ifdef __linux__
        fputs(line, stdout);
#else
        sceKernelDebugOutText(0, line);
#endif
    }
    pthread_mutex_unlock(&lock);
}

void result(int good, const char *format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    __atomic_fetch_add(good ? &pass_count : &fail_count, 1, __ATOMIC_RELAXED);
    out("%s %s", good ? "PASS" : "FAIL", text);
}

static int open_in(const char *directory)
{
    char path[128];
    snprintf(work_dir, sizeof work_dir, "%s", directory);
    snprintf(state_path, sizeof state_path, "%s/rs3n-probe-tls2.state", directory);
    // A state file is left only by a run that ended inside a step: go on after it, in the same log.
    int state = open(state_path, O_RDONLY);
    ssize_t n = 0;
    snprintf(path, sizeof path, "%s/rs3n-probe-tls.state", directory); // left by version 1
    unlink(path);
    if (state >= 0)
    {
        n = read(state, skipped, sizeof skipped - 64);
        close(state);
        skipped[n > 0 ? n : 0] = 0;
    }
    snprintf(path, sizeof path, "%s/rs3n-probe-tls.txt", directory);
    log_file = open(path, O_WRONLY | O_CREAT | (n > 0 ? O_APPEND : O_TRUNC), 0666);
    return log_file >= 0;
}

void log_open(void)
{
#ifdef __linux__
    const char *directory = getenv("PROBE_DIR");
    open_in(directory ? directory : ".");
#else
    if (!open_in("/data") && !open_in("/download0")) out("no log file: neither /data nor /download0 is writable");
#endif
    out("RS3N TLS probe version 2, log in %s", work_dir);
    if (skipped[0]) out("CONTINUED: the run before ended inside a step; it is skipped now");
}

static void write_state(const char *current)
{
    int file = open(state_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (file < 0) return;
    if (write(file, skipped, strlen(skipped)) >= 0 && write(file, current, strlen(current)) >= 0 && write(file, "\n", 1) == 1)
        (void)fsync(file);
    close(file);
}

int step_begin(const char *name)
{
    char entry[64];
    snprintf(entry, sizeof entry, "%s\n", name);
    if (strstr(skipped, entry))
    {
        out("SKIP %s: an earlier run ended inside it (crash, or closed there)", name);
        ++fail_count;
        return 0;
    }
    write_state(name);
    out("BEGIN %s", name);
    return 1;
}

void steps_done(void) { unlink(state_path); }

void show_notification(const char *text)
{
#ifdef __linux__
    (void)text;
#else
    static struct { uint8_t reserved[45]; char message[3075]; } request;
    snprintf(request.message, sizeof request.message, "%s", text);
    (void)sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
#endif
}
