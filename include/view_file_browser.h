#ifndef VIEW_FILE_BROWSER_H
#define VIEW_FILE_BROWSER_H

#include <cui/cui.h>
#include "app_state.h"
#include "skill_diff.h"
#include "skill_file_tree.h"

/* 文件树和文件浏览器的配置。 */
typedef struct {
    const char *scope;                  /* 控件 ID 前缀，例如 "tool"、"master" */
    const char *title;                  /* 文件树标题 */
    const char *empty_hint;             /* 未选中文件时右侧面板的提示 */
    cui_size tree_width;                /* 文件树宽度，默认 220 */
    void (*on_select)(app_state_t *s);  /* 可选：选中文件后的附加处理 */
    const char *snapshot_tool;          /* 删除时快照名里记的工具名 */

    /* 差异模式（diff 非空）：文件树来自差异清单，带差异徽标和汇总，按相对路径选中。 */
    const hub_skill_diff_manifest_t *diff;
    const char *diff_selected_rel;      /* 正在对比的文件，相对技能目录 */

    /* 差异模式下点击文件、右键菜单改动目录之后的处理由页面提供，不往文件面板里打开。
     * 改名时 renamed_from、renamed_to 是条目改名前后相对技能目录的路径，其余情况 renamed_from 为空。 */
    void (*on_diff_select)(app_state_t *s, const char *rel_path);
    void (*on_diff_reload)(app_state_t *s, const char *renamed_from, const char *renamed_to);
} file_browser_opts_t;

/*
 * 让文件浏览器显示一个技能目录：重建文件树，并打开入口文档（SKILL.md，否则目录中的第一个文件）。
 * directory 为空时清空文件树和文件面板。
 */
void app_show_skill_directory(app_state_t *s, file_node_t **tree, const char *directory);

/*
 * 重新读取技能目录（文件被重命名、新建或删除之后）：沿用各文件夹原来的展开状态，
 * 展开 reveal_rel 沿途的文件夹；右侧正在显示的文件已不存在时清空文件面板。
 */
void app_reload_skill_directory(app_state_t *s, file_node_t **tree, const char *reveal_rel);

/* path 是 from 本身或 from 里的条目时，把它改成 to 下对应的路径，返回是否改动。 */
bool app_retarget_path(char *path, size_t cap, const char *from, const char *to);

/* 文件或它所在的文件夹改名之后，让右侧正在显示的路径跟着改，编辑中的内容保持不变。 */
void app_retarget_selected_file(app_state_t *s, const char *from_abs, const char *to_abs);

/* skill_path 是 entry 在某个工具里的副本时返回该工具名，主仓里的技能返回 "master"。
 * 右键菜单删除条目时用它决定快照记在哪个工具名下。 */
const char *app_snapshot_tool_for(const hub_skill_entry_t *entry, const char *skill_path);

/* 文件浏览器的右侧面板。文件树用 render_skill_file_tree_component 单独画，
 * 页面需要和自己的面板混排时分别调用。 */
void render_file_browser_pane(cui_ctx *ui, app_state_t *s, const file_browser_opts_t *opts);

/* 左树右文件的完整浏览器。 */
void render_file_browser(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                         const file_browser_opts_t *opts);

#endif /* VIEW_FILE_BROWSER_H */
