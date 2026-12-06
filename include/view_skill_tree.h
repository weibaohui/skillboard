#ifndef VIEW_SKILL_TREE_H
#define VIEW_SKILL_TREE_H

#include <cui/cui.h>
#include <stdbool.h>
#include "skill_scanner.h"
#include "app_state.h"
#include "view_file_browser.h"

/*
 * Builds a hierarchical file_node_t tree from a flat hub_skill_diff_manifest_t.
 * Bubble-up diff lines and statuses to directory nodes.
 * Returns the root node (must be freed with free_skill_file_tree + free).
 */
file_node_t *build_tree_from_diff_manifest(const hub_skill_diff_manifest_t *manifest,
                                           const char *master_base_path,
                                           const char *tool_base_path);

/*
 * 技能目录树控件：所有页面上的技能文件树都画在这里，点击选中文件和右键菜单是自带的。
 * 差异清单建的树在 opts->diff 里给出清单；页面不要另外画文件树。
 */
void render_skill_file_tree_component(cui_ctx *ui, app_state_t *s, file_node_t **tree,
                                      const file_browser_opts_t *opts);

#endif /* VIEW_SKILL_TREE_H */
