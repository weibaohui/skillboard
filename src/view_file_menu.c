#include "view_file_menu.h"
#include "app_launcher.h"
#include "app_storage.h"
#include "file_tree.h"
#include "skill_file_ops.h"
#include "skill_metadata.h"
#include "storage_manager.h"
#include "view_file_editor.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

/* 去掉名字首尾的空白；返回空串表示没有输入。 */
static char *trimmed_name(char *name) {
    size_t len = strlen(name);
    while (len > 0 && isspace((unsigned char)name[len - 1])) name[--len] = '\0';
    size_t start = 0;
    while (name[start] && isspace((unsigned char)name[start])) start++;
    if (start) memmove(name, name + start, len - start + 1);
    return name;
}

/* 相对技能目录的路径；技能根目录本身记作“.”。 */
static const char *skill_relative(const char *rel_path) {
    return rel_path[0] ? rel_path : ".";
}

/* 路径的最后一段。 */
static const char *leaf_name(const char *rel_path) {
    const char *slash = strrchr(rel_path, '/');
    return slash ? slash + 1 : rel_path;
}

/* parent 下的条目，写成相对技能目录的路径。 */
static void join_relative(char *out, size_t cap, const char *parent, const char *name) {
    if (parent[0]) snprintf(out, cap, "%s/%s", parent, name);
    else snprintf(out, cap, "%s", name);
}

/* path 是 directory 本身，或 directory 里的条目。 */
static bool path_is_within(const char *path, const char *directory) {
    size_t len = strlen(directory);
    return strncmp(path, directory, len) == 0 && (path[len] == '\0' || path[len] == '/');
}

/* 技能目录里的条目有增减之后的收尾：刷新 Token 估算、主仓状态和存储统计。 */
static void skill_directory_changed(app_state_t *s) {
    app_refresh_active_skill_tokens(s);
    app_storage_invalidate(s);
}

static bool menu_busy(const app_state_t *s) {
    return s->hub_scan.is_scanning || s->hub_job || s->sync_is_busy || s->op_progress.active;
}

static const char *op_error_message(file_op_result_t result) {
    switch (result) {
        case FILE_OP_INVALID_NAME: return "名称为空、过长，或含有 / \\ : 和控制字符";
        case FILE_OP_HIDDEN_NAME: return "文件树不显示以 . 开头或名为 __pycache__ 的条目";
        case FILE_OP_EXISTS: return "同一目录下已有同名的文件或文件夹";
        case FILE_OP_NOT_FOUND: return "目标或它所在的目录已不存在，可能刚被其他程序改动";
        case FILE_OP_SYMLINK: return "技能目录或上级目录是符号链接，为不改动它指向的技能，未执行";
        case FILE_OP_CROSS_DEVICE: return "备份目录与技能目录不在同一磁盘，内容没有移入快照";
        default: return "操作没有完成，请检查目录权限和磁盘空间";
    }
}

/* 复制路径并提示。 */
static void copy_path(cui_ctx *ui, const char *text, const char *message) {
    cui_set_clipboard_text(ui, text);
    cui_toast(ui, message, .tone = CUI_TONE_SUCCESS);
}

static void request_file_menu(app_state_t *s, file_node_t **tree, const file_browser_opts_t *opts,
                              const file_node_t *node, file_menu_action_t action) {
    s->file_menu_action = action;
    s->file_menu_tree = tree;
    s->file_menu_on_select = opts->on_select;
    s->file_menu_diff_select = opts->on_diff_select;
    s->file_menu_diff_reload = opts->on_diff_reload;
    snprintf(s->file_menu_tool, sizeof(s->file_menu_tool), "%s", opts->snapshot_tool ? opts->snapshot_tool : "");
    s->file_menu_error[0] = '\0';
    s->file_menu_path[0] = '\0';
    s->file_menu_parent[0] = '\0';
    s->file_menu_name[0] = '\0';
    if (node) {
        snprintf(s->file_menu_path, sizeof(s->file_menu_path), "%s", node->rel_path);
        /* 新建的条目放进右键点中的文件夹；重命名和删除针对条目本身，记下它所在的文件夹。 */
        if (action == FILE_MENU_RENAME || action == FILE_MENU_DELETE) {
            size_t parent_len = (size_t)(leaf_name(node->rel_path) - node->rel_path);
            snprintf(s->file_menu_parent, sizeof(s->file_menu_parent), "%.*s",
                     parent_len ? (int)parent_len - 1 : 0, node->rel_path);
        } else {
            snprintf(s->file_menu_parent, sizeof(s->file_menu_parent), "%s", node->rel_path);
        }
        if (action == FILE_MENU_RENAME) {
            snprintf(s->file_menu_name, sizeof(s->file_menu_name), "%s", node->name);
        }
    }
    s->show_file_menu_dialog = true;
}

void render_file_context_menu(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                              const file_browser_opts_t *opts, file_node_t *node) {
    if (!s || !tree || !*tree || !opts) return;

    bool is_dir = !node || node->is_dir;
    const char *rel = node ? node->rel_path : "";
    char abs[SYNC_PATH_CAP], directory[SYNC_PATH_CAP];
    snprintf(abs, sizeof(abs), "%s", node ? node->abs_path : (*tree)->abs_path);

    /* 终端只能进入目录：右键在文件上时，进入它所在的文件夹。 */
    snprintf(directory, sizeof(directory), "%s", abs);
    if (!is_dir) {
        char *slash = strrchr(directory, '/');
        if (slash) *slash = '\0';
    }

    /* 差异树里有只在一端存在的条目：磁盘上没有这个条目时，文件管理器里定位到它所在的文件夹。 */
    struct stat st;
    bool on_disk = stat(abs, &st) == 0;

    if (cui_menu_item(ui, "复制相对路径", .icon = CUI_ICON_COPY)) {
        copy_path(ui, skill_relative(rel), "已复制相对路径");
    }
    if (cui_menu_item(ui, "复制绝对路径", .icon = CUI_ICON_LINK)) {
        copy_path(ui, abs, "已复制绝对路径");
    }
    cui_menu_separator(ui);

    if (cui_menu_item(ui, is_dir ? "在文件管理器中打开" : "在文件管理器中显示", .icon = CUI_ICON_FOLDER_OPEN)) {
        if (!app_reveal_path(on_disk ? abs : directory)) {
            cui_toast(ui, "无法打开文件管理器", .tone = CUI_TONE_WARNING);
        }
    }
    if (cui_menu_item(ui, "在终端中打开", .icon = CUI_ICON_TERMINAL)) {
        if (!app_open_terminal(directory)) {
            cui_toast(ui, "无法打开终端，系统里可能没有终端程序", .tone = CUI_TONE_WARNING);
        }
    }

    /* 新建、改名、删除会改动磁盘上的技能目录：后台任务运行期间不做，条目不在磁盘上时也无从做起。 */
    bool busy = menu_busy(s) || !on_disk;
    if (is_dir) {
        cui_menu_separator(ui);
        if (cui_menu_item(ui, "新建文件", .icon = CUI_ICON_FILE, .disabled = busy)) {
            request_file_menu(s, tree, opts, node, FILE_MENU_NEW_FILE);
        }
        if (cui_menu_item(ui, "新建文件夹", .icon = CUI_ICON_FOLDER, .disabled = busy)) {
            request_file_menu(s, tree, opts, node, FILE_MENU_NEW_FOLDER);
        }
    }
    if (node) {
        cui_menu_separator(ui);
        if (cui_menu_item(ui, "重命名", .icon = CUI_ICON_PENCIL, .disabled = busy)) {
            request_file_menu(s, tree, opts, node, FILE_MENU_RENAME);
        }
        if (cui_menu_item(ui, "删除", .icon = CUI_ICON_TRASH_2, .danger = true, .disabled = busy)) {
            request_file_menu(s, tree, opts, node, FILE_MENU_DELETE);
        }
    }
}

/* “位置”一行：技能根目录，或技能目录内的某个文件夹。 */
static void describe_location(cui_ctx *ui, const char *parent_rel) {
    if (parent_rel[0]) cui_textf(ui, "位置: %s/", parent_rel);
    else cui_text(ui, "位置: 技能根目录");
}

/* 右键菜单改动了技能目录之后刷新文件树：差异树由页面重新生成清单，文件浏览器重读目录。 */
static void reload_file_tree(app_state_t *s, const char *renamed_from, const char *renamed_to) {
    if (s->file_menu_diff_reload) {
        s->file_menu_diff_reload(s, renamed_from, renamed_to);
    } else {
        app_reload_skill_directory(s, s->file_menu_tree, renamed_to);
    }
}

/* 新建文件之后选中它：差异树切到它的差异；文件浏览器在右侧打开后，再做页面的附加处理。 */
static void select_created_file(app_state_t *s, const char *rel_path, const char *abs_path, const char *name) {
    if (s->file_menu_diff_select) {
        s->file_menu_diff_select(s, rel_path);
        return;
    }
    app_select_skill_file(s, abs_path, name);
    if (s->file_menu_on_select) s->file_menu_on_select(s);
}

static void confirm_name(cui_ctx *ui, app_state_t *s, file_menu_action_t action) {
    const char *name = trimmed_name(s->file_menu_name);
    file_node_t **tree = s->file_menu_tree;
    if (!tree || !*tree) {
        s->show_file_menu_dialog = false;
        return;
    }
    const char *skill_dir = (*tree)->abs_path;

    file_op_result_t result;
    char new_rel[512], created[SYNC_PATH_CAP];
    /* 改名的条目记下它改名前后相对技能目录的路径，让正在显示它的地方跟着改；新建的条目只有新路径。 */
    const char *renamed_from = action == FILE_MENU_RENAME ? s->file_menu_path : NULL;
    if (action == FILE_MENU_RENAME) {
        result = skill_file_rename(skill_dir, s->file_menu_path, name);
        if (result == FILE_OP_OK) {
            /* 被改名的正是右侧正在显示的文件（或它所在的文件夹）时，编辑中的内容跟着走。 */
            char old_abs[SYNC_PATH_CAP], new_abs[SYNC_PATH_CAP];
            join_relative(new_rel, sizeof(new_rel), s->file_menu_parent, name);
            snprintf(old_abs, sizeof(old_abs), "%s/%s", skill_dir, s->file_menu_path);
            snprintf(new_abs, sizeof(new_abs), "%s/%s", skill_dir, new_rel);
            app_retarget_selected_file(s, old_abs, new_abs);
        }
    } else {
        bool directory = action == FILE_MENU_NEW_FOLDER;
        result = skill_file_create(skill_dir, s->file_menu_parent, name, directory, created, sizeof(created));
        if (result == FILE_OP_OK) {
            join_relative(new_rel, sizeof(new_rel), s->file_menu_parent, name);
        }
    }
    if (result != FILE_OP_OK) {
        snprintf(s->file_menu_error, sizeof(s->file_menu_error), "%s", op_error_message(result));
        return;
    }

    s->show_file_menu_dialog = false;
    reload_file_tree(s, renamed_from, new_rel);
    skill_directory_changed(s);

    if (action == FILE_MENU_NEW_FILE) {
        /* 新文件直接选中；文件浏览器里当前文件有未保存的修改时，由切换文件的确认框来处理。 */
        select_created_file(s, new_rel, created, name);
        cui_toast(ui, "已新建文件", .tone = CUI_TONE_SUCCESS);
    } else if (action == FILE_MENU_NEW_FOLDER) {
        cui_toast(ui, "已新建文件夹", .tone = CUI_TONE_SUCCESS);
    } else {
        cui_toast(ui, "已重命名", .tone = CUI_TONE_SUCCESS);
    }
}

static void render_name_dialog(cui_ctx *ui, app_state_t *s, file_menu_action_t action) {
    bool rename = action == FILE_MENU_RENAME;
    bool directory = action == FILE_MENU_NEW_FOLDER;
    const char *title = rename ? "重命名" : directory ? "新建文件夹" : "新建文件";
    bool entry_document = rename && !s->file_menu_parent[0] && strcmp(s->file_menu_path, SKILL_DOCUMENT) == 0;

    cui_dialog(ui, title, &s->show_file_menu_dialog, .width = 480) {
        cui_column(ui, .width = CUI_FILL, .gap = 12) {
            if (rename) {
                cui_textf(ui, "原名称: %s", leaf_name(s->file_menu_path));
            }
            describe_location(ui, s->file_menu_parent);

            if (entry_document) {
                cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                    cui_icon(ui, CUI_ICON_TRIANGLE_ALERT, 14, CUI_COLOR_WARNING);
                    cui_text(ui, "这是技能的入口文档，改名后该技能可能无法被识别", .size = 12, .color = CUI_COLOR_WARNING);
                }
            }

            int result = cui_input(ui, "file_menu_name", s->file_menu_name, sizeof(s->file_menu_name),
                                   .autofocus = true,
                                   .placeholder = directory ? "文件夹名称" : "文件名",
                                   .error = s->file_menu_error[0] ? s->file_menu_error : NULL);
            if (result & CUI_SUBMITTED) confirm_name(ui, s, action);

            cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_END, .gap = 8) {
                if (cui_button(ui, "取消", .variant = CUI_BUTTON_SECONDARY)) {
                    s->show_file_menu_dialog = false;
                }
                if (cui_button(ui, "确定", .variant = CUI_BUTTON_PRIMARY)) {
                    confirm_name(ui, s, action);
                }
            }
        }
    }
}

static const char *delete_failure_message(file_op_result_t result) {
    switch (result) {
        case FILE_OP_CROSS_DEVICE: return "备份目录与技能目录不在同一磁盘，未删除";
        case FILE_OP_SYMLINK: return "技能目录或上级目录是符号链接，未删除";
        case FILE_OP_NOT_FOUND: return "目标已不存在，可能刚被其他程序改动";
        default: return "删除未完成，请检查目录权限";
    }
}

static void render_delete_dialog(cui_ctx *ui, app_state_t *s) {
    file_node_t **tree = s->file_menu_tree;
    if (!tree || !*tree) {
        s->show_file_menu_dialog = false;
        return;
    }

    char abs[SYNC_PATH_CAP];
    snprintf(abs, sizeof(abs), "%s/%s", (*tree)->abs_path, s->file_menu_path);
    struct stat st;
    bool is_dir = stat(abs, &st) == 0 && S_ISDIR(st.st_mode);
    bool entry_document = !s->file_menu_parent[0] && strcmp(s->file_menu_path, SKILL_DOCUMENT) == 0;
    /* 右侧正在编辑的文件在要删除的范围之内时，未保存的修改会随之丢失。 */
    bool unsaved = s->selected_file_dirty && path_is_within(s->selected_file_path, abs);
    bool busy = menu_busy(s);
    const char *backup = s->setting_backup_dir[0] ? s->setting_backup_dir : STORAGE_DEFAULT_BACKUP;

    cui_dialog(ui, "删除", &s->show_file_menu_dialog, .width = 540) {
        cui_column(ui, .width = CUI_FILL, .gap = 14) {
            /* 1. Warning Box */
            cui_box(ui, .width = CUI_FILL, .radius = 6, .pad = 12, .gap = 8,
                    .bg = cui_alpha(cui_color_of(ui, CUI_COLOR_DANGER), 0.08f),
                    .border = 1, .border_color = cui_alpha(cui_color_of(ui, CUI_COLOR_DANGER), 0.35f)) {
                cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
                    cui_icon(ui, CUI_ICON_TRIANGLE_ALERT, 22, CUI_COLOR_DANGER);
                    cui_column(ui, .gap = 2) {
                        char prompt[192];
                        snprintf(prompt, sizeof(prompt), "确认删除【%s】？", leaf_name(s->file_menu_path));
                        cui_heading(ui, prompt, 4);
                        cui_text(ui, is_dir ? "这是一个文件夹，其中的全部内容会一起删除。" : "该文件将被删除。",
                                 .size = 12, .color = CUI_COLOR_DANGER);
                    }
                }
            }

            /* 2. Path details */
            cui_column(ui, .gap = 4) {
                describe_location(ui, s->file_menu_parent);
                cui_textf(ui, "路径: %s", abs);
                cui_tooltip(ui, abs);
                if (entry_document) {
                    cui_text(ui, "这是技能的入口文档，删除后该技能可能无法被识别。",
                             .size = 12, .color = CUI_COLOR_WARNING);
                }
                if (unsaved) {
                    cui_text(ui, "右侧正在编辑这个文件，未保存的修改会一起丢失。",
                             .size = 12, .color = CUI_COLOR_WARNING);
                }
            }

            /* 3. Safety Notice */
            cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                cui_icon(ui, CUI_ICON_SHIELD, 14, CUI_COLOR_TEXT_MUTED);
                cui_text(ui, "安全保障：删除的内容会移入快照，可在「同步管理」页的「本地存储」找回",
                         .size = 11, .color = CUI_COLOR_TEXT_MUTED);
            }
            cui_textf(ui, "快照目录: %s", backup);

            cui_separator(ui);

            /* 4. Action Buttons */
            cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_END, .gap = 8) {
                if (cui_button(ui, "取消", .variant = CUI_BUTTON_SECONDARY)) {
                    s->show_file_menu_dialog = false;
                }
                if (cui_button(ui, "确认删除", .variant = CUI_BUTTON_DANGER, .icon = CUI_ICON_TRASH_2,
                               .disabled = busy)) {
                    s->show_file_menu_dialog = false;
                    file_op_result_t result = skill_file_delete((*tree)->abs_path, s->file_menu_path,
                                                                s->file_menu_tool);
                    if (result != FILE_OP_OK) {
                        cui_toast(ui, delete_failure_message(result), .tone = CUI_TONE_WARNING);
                    } else {
                        reload_file_tree(s, NULL, NULL);
                        skill_directory_changed(s);
                        cui_toast(ui, "已删除，内容已移入快照", .tone = CUI_TONE_SUCCESS);
                    }
                }
            }
        }
    }
}

void render_file_menu_dialog(cui_ctx *ui, app_state_t *s) {
    if (!s || !s->show_file_menu_dialog) return;
    if (s->file_menu_action == FILE_MENU_DELETE) {
        render_delete_dialog(ui, s);
    } else {
        render_name_dialog(ui, s, (file_menu_action_t)s->file_menu_action);
    }
}
