#include "skill_file_ops.h"
#include "file_preview.h"
#include "file_tree.h"
#include "hub_files.h"
#include "hub_paths.h"
#include "skill_metadata.h"
#include "portability.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>

/* 与 file_node_t.name 的容量一致，更长的名字放不进文件树。 */
#define FILE_NAME_CAP 128

/*
 * 确认从技能目录到 rel 的每一级都是真实目录，并把该目录的绝对路径写入 out。
 * 文件树会顺着目录符号链接展开，技能目录本身也可能是链接（多个工具共用一份技能时就是这样）；
 * 不拦的话，删除或重命名会落在链接指向的那份上。
 */
static file_op_result_t real_directory(const char *skill_dir, const char *rel, char *out, size_t cap) {
    struct stat st;
    if (!skill_dir || !skill_dir[0]) return FILE_OP_NOT_FOUND;
    if (lstat(skill_dir, &st) != 0) return FILE_OP_NOT_FOUND;
    if (S_ISLNK(st.st_mode)) return FILE_OP_SYMLINK;
    if (!S_ISDIR(st.st_mode)) return FILE_OP_NOT_FOUND;
    if (snprintf(out, cap, "%s", skill_dir) >= (int)cap) return FILE_OP_FAILED;

    const char *p = rel ? rel : "";
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t n = slash ? (size_t)(slash - p) : strlen(p);
        if (n == 0) {
            p = slash + 1;
            continue;
        }
        char component[FILE_NAME_CAP];
        if (n >= sizeof(component)) return FILE_OP_INVALID_NAME;
        memcpy(component, p, n);
        component[n] = '\0';
        if (!sync_valid_component(component)) return FILE_OP_INVALID_NAME;

        char next[SYNC_PATH_CAP];
        if (sync_join(next, sizeof(next), out, component) != 0) return FILE_OP_FAILED;
        if (lstat(next, &st) != 0) return FILE_OP_NOT_FOUND;
        if (S_ISLNK(st.st_mode)) return FILE_OP_SYMLINK;
        if (!S_ISDIR(st.st_mode)) return FILE_OP_NOT_FOUND;
        if (snprintf(out, cap, "%s", next) >= (int)cap) return FILE_OP_FAILED;
        if (!slash) break;
        p = slash + 1;
    }
    return FILE_OP_OK;
}

/* 现有条目：所在的目录逐级确认之后，条目本身必须还在磁盘上。 */
static file_op_result_t existing_entry(const char *skill_dir, const char *rel_path,
                                       char *out_parent, size_t parent_cap,
                                       char *out_path, size_t path_cap, const char **leaf) {
    if (!rel_path || !rel_path[0]) return FILE_OP_NOT_FOUND;
    const char *slash = strrchr(rel_path, '/');
    const char *name = slash ? slash + 1 : rel_path;
    if (!sync_valid_component(name) || strlen(name) >= FILE_NAME_CAP) return FILE_OP_INVALID_NAME;

    char parent_rel[512];
    if (strlen(rel_path) >= sizeof(parent_rel)) return FILE_OP_FAILED;
    snprintf(parent_rel, sizeof(parent_rel), "%s", rel_path);
    parent_rel[slash ? (size_t)(slash - rel_path) : 0] = '\0';

    file_op_result_t rc = real_directory(skill_dir, parent_rel, out_parent, parent_cap);
    if (rc != FILE_OP_OK) return rc;
    if (sync_join(out_path, path_cap, out_parent, name) != 0) return FILE_OP_FAILED;

    struct stat st;
    if (lstat(out_path, &st) != 0) return FILE_OP_NOT_FOUND;
    if (leaf) *leaf = name;
    return FILE_OP_OK;
}

/* 新条目（或改名后的条目）的路径：名称合法，且同一目录下没有重名。parent_abs 已经过 real_directory 确认。 */
static file_op_result_t new_entry(const char *parent_abs, const char *name, char *out_path, size_t cap) {
    if (!name || !name[0] || strlen(name) >= FILE_NAME_CAP || !sync_valid_component(name)) {
        return FILE_OP_INVALID_NAME;
    }
    if (skill_skip_name(name)) return FILE_OP_HIDDEN_NAME;
    if (sync_join(out_path, cap, parent_abs, name) != 0) return FILE_OP_FAILED;

    struct stat st;
    return lstat(out_path, &st) == 0 ? FILE_OP_EXISTS : FILE_OP_OK;
}

/* 路径的最后一段。 */
static const char *last_component(const char *path) {
    size_t len = strlen(path);
    while (len > 1 && path[len - 1] == '/') len--;
    while (len > 0 && path[len - 1] != '/') len--;
    return path + len;
}

file_op_result_t skill_file_check_name(const char *skill_dir, const char *parent_rel, const char *name) {
    char parent[SYNC_PATH_CAP], path[SYNC_PATH_CAP];
    file_op_result_t rc = real_directory(skill_dir, parent_rel, parent, sizeof(parent));
    if (rc != FILE_OP_OK) return rc;
    return new_entry(parent, name, path, sizeof(path));
}

file_op_result_t skill_file_rename(const char *skill_dir, const char *rel_path, const char *new_name) {
    char parent[SYNC_PATH_CAP], source[SYNC_PATH_CAP], target[SYNC_PATH_CAP];
    const char *name = NULL;
    file_op_result_t rc = existing_entry(skill_dir, rel_path, parent, sizeof(parent), source, sizeof(source), &name);
    if (rc != FILE_OP_OK) return rc;
    if (new_name && strcmp(name, new_name) == 0) return FILE_OP_OK;

    rc = new_entry(parent, new_name, target, sizeof(target));
    if (rc == FILE_OP_EXISTS) {
        /* 只改大小写时（notes.md → Notes.md），大小写不敏感的磁盘上新旧路径是同一个文件。 */
        struct stat old_st, new_st;
        if (lstat(source, &old_st) != 0) return FILE_OP_NOT_FOUND;
        if (lstat(target, &new_st) != 0 || old_st.st_ino == 0 ||
            old_st.st_ino != new_st.st_ino || old_st.st_dev != new_st.st_dev) return FILE_OP_EXISTS;
    } else if (rc != FILE_OP_OK) {
        return rc;
    }
    return rename(source, target) == 0 ? FILE_OP_OK : FILE_OP_FAILED;
}

file_op_result_t skill_file_create(const char *skill_dir, const char *parent_rel, const char *name,
                                   bool directory, char *out_abs, size_t cap) {
    char parent[SYNC_PATH_CAP], target[SYNC_PATH_CAP];
    file_op_result_t rc = real_directory(skill_dir, parent_rel, parent, sizeof(parent));
    if (rc != FILE_OP_OK) return rc;
    rc = new_entry(parent, name, target, sizeof(target));
    if (rc != FILE_OP_OK) return rc;

    bool ok = directory ? AI_MKDIR(target) == 0 : write_file_atomic(target, "", 0) == 0;
    if (!ok) return FILE_OP_FAILED;
    if (out_abs && cap > 0) snprintf(out_abs, cap, "%s", target);
    return FILE_OP_OK;
}

file_op_result_t skill_file_delete(const char *skill_dir, const char *rel_path, const char *tool) {
    char parent[SYNC_PATH_CAP], source[SYNC_PATH_CAP];
    file_op_result_t rc = existing_entry(skill_dir, rel_path, parent, sizeof(parent), source, sizeof(source), NULL);
    if (rc != FILE_OP_OK) return rc;

    /* 技能名取目录的最后一段；工具名只是快照里的标签，给不出合规的名字时记为 local。 */
    const char *skill = last_component(skill_dir);
    if (!sync_valid_component(skill)) return FILE_OP_FAILED;
    if (!tool || !sync_valid_component(tool)) tool = "local";

    char backup[512], snapshot[SYNC_PATH_CAP], target[SYNC_PATH_CAP];
    if (hub_init_dirs(NULL, 0, backup, sizeof(backup)) != 0 ||
        hub_snapshot_destination(backup, tool, skill, snapshot, sizeof(snapshot)) != 0 ||
        sync_join(target, sizeof(target), snapshot, rel_path) != 0) return FILE_OP_FAILED;

    rc = FILE_OP_FAILED;
    if (AI_MKDIR(snapshot) == 0) {
        /* 条目在技能内的位置原样保留：scripts/run.sh 进到快照的 scripts/run.sh。 */
        char target_parent[SYNC_PATH_CAP];
        snprintf(target_parent, sizeof(target_parent), "%s", target);
        char *leaf = strrchr(target_parent, '/');
        if (leaf) {
            *leaf = '\0';
            ai_mkdir_p(target_parent);
        }

        if (rename(source, target) == 0) rc = FILE_OP_OK;
        else if (errno == EXDEV) rc = FILE_OP_CROSS_DEVICE;
        /* 条目没移进去时不留下空的快照目录。 */
        if (rc != FILE_OP_OK) sync_remove_tree(snapshot);
    }
    return rc;
}
