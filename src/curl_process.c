#include "curl_process.h"
#include "file_tree.h"
#include "portability.h"

#include <errno.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <time.h>
extern char **environ;
#endif

void curl_config_option(FILE *file, const char *option, const char *value) {
    fprintf(file, "%s = \"", option);
    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        switch (*p) {
        case '\\': fputs("\\\\", file); break;
        case '"': fputs("\\\"", file); break;
        case '\n': fputs("\\n", file); break;
        case '\r': fputs("\\r", file); break;
        case '\t': fputs("\\t", file); break;
        default: fputc(*p, file); break;
        }
    }
    fputs("\"\n", file);
}

#ifdef _WIN32
int curl_config_run(const char *path, curl_cancel_fn cancel, void *user) {
    char quoted[SYNC_PATH_CAP + 3];
    snprintf(quoted, sizeof(quoted), "\"%s\"", path);
    const char *args[] = {"curl.exe", "-q", "--config", quoted, NULL};
    if (!cancel) return (int)_spawnvp(_P_WAIT, args[0], args);

    /* 需要取消时自行等待进程；不创建控制台窗口，后台请求不会弹出黑色窗口。 */
    char command[SYNC_PATH_CAP + 48];
    snprintf(command, sizeof(command), "\"curl.exe\" -q --config \"%s\"", path);
    STARTUPINFOA startup = {0};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process;
    if (!CreateProcessA(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                        &startup, &process)) return -1;
    for (;;) {
        DWORD waited = WaitForSingleObject(process.hProcess, 50);
        if (waited == WAIT_OBJECT_0) break;
        if (waited == WAIT_FAILED) {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return -1;
        }
        if (cancel(user)) TerminateProcess(process.hProcess, 1);
    }
    DWORD code = 255;
    if (!GetExitCodeProcess(process.hProcess, &code)) code = 255;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return (int)code;
}
#else
int curl_config_run(const char *path, curl_cancel_fn cancel, void *user) {
    char *args[] = {"curl", "-q", "--config", (char *)path, NULL};
    pid_t pid;
    if (posix_spawnp(&pid, args[0], NULL, NULL, args, environ) != 0) return -1;
    int status = 0;
    pid_t waited = 0;
    while (waited == 0 || (waited < 0 && errno == EINTR)) {
        waited = waitpid(pid, &status, cancel ? WNOHANG : 0);
        /* 信号打断的等待要重试，否则会带着未回收的子进程提前返回。 */
        if (waited < 0 && errno == EINTR) continue;
        if (waited != 0) break;
        /* 进程还在运行：只有取消模式会走到这里，阻塞等待不返回 0。 */
        if (cancel && cancel(user)) kill(pid, SIGKILL);
        struct timespec pause = {0, 50 * 1000 * 1000};
        nanosleep(&pause, NULL);
    }
    return waited == pid && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
#endif
