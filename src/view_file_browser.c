#include "view_file_browser.h"
#include "view_file_editor.h"
#include "view_file_menu.h"
#include "view_skill_tree.h"
#include "file_tree.h"
#include "skill_metadata.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* 文件树最多向下读取的目录层数。 */
#define FILE_TREE_MAX_DEPTH 10
#define FILE_TREE_DEFAULT_WIDTH 220

/* 文件树组件只带回一个 user_data，这里把界面、页面状态、文件树和配置一并带上。 */
typedef struct {
    cui_ctx *ui;
    app_state_t *s;
    file_node_t **tree;
    const file_browser_opts_t *opts;
} file_browser_context_t;

static void on_browser_file_select(file_node_t *node, void *user_data) {
    file_browser_context_t *context = user_data;
    if (!context->s || !node || node->is_dir) return;
    app_select_skill_file(context->s, node->abs_path, node->name);
    if (context->opts->on_select) context->opts->on_select(context->s);
}

static void on_browser_context_menu(file_node_t *node, void *user_data) {
    file_browser_context_t *context = user_data;
    render_file_context_menu(context->ui, context->s, context->tree, context->opts, node);
}

void app_show_skill_directory(app_state_t *s, file_node_t **tree, const char *directory) {
    if (!s || !tree) return;
    if (*tree) {
        free_skill_file_tree(*tree);
        free(*tree);
        *tree = NULL;
    }

    if (!directory || directory[0] == '\0') {
        app_load_skill_file_force(s, NULL, "");
        return;
    }

    *tree = build_skill_file_tree(directory, "", 0, FILE_TREE_MAX_DEPTH);

    /* 默认打开技能入口文档，没有入口文档时取目录中的第一个文件。 */
    char document[SYNC_PATH_CAP + sizeof(SKILL_DOCUMENT)];
    FILE *file = NULL;
    if (sync_join(document, sizeof(document), directory, SKILL_DOCUMENT) == 0) {
        file = fopen(document, "r");
    }
    if (file) {
        fclose(file);
        app_load_skill_file_force(s, document, SKILL_DOCUMENT);
        return;
    }

    if (*tree) {
        for (int i = 0; i < (*tree)->child_count; i++) {
            const file_node_t *first = &(*tree)->children[i];
            if (!first->is_dir) {
                app_load_skill_file_force(s, first->abs_path, first->name);
                return;
            }
        }
    }
    app_load_skill_file_force(s, NULL, "");
}

/* 新树里每个文件夹的展开状态沿用旧树中同一相对路径的文件夹。 */
static void carry_expansion(const file_node_t *previous, file_node_t *fresh) {
    for (int i = 0; i < fresh->child_count; i++) {
        file_node_t *child = &fresh->children[i];
        if (!child->is_dir) continue;
        for (int j = 0; j < previous->child_count; j++) {
            const file_node_t *old = &previous->children[j];
            if (old->is_dir && strcmp(old->rel_path, child->rel_path) == 0) {
                child->is_open = old->is_open;
                carry_expansion(old, child);
                break;
            }
        }
    }
}

/* 展开 rel_path 沿途的文件夹，让新建或改名后的条目在树里看得见。 */
static void reveal_path(file_node_t *root, const char *rel_path) {
    file_node_t *dir = root;
    const char *p = rel_path;
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t n = slash ? (size_t)(slash - p) : strlen(p);
        file_node_t *next = NULL;
        for (int i = 0; i < dir->child_count && !next; i++) {
            file_node_t *child = &dir->children[i];
            if (child->is_dir && strlen(child->name) == n && strncmp(child->name, p, n) == 0) next = child;
        }
        if (!next) return;
        next->is_open = true;
        if (!slash) return;
        dir = next;
        p = slash + 1;
    }
}

void app_reload_skill_directory(app_state_t *s, file_node_t **tree, const char *reveal_rel) {
    if (!s || !tree || !*tree) return;
    file_node_t *previous = *tree;
    file_node_t *fresh = build_skill_file_tree(previous->abs_path, "", 0, FILE_TREE_MAX_DEPTH);
    if (!fresh) return;    /* 目录读不出来时保留原来的树 */

    carry_expansion(previous, fresh);
    if (reveal_rel) reveal_path(fresh, reveal_rel);
    *tree = fresh;
    free_skill_file_tree(previous);
    free(previous);

    /* 右侧正在显示的文件已经不在了（被删除，或在被删除的文件夹里）时清空文件面板。 */
    struct stat st;
    if (s->selected_file_path[0] && stat(s->selected_file_path, &st) != 0) {
        app_load_skill_file_force(s, NULL, "");
    }
}

void app_retarget_selected_file(app_state_t *s, const char *from_abs, const char *to_abs) {
    if (!s || !s->selected_file_path[0]) return;
    size_t len = strlen(from_abs);
    if (strncmp(s->selected_file_path, from_abs, len) != 0) return;
    const char *rest = s->selected_file_path + len;
    if (*rest && *rest != '/') return;

    char updated[1024];
    if (snprintf(updated, sizeof(updated), "%s%s", to_abs, rest) >= (int)sizeof(updated)) return;
    snprintf(s->selected_file_path, sizeof(s->selected_file_path), "%s", updated);
    const char *slash = strrchr(updated, '/');
    snprintf(s->selected_file_name, sizeof(s->selected_file_name), "%s", slash ? slash + 1 : updated);
}

void render_file_browser_tree(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                              const file_browser_opts_t *opts) {
    if (!opts || !tree) return;

    /* 文件树按绝对路径对应右侧正在显示的文件。 */
    skill_tree_view_opts_t tree_opts = {
        .title = opts->title,
        .selected_path = s->selected_file_path,
        .match_by_rel_path = false,
        .show_diff_badges = false,
        .show_summary_badges = false,
        .width = opts->tree_width.kind == CUI_SIZE_FIT ? CUI_PX(FILE_TREE_DEFAULT_WIDTH) : opts->tree_width,
        .on_context_menu = on_browser_context_menu,
    };
    file_browser_context_t context = { ui, s, tree, opts };
    render_skill_file_tree_component(ui, *tree, &tree_opts, on_browser_file_select, &context);
}

void render_file_browser_pane(cui_ctx *ui, app_state_t *s, const file_browser_opts_t *opts) {
    if (!opts) return;
    render_skill_file_pane(ui, s, opts->scope, opts->empty_hint);
}

void render_file_browser(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                         const file_browser_opts_t *opts) {
    if (!opts) return;
    cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 12) {
        render_file_browser_tree(ui, s, tree, opts);
        render_file_browser_pane(ui, s, opts);
    }
}
