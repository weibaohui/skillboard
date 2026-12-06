#include "view_skill_tree.h"
#include "file_preview.h"
#include "view_file_editor.h"
#include "view_file_menu.h"
#include "cui_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------- Tree Builder from Diff Manifest -------------------- */

static file_node_t *get_or_create_child_dir(file_node_t *parent, const char *dname, const char *rel_path, const char *base_path) {
    for (int i = 0; i < parent->child_count; i++) {
        if (parent->children[i].is_dir && strcmp(parent->children[i].name, dname) == 0) {
            return &parent->children[i];
        }
    }

    file_node_t *new_children = (file_node_t *)realloc(parent->children, sizeof(file_node_t) * (parent->child_count + 1));
    if (!new_children) return NULL;
    parent->children = new_children;

    file_node_t *child = &parent->children[parent->child_count++];
    memset(child, 0, sizeof(file_node_t));
    strncpy(child->name, dname, sizeof(child->name) - 1);
    strncpy(child->rel_path, rel_path, sizeof(child->rel_path) - 1);
    if (base_path && base_path[0] != '\0') {
        snprintf(child->abs_path, sizeof(child->abs_path), "%s/%s", base_path, rel_path);
    }
    child->is_dir = true;
    child->is_open = true; /* Folders open by default */
    child->has_diff_info = true;
    child->diff_status = 0;
    return child;
}

static void bubble_up_diff_info(file_node_t *node) {
    if (!node || !node->is_dir) return;

    for (int i = 0; i < node->child_count; i++) {
        if (node->children[i].is_dir) {
            bubble_up_diff_info(&node->children[i]);
        }
        node->added_lines += node->children[i].added_lines;
        node->removed_lines += node->children[i].removed_lines;
        if (node->children[i].diff_status != 0 && node->diff_status == 0) {
            node->diff_status = node->children[i].diff_status;
        }
    }
}

static int compare_tree_nodes(const void *a, const void *b) {
    const file_node_t *na = (const file_node_t *)a;
    const file_node_t *nb = (const file_node_t *)b;

    /* SKILL.md always at the top */
    if (strcmp(na->name, "SKILL.md") == 0) return -1;
    if (strcmp(nb->name, "SKILL.md") == 0) return 1;

    /* Folders before files */
    if (na->is_dir != nb->is_dir) {
        return na->is_dir ? -1 : 1;
    }

    return strcmp(na->name, nb->name);
}

static void sort_tree_recursive(file_node_t *node) {
    if (!node || !node->is_dir || node->child_count <= 1) return;
    qsort(node->children, node->child_count, sizeof(file_node_t), compare_tree_nodes);
    for (int i = 0; i < node->child_count; i++) {
        if (node->children[i].is_dir) {
            sort_tree_recursive(&node->children[i]);
        }
    }
}

file_node_t *build_tree_from_diff_manifest(const hub_skill_diff_manifest_t *manifest,
                                           const char *master_base_path,
                                           const char *tool_base_path) {
    if (!manifest) return NULL;

    file_node_t *root = (file_node_t *)calloc(1, sizeof(file_node_t));
    if (!root) return NULL;

    strncpy(root->name, manifest->skill_name, sizeof(root->name) - 1);
    root->is_dir = true;
    root->is_open = true;
    root->has_diff_info = true;

    const char *base = (tool_base_path && tool_base_path[0] != '\0') ? tool_base_path : master_base_path;
    if (base && base[0] != '\0') {
        strncpy(root->abs_path, base, sizeof(root->abs_path) - 1);
    }

    for (int i = 0; i < manifest->count; i++) {
        const hub_diff_file_item_t *item = &manifest->items[i];

        char temp[512];
        strncpy(temp, item->rel_path, sizeof(temp) - 1);
        temp[sizeof(temp) - 1] = '\0';

        char *curr = temp;
        char *slash;
        file_node_t *cur_dir = root;
        char cur_rel[512] = "";

        while ((slash = strchr(curr, '/')) != NULL) {
            *slash = '\0';
            if (cur_rel[0] != '\0') {
                strncat(cur_rel, "/", sizeof(cur_rel) - strlen(cur_rel) - 1);
            }
            strncat(cur_rel, curr, sizeof(cur_rel) - strlen(cur_rel) - 1);

            cur_dir = get_or_create_child_dir(cur_dir, curr, cur_rel, base);
            if (!cur_dir) break;

            curr = slash + 1;
        }

        if (!cur_dir) continue;

        /* Append file leaf to cur_dir */
        file_node_t *new_children = (file_node_t *)realloc(cur_dir->children, sizeof(file_node_t) * (cur_dir->child_count + 1));
        if (!new_children) continue;
        cur_dir->children = new_children;

        file_node_t *leaf = &cur_dir->children[cur_dir->child_count++];
        memset(leaf, 0, sizeof(file_node_t));
        strncpy(leaf->name, curr, sizeof(leaf->name) - 1);
        strncpy(leaf->rel_path, item->rel_path, sizeof(leaf->rel_path) - 1);
        if (base && base[0] != '\0') {
            snprintf(leaf->abs_path, sizeof(leaf->abs_path), "%s/%s", base, leaf->rel_path);
        }
        leaf->is_dir = false;
        leaf->is_open = false;
        leaf->size = item->tool_size ? item->tool_size : item->master_size;
        leaf->has_diff_info = true;
        leaf->diff_status = (int)item->status;
        leaf->added_lines = item->added_lines;
        leaf->removed_lines = item->removed_lines;
    }

    bubble_up_diff_info(root);
    sort_tree_recursive(root);

    return root;
}

/* -------------------- Unified Tree Component Renderer -------------------- */

static const char *get_file_node_icon(const char *name) {
    if (!name) return CUI_ICON_FILE;
    if (is_preview_image(name) || is_svg_file(name)) return CUI_ICON_IMAGE;
    if (strstr(name, ".md") || strstr(name, ".markdown")) {
        return CUI_ICON_BOOKMARK;
    }
    if (strstr(name, ".py") || strstr(name, ".sh") ||
        strstr(name, ".bash") || strstr(name, ".zsh") ||
        strstr(name, ".c") || strstr(name, ".h") ||
        strstr(name, ".js") || strstr(name, ".ts") ||
        strstr(name, ".json") || strstr(name, ".html")) {
        return CUI_ICON_CODE;
    }
    return CUI_ICON_FILE_TEXT;
}

/* 递归画树时每层都要带的东西。 */
typedef struct {
    cui_ctx *ui;
    app_state_t *s;
    file_node_t **tree;
    const file_browser_opts_t *opts;
} tree_draw_t;

/* 点击文件：差异树交给页面的处理；文件浏览器在右侧文件面板中打开，再做页面的附加处理。 */
static void select_tree_file(const tree_draw_t *draw, file_node_t *node) {
    const file_browser_opts_t *opts = draw->opts;
    if (opts->diff) {
        if (opts->on_diff_select) opts->on_diff_select(draw->s, node->rel_path);
        return;
    }
    app_select_skill_file(draw->s, node->abs_path, node->name);
    if (opts->on_select) opts->on_select(draw->s);
}

/* 把右键菜单挂在 row 这一行上。菜单的 ID 取节点的相对路径，每个节点各有一份菜单状态。 */
static void node_context_menu(const tree_draw_t *draw, file_node_t *node, cui_id row) {
    cui_ctx *ui = draw->ui;
    ui->last_id = row;
    cui_context_menu(ui, node->rel_path[0] ? node->rel_path : node->name) {
        render_file_context_menu(ui, draw->s, draw->tree, draw->opts, node);
    }
}

static void render_tree_node(const tree_draw_t *draw, file_node_t *node, int depth) {
    cui_ctx *ui = draw->ui;
    const file_browser_opts_t *opts = draw->opts;
    if (!node) return;

    if (node->is_dir) {
        cui_id id = cui_make_id(ui, node->rel_path[0] ? node->rel_path : node->name) ^ 0xD120u;
        cui_interact r = cui__interact(ui, id, CUI_IF_FOCUSABLE);

        int row = cui__node_new(ui, id);
        cui_node *rn = &ui->nodes[row];
        rn->dir = CUI_ROW;
        rn->gap = 6;
        rn->align = CUI_ALIGN_CENTER;
        rn->w = CUI_FILL;
        rn->h = CUI_PX(26);
        rn->pad[0] = 0;
        rn->pad[2] = 0;
        rn->pad[1] = 8.0f;
        rn->pad[3] = 6.0f + 14.0f * (float)depth;
        rn->radius = CUI_CORNERS(4.0f);
        rn->bg = r.hovered ? CUI_C(ui, HOVER) : cui__rgba(0, 0, 0, 0);
        cui__mark_interactive(ui, row, CUI_IF_FOCUSABLE);
        if (r.hovered) cui__set_cursor(ui, CUI_CURSOR_HAND);
        cui__open(ui, row);

        /* Folder chevron */
        cui_icon(ui, node->is_open ? CUI_ICON_CHEVRON_DOWN : CUI_ICON_CHEVRON_RIGHT, 12, CUI_COLOR_TEXT_MUTED);

        /* Folder icon */
        cui_icon(ui, node->is_open ? CUI_ICON_FOLDER_OPEN : CUI_ICON_FOLDER, 14, CUI_COLOR_ACCENT);

        /* Folder name */
        cui_text(ui, node->name, .font = CUI_FONT_MEDIUM, .size = 11, .color = CUI_COLOR_FOREGROUND);

        cui_spacer(ui);

        /* Trailing Diff Indicator for Folders (crisp text, no capsule/badge) */
        if (opts->diff && node->has_diff_info) {
            if (node->added_lines > 0 || node->removed_lines > 0) {
                cui_row(ui, .gap = 4, .align = CUI_ALIGN_CENTER) {
                    if (node->added_lines > 0) {
                        char a_buf[24];
                        snprintf(a_buf, sizeof(a_buf), "+%d", node->added_lines);
                        cui_text(ui, a_buf, .color = CUI_COLOR_SUCCESS, .size = 10, .font = CUI_FONT_MONO);
                    }
                    if (node->removed_lines > 0) {
                        char r_buf[24];
                        snprintf(r_buf, sizeof(r_buf), "-%d", node->removed_lines);
                        cui_text(ui, r_buf, .color = CUI_COLOR_DANGER, .size = 10, .font = CUI_FONT_MONO);
                    }
                }
            }
        }

        cui__close(ui);

        if (r.clicked) {
            node->is_open = !node->is_open;
        }
        node_context_menu(draw, node, id);

        if (node->is_open) {
            for (int i = 0; i < node->child_count; i++) {
                render_tree_node(draw, &node->children[i], depth + 1);
            }
        }

    } else {
        /* File Leaf Node */
        cui_id id = cui_make_id(ui, node->rel_path[0] ? node->rel_path : node->name) ^ 0xF17Eu;
        cui_interact r = cui__interact(ui, id, CUI_IF_FOCUSABLE);

        /* 差异树按相对路径、文件浏览器按绝对路径对应正在显示的文件。 */
        const char *selected_path = opts->diff ? opts->diff_selected_rel : draw->s->selected_file_path;
        bool is_selected = false;
        if (selected_path && selected_path[0] != '\0') {
            if (opts->diff) {
                is_selected = (strcmp(selected_path, node->rel_path) == 0);
            } else {
                is_selected = (strcmp(selected_path, node->abs_path) == 0);
            }
        }

        int row = cui__node_new(ui, id);
        cui_node *rn = &ui->nodes[row];
        rn->dir = CUI_ROW;
        rn->gap = 6;
        rn->align = CUI_ALIGN_CENTER;
        rn->w = CUI_FILL;
        rn->h = CUI_PX(26);
        rn->pad[0] = 0;
        rn->pad[2] = 0;
        rn->pad[1] = 8.0f;
        rn->pad[3] = 6.0f + 14.0f * (float)depth;
        rn->radius = CUI_CORNERS(4.0f);
        rn->bg = is_selected ? CUI_C(ui, ACTIVE) : (r.hovered ? CUI_C(ui, HOVER) : cui__rgba(0, 0, 0, 0));
        cui__mark_interactive(ui, row, CUI_IF_FOCUSABLE);
        if (r.hovered) cui__set_cursor(ui, CUI_CURSOR_HAND);
        cui__open(ui, row);

        /* Indent compensation for folder chevron */
        cui_gap(ui, 12);

        /* File icon */
        const char *icon = get_file_node_icon(node->name);
        cui_icon(ui, icon, 13, is_selected ? CUI_COLOR_ACCENT : CUI_COLOR_FOREGROUND);

        /* File name */
        cui_color name_color = is_selected ? CUI_COLOR_ACCENT : CUI_COLOR_FOREGROUND;
        if (!is_selected && opts->diff && node->has_diff_info) {
            if (node->diff_status == 2 /* ADDED */) {
                name_color = CUI_COLOR_SUCCESS;
            } else if (node->diff_status == 3 /* DELETED */) {
                name_color = CUI_COLOR_DANGER;
            }
        }
        cui_text(ui, node->name, .size = 11,
                 .font = is_selected ? CUI_FONT_MEDIUM : CUI_FONT_BODY,
                 .color = name_color);

        cui_spacer(ui);

        /* Trailing Diff Indicator for Files (clean text, no capsule/badge) */
        if (opts->diff && node->has_diff_info) {
            if (node->diff_status == 1 /* MODIFIED */) {
                cui_row(ui, .gap = 4, .align = CUI_ALIGN_CENTER) {
                    if (node->added_lines > 0) {
                        char a_buf[24];
                        snprintf(a_buf, sizeof(a_buf), "+%d", node->added_lines);
                        cui_text(ui, a_buf, .color = CUI_COLOR_SUCCESS, .size = 10, .font = CUI_FONT_MONO);
                    }
                    if (node->removed_lines > 0) {
                        char r_buf[24];
                        snprintf(r_buf, sizeof(r_buf), "-%d", node->removed_lines);
                        cui_text(ui, r_buf, .color = CUI_COLOR_DANGER, .size = 10, .font = CUI_FONT_MONO);
                    }
                    if (node->added_lines == 0 && node->removed_lines == 0) {
                        cui_text(ui, "M", .color = CUI_COLOR_WARNING, .size = 10, .font = CUI_FONT_MEDIUM);
                    }
                }
            } else if (node->diff_status == 2 /* ADDED */) {
                if (node->added_lines > 0) {
                    char a_buf[24];
                    snprintf(a_buf, sizeof(a_buf), "+%d", node->added_lines);
                    cui_text(ui, a_buf, .color = CUI_COLOR_SUCCESS, .size = 10, .font = CUI_FONT_MONO);
                } else {
                    cui_text(ui, "A", .color = CUI_COLOR_SUCCESS, .size = 10, .font = CUI_FONT_MEDIUM);
                }
            } else if (node->diff_status == 3 /* DELETED */) {
                if (node->removed_lines > 0) {
                    char r_buf[24];
                    snprintf(r_buf, sizeof(r_buf), "-%d", node->removed_lines);
                    cui_text(ui, r_buf, .color = CUI_COLOR_DANGER, .size = 10, .font = CUI_FONT_MONO);
                } else {
                    cui_text(ui, "D", .color = CUI_COLOR_DANGER, .size = 10, .font = CUI_FONT_MEDIUM);
                }
            }
            /* Note: when diff_status == 0 (UNCHANGED), render NOTHING! Clean! */
        }

        cui__close(ui);

        if (r.clicked) {
            select_tree_file(draw, node);
        }
        node_context_menu(draw, node, id);
    }
}

/* 文件树控件的默认宽度。 */
#define SKILL_TREE_DEFAULT_WIDTH 220

void render_skill_file_tree_component(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                                      const file_browser_opts_t *opts) {
    if (!opts || !tree) return;
    file_node_t *root = *tree;
    tree_draw_t draw = { ui, s, tree, opts };

    cui_size width = opts->tree_width.kind == CUI_SIZE_FIT ? CUI_PX(SKILL_TREE_DEFAULT_WIDTH) : opts->tree_width;
    cui_card(ui, .width = width, .height = CUI_FILL, .pad = 8, .gap = 6) {
        /* 1. Header */
        cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
            cui_icon(ui, CUI_ICON_FOLDER_OPEN, 15, CUI_COLOR_ACCENT);
            cui_label(ui, opts->title ? opts->title : "文件树");
        }

        /* 2. 差异汇总，只有差异树有 */
        if (opts->diff) {
            const hub_skill_diff_manifest_t *diff = opts->diff;
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                if (diff->modified_count > 0) {
                    char m_buf[32];
                    snprintf(m_buf, sizeof(m_buf), "%d 改动", diff->modified_count);
                    cui_text(ui, m_buf, .color = CUI_COLOR_WARNING, .size = 11, .font = CUI_FONT_MEDIUM);
                }
                if (diff->added_count > 0) {
                    char a_buf[32];
                    snprintf(a_buf, sizeof(a_buf), "%d 新增", diff->added_count);
                    cui_text(ui, a_buf, .color = CUI_COLOR_SUCCESS, .size = 11, .font = CUI_FONT_MEDIUM);
                }
                if (diff->deleted_count > 0) {
                    char d_buf[32];
                    snprintf(d_buf, sizeof(d_buf), "%d 缺失", diff->deleted_count);
                    cui_text(ui, d_buf, .color = CUI_COLOR_DANGER, .size = 11, .font = CUI_FONT_MEDIUM);
                }
                if (diff->total_added_lines > 0 || diff->total_removed_lines > 0) {
                    char l_buf[48];
                    snprintf(l_buf, sizeof(l_buf), "+%d / -%d 行",
                             diff->total_added_lines, diff->total_removed_lines);
                    cui_text(ui, l_buf, .color = CUI_COLOR_ACCENT, .size = 11, .font = CUI_FONT_MEDIUM);
                }
                if (diff->modified_count == 0 &&
                    diff->added_count == 0 &&
                    diff->deleted_count == 0 &&
                    diff->count > 0) {
                    cui_text(ui, "全文件一致", .color = CUI_COLOR_SUCCESS, .size = 11, .font = CUI_FONT_MEDIUM);
                }
            }
            cui_separator(ui);
        }

        /* 3. 可滚动的树 */
        cui_id body = cui_make_id(ui, "skill_tree_body");
        cui_scroll(ui, .id = "skill_tree_scroll_area", .width = CUI_FILL, .height = CUI_FILL) {
            /* 树的空白处是一整块交互区域：右键点在条目下面时，打开技能根目录的菜单。 */
            int area = cui__node_new(ui, body);
            cui_node *an = &ui->nodes[area];
            an->dir = CUI_COLUMN;
            an->w = CUI_FILL;
            an->h = CUI_FILL;
            an->bg = cui__rgba(0, 0, 0, 0);
            cui__mark_interactive(ui, area, 0);
            cui__open(ui, area);

            if (root && root->child_count > 0) {
                cui_column(ui, .width = CUI_FILL, .gap = 1) {
                    for (int i = 0; i < root->child_count; i++) {
                        render_tree_node(&draw, &root->children[i], 0);
                    }
                }
            } else {
                cui_column(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER,
                           .justify = CUI_JUSTIFY_CENTER) {
                    cui_gap(ui, 40);
                    cui_muted(ui, "当前技能目录下无文件");
                }
            }
            cui__close(ui);
        }

        ui->last_id = body;
        cui_context_menu(ui, "skill_tree_root_menu") {
            render_file_context_menu(ui, s, tree, opts, NULL);
        }
    }
}
