#ifndef _WIN32
/* launch() 是静态函数，测试直接包含实现；它只运行 /bin/sh，不打开任何窗口。 */
#include "../src/app_launcher.c"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* 进程没有遗留的子进程：要么从来没有，要么都已回收。 */
static bool no_leftover_children(void) {
    int status;
    pid_t rc = waitpid(-1, &status, WNOHANG);
    return rc == 0 || (rc < 0 && errno == ECHILD);
}

int main(void) {
    /* 启动后立即退出的程序：调用立刻返回，子进程由后台线程回收，不留僵尸进程。 */
    for (int i = 0; i < 4; i++) {
        const char *args[] = { "/bin/sh", "-c", "exit 0", NULL };
        assert(launch(args));
    }
    usleep(300 * 1000);
    assert(no_leftover_children());

    /* 运行一会儿的程序同样会被回收。 */
    const char *slow[] = { "/bin/sh", "-c", "sleep 0.3", NULL };
    assert(launch(slow));
    usleep(700 * 1000);
    assert(no_leftover_children());

    /* 系统里没有的程序：启动失败，如实报告。 */
    const char *missing[] = { "skillboard-no-such-program-xyz", NULL };
    assert(!launch(missing));

    /* 带空格和 shell 特殊字符的路径作为单独一个参数原样到达程序，不会被拆开或解释。 */
    char out[] = "/tmp/skillboard-launcher-XXXXXX";
    int fd = mkstemp(out);
    assert(fd >= 0);
    close(fd);
    const char *name = "a b;$(echo pwned)`id` \"q\".txt";
    const char *args[] = { "/bin/sh", "-c", "printf '%s' \"$1\" > \"$2\"", "sh", name, out, NULL };
    assert(launch(args));
    char buffer[128] = "";
    for (int i = 0; i < 100 && strlen(buffer) < strlen(name); i++) {
        usleep(20 * 1000);
        FILE *file = fopen(out, "r");
        if (!file) continue;
        size_t n = fread(buffer, 1, sizeof(buffer) - 1, file);
        buffer[n] = '\0';
        fclose(file);
    }
    assert(strcmp(buffer, name) == 0);
    unlink(out);
    usleep(200 * 1000);
    assert(no_leftover_children());

    puts("PASS: launcher starts detached children, reaps them, passes arguments intact and reports missing programs");
    return 0;
}

#else
int main(void) {
    puts("SKIP: the launcher spawn test covers POSIX platforms only");
    return 0;
}
#endif
