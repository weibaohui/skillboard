#include "skill_file_ops.h"
#include "file_tree.h"
#include "portability.h"

#include <assert.h>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void join_path(char *out, size_t cap, const char *parent, const char *relative) {
    assert(sync_join(out, cap, parent, relative) == 0);
}

static void write_fixture(const char *path, const char *content) {
    FILE *file = fopen(path, "wb");
    assert(file);
    assert(fputs(content, file) >= 0);
    assert(fclose(file) == 0);
}

static void make_dirs(const char *parent, const char *relative, char *out, size_t cap) {
    join_path(out, cap, parent, relative);
    ai_mkdir_p(out);
}

static bool exists(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0;
}

static bool is_directory(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static void file_matches(const char *path, const char *content) {
    FILE *file = fopen(path, "rb");
    assert(file);
    char buffer[64] = "";
    assert(fread(buffer, 1, sizeof(buffer) - 1, file) == strlen(content));
    assert(fclose(file) == 0);
    assert(strcmp(buffer, content) == 0);
}

static int count_entries(const char *path, const char *part) {
    DIR *dir = opendir(path);
    assert(dir);
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (part && !strstr(entry->d_name, part)) continue;
        count++;
    }
    closedir(dir);
    return count;
}

/* 目录里名称与 name 不分大小写相同的条目个数；这些条目的名字必须与 name 完全一致。 */
static int entries_named(const char *path, const char *name) {
    char wanted[256];
    snprintf(wanted, sizeof(wanted), "%s", name);
    for (char *p = wanted; *p; p++) *p = (char)tolower((unsigned char)*p);

    DIR *dir = opendir(path);
    assert(dir);
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        char lowered[256];
        snprintf(lowered, sizeof(lowered), "%s", entry->d_name);
        for (char *p = lowered; *p; p++) *p = (char)tolower((unsigned char)*p);
        if (strcmp(lowered, wanted) == 0) {
            count++;
            assert(strcmp(entry->d_name, name) == 0);
        }
    }
    closedir(dir);
    return count;
}

/* 取出备份目录中唯一一份快照的路径。 */
static void only_snapshot(const char *backup, char *out, size_t cap) {
    DIR *dir = opendir(backup);
    assert(dir);
    struct dirent *entry;
    int count = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        assert(++count == 1);
        assert(strlen(entry->d_name) >= 16 && entry->d_name[8] == '_' && entry->d_name[15] == '_');
        join_path(out, cap, backup, entry->d_name);
    }
    closedir(dir);
    assert(count == 1);
}

int main(void) {
    char root[] = "/tmp/skillboard-file-ops-XXXXXX";
    assert(mkdtemp(root));
    /* 备份目录跟着 HOME 走，全部落在临时目录内，不触碰真实的 ~/.skillboard。 */
    assert(ai_setenv("HOME", root) == 0);

    char skills[SYNC_PATH_CAP], skill[SYNC_PATH_CAP], alias[SYNC_PATH_CAP], guard[SYNC_PATH_CAP];
    char path[SYNC_PATH_CAP], target[SYNC_PATH_CAP], backup[SYNC_PATH_CAP], snapshot[SYNC_PATH_CAP];
    char created[SYNC_PATH_CAP];
    join_path(skills, sizeof(skills), root, ".demo/skills");
    join_path(skill, sizeof(skill), skills, "demo");
    join_path(backup, sizeof(backup), root, ".skillboard/backups");

    make_dirs(skill, "", path, sizeof(path));
    join_path(path, sizeof(path), skill, "SKILL.md");
    write_fixture(path, "demo\n");
    make_dirs(skill, "scripts/lib", path, sizeof(path));
    join_path(target, sizeof(target), path, "helper.js");
    write_fixture(target, "help\n");
    make_dirs(skill, "scripts", path, sizeof(path));
    join_path(target, sizeof(target), path, "run.sh");
    write_fixture(target, "run\n");
    join_path(target, sizeof(target), path, "notes.txt");
    write_fixture(target, "notes\n");
    make_dirs(skill, "assets", path, sizeof(path));
    join_path(target, sizeof(target), path, "logo.svg");
    write_fixture(target, "<svg/>\n");

    /* 技能内的目录链接，以及整个技能都是链接的情况，链接目标在技能目录之外。 */
    make_dirs(root, ".demo/shared", path, sizeof(path));
    join_path(target, sizeof(target), path, "keep.txt");
    write_fixture(target, "keep\n");
    join_path(path, sizeof(path), skill, "linked");
    assert(symlink("../../shared", path) == 0);
    make_dirs(root, "outside/real", path, sizeof(path));
    join_path(target, sizeof(target), path, "SKILL.md");
    write_fixture(target, "outside\n");
    join_path(alias, sizeof(alias), skills, "alias");
    assert(symlink("../../outside/real", alias) == 0);

    /* 改名：文件、文件夹、只改大小写、名字没变。 */
    assert(skill_file_rename(skill, "scripts/run.sh", "start.sh") == FILE_OP_OK);
    join_path(path, sizeof(path), skill, "scripts/run.sh");
    assert(!exists(path));
    join_path(path, sizeof(path), skill, "scripts/start.sh");
    file_matches(path, "run\n");
    assert(skill_file_rename(skill, "scripts", "bin") == FILE_OP_OK);
    join_path(path, sizeof(path), skill, "bin/lib/helper.js");
    file_matches(path, "help\n");
    assert(skill_file_rename(skill, "bin/notes.txt", "NOTES.txt") == FILE_OP_OK);
    join_path(path, sizeof(path), skill, "bin");
    assert(entries_named(path, "NOTES.txt") == 1);
    assert(skill_file_rename(skill, "bin/NOTES.txt", "NOTES.txt") == FILE_OP_OK);
    assert(entries_named(path, "NOTES.txt") == 1);

    /* 重名、带路径的名字、非法名字、改名后会从文件树里消失的名字：一律拒绝，原条目不动。 */
    assert(skill_file_rename(skill, "bin/NOTES.txt", "start.sh") == FILE_OP_EXISTS);
    assert(skill_file_rename(skill, "bin/NOTES.txt", "../escape") == FILE_OP_INVALID_NAME);
    assert(skill_file_rename(skill, "bin/NOTES.txt", "a/b") == FILE_OP_INVALID_NAME);
    assert(skill_file_rename(skill, "bin/NOTES.txt", "") == FILE_OP_INVALID_NAME);
    assert(skill_file_rename(skill, "bin/NOTES.txt", ".hidden") == FILE_OP_HIDDEN_NAME);
    assert(skill_file_rename(skill, "bin/missing.txt", "x.txt") == FILE_OP_NOT_FOUND);
    assert(skill_file_rename(skill, "nodir/NOTES.txt", "x.txt") == FILE_OP_NOT_FOUND);
    char long_name[200];
    memset(long_name, 'a', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    assert(skill_file_rename(skill, "bin/NOTES.txt", long_name) == FILE_OP_INVALID_NAME);
    join_path(path, sizeof(path), skill, "bin");
    assert(count_entries(path, NULL) == 3 && entries_named(path, "NOTES.txt") == 1);

    /* 新建：文件、文件夹、带空格的名字，以及各类拒绝。 */
    assert(skill_file_create(skill, "", "new file.md", false, created, sizeof(created)) == FILE_OP_OK);
    join_path(path, sizeof(path), skill, "new file.md");
    assert(strcmp(created, path) == 0);
    file_matches(path, "");
    assert(skill_file_create(skill, "bin", "lib", true, NULL, 0) == FILE_OP_EXISTS);
    assert(skill_file_create(skill, "bin", "pack", true, created, sizeof(created)) == FILE_OP_OK);
    assert(is_directory(created));
    assert(skill_file_create(skill, "bin/pack", "a.txt", false, created, sizeof(created)) == FILE_OP_OK);
    file_matches(created, "");
    assert(skill_file_create(skill, "", "x:y", false, NULL, 0) == FILE_OP_INVALID_NAME);
    assert(skill_file_create(skill, "", ".env", false, NULL, 0) == FILE_OP_HIDDEN_NAME);
    assert(skill_file_create(skill, "", "__pycache__", true, NULL, 0) == FILE_OP_HIDDEN_NAME);
    assert(skill_file_create(skill, "", "new file.md", true, NULL, 0) == FILE_OP_EXISTS);
    assert(skill_file_create(skill, "nodir", "a.txt", false, NULL, 0) == FILE_OP_NOT_FOUND);
    assert(skill_file_create(skill, "SKILL.md", "a.txt", false, NULL, 0) == FILE_OP_NOT_FOUND);
    assert(skill_file_check_name(skill, "", "ok.txt") == FILE_OP_OK);
    assert(skill_file_check_name(skill, "", "new file.md") == FILE_OP_EXISTS);
    join_path(path, sizeof(path), skill, "");
    assert(count_entries(path, "new file.md") == 1);

    /* 技能目录是链接，或途中的目录是链接：拒绝操作，链接目标不受影响。 */
    assert(skill_file_rename(alias, "SKILL.md", "x.md") == FILE_OP_SYMLINK);
    assert(skill_file_rename(skill, "linked/keep.txt", "gone.txt") == FILE_OP_SYMLINK);
    assert(skill_file_create(skill, "linked", "new.txt", false, NULL, 0) == FILE_OP_SYMLINK);
    assert(skill_file_create(alias, "", "new.txt", false, NULL, 0) == FILE_OP_SYMLINK);
    assert(skill_file_check_name(skill, "linked", "new.txt") == FILE_OP_SYMLINK);
    assert(skill_file_delete(skill, "linked/keep.txt", "demo") == FILE_OP_SYMLINK);
    assert(skill_file_delete(alias, "SKILL.md", "demo") == FILE_OP_SYMLINK);
    join_path(path, sizeof(path), root, ".demo/shared");
    assert(count_entries(path, NULL) == 1);
    join_path(path, sizeof(path), root, "outside/real");
    assert(count_entries(path, NULL) == 1);
    join_path(path, sizeof(path), root, "outside/real/SKILL.md");
    file_matches(path, "outside\n");

    /* 删除：条目按它在技能内的位置进入快照，技能里不复存在。 */
    assert(skill_file_delete(skill, "bin/start.sh", "demo") == FILE_OP_OK);
    join_path(path, sizeof(path), skill, "bin/start.sh");
    assert(!exists(path));
    only_snapshot(backup, snapshot, sizeof(snapshot));
    assert(strcmp(snapshot + strlen(backup) + 1 + 16, "demo_demo") == 0);
    join_path(path, sizeof(path), snapshot, "bin/start.sh");
    file_matches(path, "run\n");
    assert(count_entries(snapshot, NULL) == 1);

    /* 同一秒内再删：快照名不冲突；文件夹整个移走。 */
    assert(skill_file_delete(skill, "assets", "demo") == FILE_OP_OK);
    join_path(path, sizeof(path), skill, "assets");
    assert(!exists(path));
    assert(count_entries(backup, NULL) == 2);
    assert(skill_file_delete(skill, "bin/lib", "demo") == FILE_OP_OK);
    join_path(path, sizeof(path), skill, "bin/lib");
    assert(!exists(path));
    assert(count_entries(backup, NULL) == 3);

    /* 入口文档、带空格的名字同样可删。 */
    assert(skill_file_delete(skill, "SKILL.md", "demo") == FILE_OP_OK);
    assert(skill_file_delete(skill, "new file.md", "demo") == FILE_OP_OK);
    join_path(path, sizeof(path), skill, "SKILL.md");
    assert(!exists(path));

    /* 工具名只是快照里的标签：不合规时记为 local。 */
    assert(skill_file_delete(skill, "bin/pack/a.txt", "de/mo") == FILE_OP_OK);
    assert(count_entries(backup, "_local_demo") == 1);

    /* 目标不存在、路径不合规、技能目录不存在：拒绝。 */
    assert(skill_file_delete(skill, "missing.txt", "demo") == FILE_OP_NOT_FOUND);
    assert(skill_file_delete(skill, "bin/../NOTES.txt", "demo") == FILE_OP_INVALID_NAME);
    assert(skill_file_delete(skill, "", "demo") == FILE_OP_NOT_FOUND);
    assert(skill_file_delete("", "x", "demo") == FILE_OP_NOT_FOUND);
    assert(count_entries(backup, NULL) == 6);

    if (geteuid() != 0) {
        int before = count_entries(backup, NULL);

        /* 所在目录不可写：条目原地保留，不留下空的快照目录。 */
        join_path(path, sizeof(path), skill, "bin");
        assert(chmod(path, 0500) == 0);
        assert(skill_file_delete(skill, "bin/NOTES.txt", "demo") == FILE_OP_FAILED);
        assert(chmod(path, 0755) == 0);
        join_path(target, sizeof(target), path, "NOTES.txt");
        assert(exists(target));

        /* 备份目录不可写、快照建不出来：同样报告失败。 */
        assert(chmod(backup, 0500) == 0);
        assert(skill_file_delete(skill, "bin/NOTES.txt", "demo") == FILE_OP_FAILED);
        assert(skill_file_rename(skill, "bin/NOTES.txt", "renamed.txt") == FILE_OP_OK);
        assert(chmod(backup, 0755) == 0);
        join_path(target, sizeof(target), skill, "bin/renamed.txt");
        assert(exists(target));
        assert(count_entries(backup, NULL) == before);
    }

    /* 主仓浏览页打开的是主仓里的技能目录，任何真实目录都能作为技能目录。 */
    join_path(guard, sizeof(guard), root, "outside");
    assert(skill_file_delete(guard, "real/SKILL.md", "master") == FILE_OP_OK);
    assert(count_entries(backup, "_master_outside") == 1);

    assert(sync_remove_tree(root) == 0);
    puts("PASS: skill file ops rename/create safely and move deleted entries into snapshots");
    return 0;
}
