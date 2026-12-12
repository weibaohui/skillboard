#include "view_about.h"
#include "app_update.h"
#include "view_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "portability.h"

static void render_about_path(cui_ctx *ui, const char *label, const char *path) {
    cui_push_id(ui, label);
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        cui_column(ui, .width = CUI_FILL, .gap = 3) {
            cui_text(ui, label, .size = 12, .font = CUI_FONT_MEDIUM);
            cui_text(ui, path[0] ? path : "—", .width = CUI_FILL, .nowrap = true,
                     .font = CUI_FONT_MONO, .color = CUI_COLOR_TEXT_SECONDARY, .size = 12);
        }
        if (cui_icon_button(ui, CUI_ICON_COPY, .size = CUI_SIZE_SM, .tooltip = "复制路径", .disabled = !path[0])) {
            cui_set_clipboard_text(ui, path);
            cui_toast(ui, "路径已复制", .tone = CUI_TONE_SUCCESS);
        }
    }
    cui_pop_id(ui);
}

static void render_about_value(cui_ctx *ui, const char *label, const char *value) {
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, label, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
        cui_text(ui, value, .width = CUI_FILL, .nowrap = true, .align = CUI_TEXT_END,
                 .size = 12, .font = CUI_FONT_MEDIUM);
    }
}

static void format_checked_time(time_t when, char *out, size_t cap) {
    struct tm info;
    /* Windows 的 ai_localtime 通过返回值给出结果，必须判空后使用同一个结构。 */
    struct tm *tm = ai_localtime(&when, &info);
    out[0] = '\0';
    if (when > 0 && tm) strftime(out, cap, "%m-%d %H:%M", tm);
}

/* 软件更新：检测状态、发布页入口，以及可交给 AI 助手帮忙更新的提示词。 */
static void render_update_card(cui_ctx *ui, app_state_t *s) {
    const update_state_t *u = &s->update;
    bool checking = s->update_job != NULL;
    bool available = u->latest[0] != '\0';
    bool failed = u->status == UPDATE_FAILED;
    bool needs_help = available || failed;

    char badge[48], detail[320], checked[32];
    cui_tone tone = CUI_TONE_NEUTRAL;
    const char *icon = CUI_ICON_INFO;
    cui_color color = CUI_COLOR_TEXT_MUTED;
    format_checked_time(u->last_checked, checked, sizeof(checked));
    if (available) {
        snprintf(badge, sizeof(badge), "新版本 %s", u->latest);
        if (failed)
            snprintf(detail, sizeof(detail), "发现新版本 %s，当前版本 %s。这次没能连上 GitHub，显示的是上次检查到的结果。",
                     u->latest, g_skillboard_version);
        else
            snprintf(detail, sizeof(detail), "发现新版本 %s，当前版本 %s%s%s", u->latest, g_skillboard_version,
                     checked[0] ? " · 上次检查 " : "", checked);
        tone = CUI_TONE_ACCENT;
        icon = CUI_ICON_ARROW_UP;
        color = CUI_COLOR_ACCENT_STRONG;
    } else if (u->status == UPDATE_LATEST) {
        snprintf(badge, sizeof(badge), "已是最新");
        snprintf(detail, sizeof(detail), "当前版本 %s 已是最新%s%s", g_skillboard_version,
                 checked[0] ? " · 上次检查 " : "", checked);
        tone = CUI_TONE_SUCCESS;
        icon = CUI_ICON_CIRCLE_CHECK;
        color = CUI_COLOR_SUCCESS;
    } else if (failed) {
        snprintf(badge, sizeof(badge), "检查失败");
        snprintf(detail, sizeof(detail),
                 "没能连上 GitHub，请检查网络或代理设置。也可以直接打开发布页，或请 AI 助手协助更新。");
        tone = CUI_TONE_WARNING;
        icon = CUI_ICON_TRIANGLE_ALERT;
        color = CUI_COLOR_WARNING;
    } else {
        snprintf(badge, sizeof(badge), checking ? "检查中" : "尚未检查");
        snprintf(detail, sizeof(detail), "检查 GitHub 上有没有新版本，也可以在「常规偏好」中开启启动时自动检查。");
    }

    cui_card(ui, .width = CUI_FILL, .pad = 16, .gap = 10) {
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_icon(ui, icon, 17, color);
            cui_heading(ui, "软件更新", 4);
            cui_spacer(ui);
            cui_badge(ui, badge, .tone = tone, .size = CUI_SIZE_SM);
        }
        cui_text(ui, detail, .width = CUI_FILL, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);

        cui_row(ui, .width = CUI_FILL, .gap = 8, .justify = CUI_JUSTIFY_END) {
            if (needs_help) {
                if (cui_button(ui, "复制 AI 提示词", .variant = CUI_BUTTON_SECONDARY, .icon = CUI_ICON_COPY,
                               .size = CUI_SIZE_SM, .disabled = checking)) {
                    char prompt[UPDATE_PROMPT_CAP];
                    app_update_prompt(s, prompt, sizeof(prompt));
                    cui_set_clipboard_text(ui, prompt);
                    cui_toast(ui, "AI 提示词已复制",
                              .description = "粘贴给 Claude Code、Cursor 等 AI 助手，让它帮你完成更新",
                              .tone = CUI_TONE_SUCCESS);
                }
                if (cui_button(ui, "打开发布页",
                               .variant = available ? CUI_BUTTON_PRIMARY : CUI_BUTTON_SECONDARY,
                               .icon = CUI_ICON_EXTERNAL_LINK, .size = CUI_SIZE_SM)) {
                    if (!app_update_open_release(s))
                        cui_toast(ui, "无法打开浏览器", .description = "请手动访问 GitHub 上的发布页",
                                  .tone = CUI_TONE_WARNING);
                }
            }
            if (cui_button(ui, needs_help ? "重新检查" : "检查更新",
                           .variant = needs_help ? CUI_BUTTON_GHOST : CUI_BUTTON_SECONDARY,
                           .icon = CUI_ICON_REFRESH_CW, .size = CUI_SIZE_SM, .loading = checking)) {
                app_update_check_now(s);
            }
        }

        if (needs_help) {
            char prompt[UPDATE_PROMPT_CAP];
            static bool prompt_open;
            app_update_prompt(s, prompt, sizeof(prompt));
            cui_accordion(ui, "查看 AI 提示词内容", &prompt_open) {
                cui_code_block(ui, "update_ai_prompt", prompt, .lang = "text");
            }
        }
    }
}

void render_about_page(cui_ctx *ui, app_state_t *s) {
    cui_color accent = cui_color_of(ui, CUI_COLOR_ACCENT);
    cui_color surface = cui_color_of(ui, CUI_COLOR_SURFACE);
    bool dark = cui_get_theme_mode(ui) == CUI_THEME_DARK;
    char tools[24], skills[24];
    snprintf(tools, sizeof(tools), "%d 个", s->stats.total_tools);
    snprintf(skills, sizeof(skills), "%d 项", s->hub_matrix.hub_managed_skills);

    cui_column(ui, .width = CUI_FILL, .gap = 14) {
        cui_box(ui, .width = CUI_FILL, .radius = 16, .pad = 22,
                .bg = cui_mix(surface, accent, dark ? 0.17f : 0.085f),
                .border = 1, .border_color = cui_mix(cui_color_of(ui, CUI_COLOR_BORDER), accent, 0.48f)) {
            cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_CENTER) {
                cui_box(ui, .width = CUI_PX(58), .height = CUI_PX(58), .radius = 16,
                        .bg = accent, .dir = CUI_STACK, .align = CUI_ALIGN_CENTER,
                        .justify = CUI_JUSTIFY_CENTER) {
                    cui_icon(ui, CUI_ICON_BOX, 31, CUI_COLOR_ACCENT_FOREGROUND);
                }
                cui_column(ui, .width = CUI_FILL, .gap = 4) {
                    cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER) {
                        cui_heading(ui, "SkillBoard", 2);
                        cui_badge(ui, g_skillboard_version, .tone = CUI_TONE_ACCENT, .size = CUI_SIZE_SM);
                    }
                    cui_text(ui, "在本机管理各 AI 工具的技能，并通过主仓统一分发和同步。",
                             .width = CUI_FILL, .size = 13, .color = CUI_COLOR_TEXT_SECONDARY);
                }
            }
        }

        render_update_card(ui, s);

        cui_row(ui, .width = CUI_FILL, .gap = 14, .align = CUI_ALIGN_STRETCH) {
            cui_card(ui, .width = CUI_GROW(6), .pad = 16, .gap = 10) {
                cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                    cui_icon(ui, CUI_ICON_DATABASE, 17, CUI_COLOR_ACCENT_STRONG);
                    cui_heading(ui, "本机数据", 4);
                }
                render_about_path(ui, "主仓目录", s->setting_hub_dir);
                cui_separator(ui);
                render_about_path(ui, "快照备份目录", s->setting_backup_dir);
                cui_separator(ui);
                render_about_path(ui, "数据库", s->db_path);
            }

            cui_card(ui, .width = CUI_GROW(4), .pad = 16, .gap = 10) {
                cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                    cui_icon(ui, CUI_ICON_ACTIVITY, 17, CUI_COLOR_ACCENT_STRONG);
                    cui_heading(ui, "运行信息", 4);
                }
                render_about_value(ui, "已识别工具", tools);
                render_about_value(ui, "主仓技能", s->hub_matrix_loaded ? skills : "尚未扫描");
                render_about_value(ui, "同步后端", sync_backend_display_name(s->sync_cfg.type));
                cui_separator(ui);
                render_about_value(ui, "核心组件", "C99 · SQLite · CUI");
            }
        }

        static const struct {
            const char *title;
            const char *description;
            const char *icon;
        } principles[] = {
            { "独立的本地副本", "分发时把技能复制到各工具的本地目录。", CUI_ICON_COPY },
            { "覆盖前备份", "启用快照后，覆盖前会保存原有文件。", CUI_ICON_HISTORY },
            { "跨设备同步", "通过 Git、WebDAV 或 NFS 共享主仓版本。", ICON_SYNC },
        };

        cui_card(ui, .width = CUI_FILL, .pad = 16, .gap = 12) {
            cui_heading(ui, "设计原则", 4);
            cui_row(ui, .width = CUI_FILL, .gap = 14, .align = CUI_ALIGN_START) {
                for (size_t i = 0; i < sizeof principles / sizeof principles[0]; ++i) {
                    cui_column(ui, .width = CUI_GROW(1), .gap = 5) {
                        cui_row(ui, .gap = 7, .align = CUI_ALIGN_CENTER) {
                            cui_icon(ui, principles[i].icon, 15, CUI_COLOR_ACCENT_STRONG);
                            cui_label(ui, principles[i].title);
                        }
                        cui_text(ui, principles[i].description, .width = CUI_FILL, .size = 12,
                                 .color = CUI_COLOR_TEXT_SECONDARY);
                    }
                }
            }
        }
    }
}
