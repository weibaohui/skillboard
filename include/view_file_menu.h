#ifndef VIEW_FILE_MENU_H
#define VIEW_FILE_MENU_H

#include <cui/cui.h>
#include "app_state.h"
#include "view_file_browser.h"

/* 文件树的右键菜单项。node 为空表示右键点在树的空白处，也就是技能根目录上。 */
void render_file_context_menu(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                              const file_browser_opts_t *opts, file_node_t *node);

/* 菜单带出的重命名、新建、删除确认弹窗，在全局弹窗阶段调用。 */
void render_file_menu_dialog(cui_ctx *ui, app_state_t *s);

#endif /* VIEW_FILE_MENU_H */
