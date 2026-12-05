#ifndef SKILL_FILE_OPS_H
#define SKILL_FILE_OPS_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    FILE_OP_OK = 0,
    FILE_OP_INVALID_NAME,   /* 名称为空、过长，或含有不能做文件名的字符 */
    FILE_OP_HIDDEN_NAME,    /* 文件树不显示这类条目（以 . 开头、__pycache__），起这个名字之后在树里找不到它 */
    FILE_OP_EXISTS,         /* 同一目录下已有同名条目 */
    FILE_OP_NOT_FOUND,      /* 目标或它所在的目录已经不存在 */
    FILE_OP_SYMLINK,        /* 技能目录或途中的某一级目录是符号链接 */
    FILE_OP_CROSS_DEVICE,   /* 备份目录与技能目录不在同一磁盘，条目移不进快照 */
    FILE_OP_FAILED          /* 权限、磁盘空间等其他原因 */
} file_op_result_t;

/* 名称能否用作 skill_dir 下 parent_rel 目录中的新条目（或改名后的名字）。 */
file_op_result_t skill_file_check_name(const char *skill_dir, const char *parent_rel, const char *name);

/* 改名：只在原目录内进行，new_name 是不带路径的条目名。 */
file_op_result_t skill_file_rename(const char *skill_dir, const char *rel_path, const char *new_name);

/* 在 parent_rel 下新建空文件或文件夹，成功时新条目的绝对路径写入 out_abs。 */
file_op_result_t skill_file_create(const char *skill_dir, const char *parent_rel, const char *name,
                                   bool directory, char *out_abs, size_t cap);

/*
 * 删除条目：移入快照 <备份目录>/<时间>_<tool>_<技能名>/<相对路径>，之后可在「存储管理」页找回。
 * 快照目录建好之前原条目不动，移不进去时原样保留。
 */
file_op_result_t skill_file_delete(const char *skill_dir, const char *rel_path, const char *tool);

#endif /* SKILL_FILE_OPS_H */
