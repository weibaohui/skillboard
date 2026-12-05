#ifndef VIEW_FILE_BROWSER_H
#define VIEW_FILE_BROWSER_H

#include <cui/cui.h>
#include "app_state.h"
#include "skill_file_tree.h"

/* 文件浏览器的配置：左侧文件树，右侧文件预览/编辑面板。 */
typedef struct {
    const char *scope;                  /* 控件 ID 前缀，例如 "tool"、"master" */
    const char *title;                  /* 文件树标题 */
    const char *empty_hint;             /* 未选中文件时右侧面板的提示 */
    cui_size tree_width;                /* 文件树宽度，默认 220 */
    void (*on_select)(app_state_t *s);  /* 可选：选中文件后的附加处理 */
    const char *snapshot_tool;          /* 删除时快照名里记的工具名 */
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

/* 文件或它所在的文件夹改名之后，让右侧正在显示的路径跟着改，编辑中的内容保持不变。 */
void app_retarget_selected_file(app_state_t *s, const char *from_abs, const char *to_abs);

/* 文件浏览器的左右两个面板，页面需要和自己的面板混排时分别调用。 */
void render_file_browser_tree(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                              const file_browser_opts_t *opts);
void render_file_browser_pane(cui_ctx *ui, app_state_t *s, const file_browser_opts_t *opts);

/* 左树右文件的完整浏览器。 */
void render_file_browser(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                         const file_browser_opts_t *opts);

#endif /* VIEW_FILE_BROWSER_H */
