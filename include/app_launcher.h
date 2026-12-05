#ifndef APP_LAUNCHER_H
#define APP_LAUNCHER_H

#include <stdbool.h>

/*
 * 调用系统程序打开路径。参数直接作为 argv 传给系统程序，不经过 shell：
 * 路径来自技能目录里的任意文件名，拼进 shell 命令的话，其中的引号和 $() 会被解释执行。
 * 目录：在文件管理器中打开它；文件：在文件管理器中定位到它。
 * 返回 false 表示系统程序没能启动。
 */
bool app_reveal_path(const char *path);

/* 打开系统终端并进入 directory。返回 false 表示系统程序没能启动。 */
bool app_open_terminal(const char *directory);

#endif /* APP_LAUNCHER_H */
