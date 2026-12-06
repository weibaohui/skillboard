#ifndef VIEW_HUB_OVERWRITE_H
#define VIEW_HUB_OVERWRITE_H

#include <cui/cui.h>
#include "app_state.h"

/*
 * 用一个版本整个替换另一个版本之前的确认框，可在任意页面调用。
 * to_master 为 true 是用工具副本替换主仓，否则是用主仓替换这个工具的副本。
 * diff 是这两份的差异清单时，弹窗里会写明各有多少文件进出；没有就传 NULL。
 */
void request_hub_overwrite(app_state_t *s, const char *skill, const char *tool_name, const char *tool_skills_path,
                           int tool_idx, bool to_master, const hub_skill_diff_manifest_t *diff);
void render_hub_overwrite_modal(cui_ctx *ui, app_state_t *s);

#endif /* VIEW_HUB_OVERWRITE_H */
