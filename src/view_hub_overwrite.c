#include "view_hub_overwrite.h"
#include "app_hub_tasks.h"
#include "storage_manager.h"

#include <stdio.h>
#include <string.h>

void request_hub_overwrite(app_state_t *s, const char *skill, const char *tool_name, const char *tool_skills_path,
                           int tool_idx, bool to_master, const hub_skill_diff_manifest_t *diff) {
    if (!s) return;
    hub_overwrite_t *o = &s->hub_overwrite;
    o->show = true;
    o->to_master = to_master;
    snprintf(o->skill, sizeof(o->skill), "%s", skill ? skill : "");
    snprintf(o->tool, sizeof(o->tool), "%s", tool_name ? tool_name : "");
    snprintf(o->tool_skills_path, sizeof(o->tool_skills_path), "%s", tool_skills_path ? tool_skills_path : "");
    o->tool_idx = tool_idx;
    /* 清单里的“新增”是只在工具副本里有的文件，“缺失”是只在主仓里有的文件。 */
    int tool_only = diff ? diff->added_count : -1;
    int master_only = diff ? diff->deleted_count : -1;
    o->source_only = to_master ? tool_only : master_only;
    o->target_only = to_master ? master_only : tool_only;
    o->modified = diff ? diff->modified_count : -1;
}

void render_hub_overwrite_modal(cui_ctx *ui, app_state_t *s) {
    hub_overwrite_t *o = &s->hub_overwrite;
    if (!s || !o->show || o->skill[0] == '\0') return;

    /* 保留的一侧提供新版本，被替换的一侧整个换成它。 */
    char copy[80], kept[80], replaced[80], title[160], text[400];
    snprintf(copy, sizeof(copy), "【%s】的副本", o->tool);
    snprintf(kept, sizeof(kept), "%s", o->to_master ? copy : "主仓");
    snprintf(replaced, sizeof(replaced), "%s", o->to_master ? "主仓" : copy);
    if (o->to_master) snprintf(title, sizeof(title), "用 %s 的副本替换主仓", o->tool);
    else snprintf(title, sizeof(title), "用主仓替换 %s 的副本", o->tool);

    const char *hub_dir = s->setting_hub_dir[0] ? s->setting_hub_dir : "~/.skillboard/skills";
    const char *backup = s->setting_backup_dir[0] ? s->setting_backup_dir : STORAGE_DEFAULT_BACKUP;
    char replaced_path[1200], snapshot[1200];
    snprintf(replaced_path, sizeof(replaced_path), "%s/%s", o->to_master ? hub_dir : o->tool_skills_path, o->skill);
    /* 被替换的版本移入的快照目录，命名见 hub_files.c 的 hub_snapshot_destination。 */
    snprintf(snapshot, sizeof(snapshot), "%s/<时间>_%s_%s", backup, o->to_master ? "master" : o->tool, o->skill);
    bool busy = s->op_progress.active || s->hub_scan.is_scanning || s->hub_job || s->sync_is_busy;

    cui_dialog(ui, title, &o->show, .width = 620, .persistent = false) {
        cui_column(ui, .width = CUI_FILL, .gap = 14) {
            /* 1. 警告：整个技能目录被替换 */
            cui_box(ui, .width = CUI_FILL, .radius = 6, .pad = 12, .gap = 8,
                    .bg = cui_alpha(cui_color_of(ui, CUI_COLOR_DANGER), 0.08f),
                    .border = 1, .border_color = cui_alpha(cui_color_of(ui, CUI_COLOR_DANGER), 0.35f)) {
                cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
                    cui_icon(ui, CUI_ICON_TRIANGLE_ALERT, 22, CUI_COLOR_DANGER);
                    cui_column(ui, .gap = 2) {
                        snprintf(text, sizeof(text), "确认用%s替换%s？", kept, replaced);
                        cui_heading(ui, text, 4);
                        snprintf(text, sizeof(text), "技能【%s】的整个目录都会被替换，不只是有差异的文件。", o->skill);
                        cui_text(ui, text, .size = 12, .color = CUI_COLOR_DANGER);
                    }
                }
            }

            /* 2. 替换后发生的变化 */
            cui_column(ui, .gap = 5) {
                snprintf(text, sizeof(text), "替换后%s以%s为准：", replaced, kept);
                cui_text(ui, text, .font = CUI_FONT_MEDIUM);
                if (o->modified < 0) {
                    snprintf(text, sizeof(text), "目录里的每个文件都会变成%s的版本，只在%s里有的文件会从%s移除。",
                             kept, replaced, replaced);
                    cui_text(ui, text, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
                } else if (o->modified == 0 && o->source_only == 0 && o->target_only == 0) {
                    cui_text(ui, "两边内容完全相同，替换后没有变化。", .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
                } else {
                    if (o->modified > 0) {
                        snprintf(text, sizeof(text), "· %d 个两边内容不同的文件，以%s为准", o->modified, kept);
                        cui_text(ui, text, .size = 12);
                    }
                    if (o->source_only > 0) {
                        snprintf(text, sizeof(text), "· %d 个只在%s里有的文件，进入%s", o->source_only, kept, replaced);
                        cui_text(ui, text, .size = 12);
                    }
                    if (o->target_only > 0) {
                        snprintf(text, sizeof(text), "· %d 个只在%s里有的文件，从%s移除", o->target_only, replaced, replaced);
                        cui_text(ui, text, .size = 12, .color = CUI_COLOR_DANGER);
                    }
                }
            }

            /* 3. 位置和快照 */
            cui_column(ui, .gap = 4) {
                cui_textf(ui, "被替换的目录: %s", replaced_path);
                cui_tooltip(ui, replaced_path);
                cui_textf(ui, "存入的快照: %s", snapshot);
                cui_tooltip(ui, snapshot);
                if (o->to_master) cui_text(ui, "其他工具的副本不会改动。", .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
                else cui_text(ui, "主仓和其他工具的副本不会改动。", .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
            }

            /* 4. 安全保障 */
            cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                cui_icon(ui, CUI_ICON_SHIELD, 14, CUI_COLOR_TEXT_MUTED);
                cui_text(ui, "安全保障：被替换的版本会先完整存入快照，可在「同步管理」页的「本地存储」找回",
                         .size = 11, .color = CUI_COLOR_TEXT_MUTED);
            }

            cui_separator(ui);

            /* 5. 按钮 */
            cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_END, .gap = 8) {
                if (cui_button(ui, "取消", .variant = CUI_BUTTON_SECONDARY)) {
                    o->show = false;
                }
                if (cui_button(ui, "确认替换", .variant = CUI_BUTTON_DANGER,
                               .icon = o->to_master ? CUI_ICON_ARROW_UP : CUI_ICON_ARROW_DOWN, .disabled = busy)) {
                    o->show = false;
                    if (o->to_master) {
                        start_promote_to_master_thread(s, o->tool_skills_path, o->skill, o->tool, o->tool_idx);
                    } else {
                        start_sync_master_to_tool_thread(s, o->tool_skills_path, o->skill, o->tool, o->tool_idx);
                    }
                }
            }
        }
    }
}
