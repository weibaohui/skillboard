#ifndef APP_UPDATE_H
#define APP_UPDATE_H

#include "app_state.h"
#include <cui/cui.h>

/* 存放 app_update_prompt 生成的提示词所需的缓冲区大小 */
#define UPDATE_PROMPT_CAP 2048

/* 读取上次检查的结果，并安排启动后的首次自动检查。 */
void app_update_init(app_state_t *s);
/* 每帧调用：到期时发起检查，并收回后台结果。 */
void app_update_poll(cui_ctx *ui, app_state_t *s);
/* 立即检查一次，已有检查在进行时忽略。 */
void app_update_check_now(app_state_t *s);
void app_update_shutdown(app_state_t *s);
/* 在系统浏览器中打开最新发布页，返回是否已交给浏览器。 */
bool app_update_open_release(app_state_t *s);
/* 生成可交给 AI 助手的更新提示词。 */
void app_update_prompt(const app_state_t *s, char *out, size_t cap);

#endif
