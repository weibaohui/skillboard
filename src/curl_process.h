#ifndef AI_CURL_PROCESS_H
#define AI_CURL_PROCESS_H

#include <stdbool.h>
#include <stdio.h>

/* 向 curl 配置文件写入一个选项，值为带引号并转义过的字符串。 */
void curl_config_option(FILE *file, const char *option, const char *value);

/* 运行期间反复调用，返回 true 时终止 curl。 */
typedef bool (*curl_cancel_fn)(void *user);

/* 执行 curl -q --config <path>，返回 curl 的退出码，无法启动或被取消时为 -1。 */
int curl_config_run(const char *path, curl_cancel_fn cancel, void *user);

#endif
