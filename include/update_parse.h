#ifndef UPDATE_PARSE_H
#define UPDATE_PARSE_H

#include <stdbool.h>
#include <stddef.h>

/* 远端版本号高于本地时为 true；任一版本号无法识别都不提示更新。 */
bool update_version_newer(const char *remote, const char *local);

/* 从 GitHub Releases 接口返回的 JSON 中取顶层的 tag_name。 */
bool update_api_tag(const char *json, char *out, size_t cap);

/* 从响应头文本的 Location 中取发布版本号，例如
 * https://github.com/o/r/releases/tag/v1.2.0 取出 v1.2.0。 */
bool update_redirect_tag(const char *headers, char *out, size_t cap);

#endif
