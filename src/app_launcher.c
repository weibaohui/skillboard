#include "app_launcher.h"
#include "portability.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <shellapi.h>
#include <wchar.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <stdint.h>
#include <sys/wait.h>
extern char **environ;
#endif

#ifdef _WIN32

static bool to_wide(const char *text, wchar_t *out, size_t cap) {
    return text && MultiByteToWideChar(CP_UTF8, 0, text, -1, out, (int)cap) > 0;
}

/* ShellExecute 成功时返回值大于 32；directory 是新进程的工作目录。 */
static bool shell_execute(const wchar_t *verb, const wchar_t *target, const wchar_t *parameters,
                          const wchar_t *directory) {
    HINSTANCE result = ShellExecuteW(NULL, verb, target, parameters, directory, SW_SHOWNORMAL);
    return (intptr_t)result > 32;
}

bool app_reveal_path(const char *path) {
    wchar_t wide[1024];
    struct stat st;
    if (!path || !path[0] || !to_wide(path, wide, sizeof(wide) / sizeof(wide[0]))) return false;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) return shell_execute(L"open", wide, NULL, NULL);

    /* explorer 用 /select, 定位文件；Windows 路径不能包含双引号，参数可以安全地加引号。 */
    wchar_t parameters[1060];
    if (wcslen(wide) + 12 > sizeof(parameters) / sizeof(parameters[0])) return false;
    wcscpy(parameters, L"/select,\"");
    wcscat(parameters, wide);
    wcscat(parameters, L"\"");
    return shell_execute(NULL, L"explorer.exe", parameters, NULL);
}

bool app_open_terminal(const char *directory) {
    wchar_t wide[1024];
    if (!directory || !directory[0] || !to_wide(directory, wide, sizeof(wide) / sizeof(wide[0]))) return false;
    return shell_execute(NULL, L"cmd.exe", NULL, wide);
}

#else

static void *reap_child(void *arg) {
    pid_t pid = (pid_t)(intptr_t)arg;
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return NULL;
}

/* 启动系统程序后立即返回：子进程交给独立线程回收，界面线程不等待，也不留僵尸进程。 */
static bool launch(const char *const *args) {
    posix_spawn_file_actions_t actions;
    int rc = posix_spawn_file_actions_init(&actions);
    if (rc == 0) rc = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, AI_DEVNULL, O_RDONLY, 0);
    if (rc == 0) rc = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, AI_DEVNULL, O_WRONLY, 0);
    if (rc == 0) rc = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, AI_DEVNULL, O_WRONLY, 0);
    pid_t pid = -1;
    if (rc == 0) rc = posix_spawnp(&pid, args[0], &actions, NULL, (char *const *)args, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0) return false;

    pthread_t thread;
    /* 线程起不来时不去阻塞界面线程，子进程结束后会留一个僵尸条目，直到程序退出。 */
    if (pthread_create(&thread, NULL, reap_child, (void *)(intptr_t)pid) == 0) pthread_detach(thread);
    return true;
}

#ifdef __APPLE__

bool app_reveal_path(const char *path) {
    struct stat st;
    if (!path || !path[0]) return false;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        const char *args[] = { "/usr/bin/open", path, NULL };
        return launch(args);
    }
    const char *args[] = { "/usr/bin/open", "-R", path, NULL };
    return launch(args);
}

bool app_open_terminal(const char *directory) {
    if (!directory || !directory[0]) return false;
    const char *args[] = { "/usr/bin/open", "-a", "Terminal", directory, NULL };
    return launch(args);
}

#else /* Linux / BSD */

bool app_reveal_path(const char *path) {
    struct stat st;
    if (!path || !path[0]) return false;
    char parent[1024];
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        /* xdg-open 不能在文件管理器里定位文件，改为打开它所在的目录。 */
        snprintf(parent, sizeof(parent), "%s", path);
        char *slash = strrchr(parent, '/');
        if (!slash) return false;
        *slash = '\0';
        if (!parent[0]) strcat(parent, "/");
        path = parent;
    }
    const char *args[] = { "xdg-open", path, NULL };
    return launch(args);
}

/* 各发行版的终端不同，依次找第一个装了的。目录作为位置参数传给脚本，不拼进脚本文本。 */
static const char *const LINUX_TERMINALS[] = {
    "x-terminal-emulator", "gnome-terminal", "konsole", "xfce4-terminal",
    "mate-terminal", "alacritty", "kitty", "wezterm", "xterm", NULL,
};

bool app_open_terminal(const char *directory) {
    if (!directory || !directory[0]) return false;
    const char *args[20] = {
        "/bin/sh", "-c",
        "cd \"$1\" || exit 1; shift\n"
        "for t in \"$@\"; do command -v \"$t\" >/dev/null 2>&1 && exec \"$t\"; done\n"
        "exit 127",
        "sh", directory,
    };
    size_t count = 5;
    for (int i = 0; LINUX_TERMINALS[i] && count < sizeof(args) / sizeof(args[0]) - 1; i++) {
        args[count++] = LINUX_TERMINALS[i];
    }
    args[count] = NULL;
    return launch(args);
}

#endif
#endif
