#include "app_update.h"
#include "app_task.h"
#include "curl_process.h"
#include "db.h"
#include "file_tree.h"
#include "portability.h"
#include "update_parse.h"
#include <cui/cui_app.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__APPLE__)
#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#include <winhttp.h>
#endif

#define UPDATE_REPO "weibaohui/skillboard"
#define UPDATE_RELEASES_URL "https://github.com/" UPDATE_REPO "/releases/latest"
#define UPDATE_API_URL "https://api.github.com/repos/" UPDATE_REPO "/releases/latest"
#define UPDATE_BODY_LIMIT (256 * 1024)
#define UPDATE_STARTUP_DELAY 15         /* 启动后推迟检查，避开启动时的扫描 */
#define UPDATE_INTERVAL (24 * 60 * 60)  /* 两次检查成功的最短间隔 */
#define UPDATE_RETRY (60 * 60)          /* 检查失败后的重试间隔 */
#define UPDATE_POLL_SECONDS 0.5f        /* 检查期间收回结果的轮询间隔 */

struct app_update_job {
    app_task_t task;
    bool manual;                /* 用户点击触发，失败时给出提示 */
    int status;                 /* update_status_t，工作线程写入，join 后读取 */
    char latest[32];
    char url[256];
};

/* -------------------- 系统代理 -------------------- */

/* 代理地址只接受常见字符，避免把异常内容写进 curl 配置。 */
static bool proxy_text_is_simple(const char *text) {
    if (!text[0]) return false;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (!isalnum(*p) && !strchr(".:/[]-_", *p)) return false;
    }
    return true;
}

#if defined(__APPLE__)

static bool system_proxy_enabled(CFDictionaryRef settings, CFStringRef key) {
    CFTypeRef value = CFDictionaryGetValue(settings, key);
    if (!value) return false;
    if (CFGetTypeID(value) == CFBooleanGetTypeID()) return CFBooleanGetValue(value);
    if (CFGetTypeID(value) == CFNumberGetTypeID()) {
        int enabled = 0;
        return CFNumberGetValue(value, kCFNumberIntType, &enabled) && enabled != 0;
    }
    return false;
}

static bool system_proxy_host(CFDictionaryRef settings, CFStringRef host_key, CFStringRef port_key,
                              const char *scheme, char *out, size_t cap) {
    CFTypeRef host = CFDictionaryGetValue(settings, host_key);
    CFTypeRef port = CFDictionaryGetValue(settings, port_key);
    if (!host || CFGetTypeID(host) != CFStringGetTypeID()) return false;
    char name[256];
    if (!CFStringGetCString(host, name, sizeof(name), kCFStringEncodingUTF8) || !proxy_text_is_simple(name))
        return false;
    int number = 0;
    if (port && CFGetTypeID(port) == CFNumberGetTypeID()) CFNumberGetValue(port, kCFNumberIntType, &number);
    if (number <= 0 || number > 65535) return false;
    /* IPv6 字面量要用方括号包起来 */
    if (strchr(name, ':')) snprintf(out, cap, "%s[%s]:%d", scheme, name, number);
    else snprintf(out, cap, "%s%s:%d", scheme, name, number);
    return true;
}

/* 依次尝试 HTTPS、HTTP 和 SOCKS 设置；自动配置（PAC）无法交给 curl。 */
static bool system_proxy(char *out, size_t cap) {
    CFDictionaryRef settings = CFNetworkCopySystemProxySettings();
    if (!settings) return false;
    bool found = false;
    if (system_proxy_enabled(settings, kCFNetworkProxiesHTTPSEnable))
        found = system_proxy_host(settings, kCFNetworkProxiesHTTPSProxy, kCFNetworkProxiesHTTPSPort,
                                  "http://", out, cap);
    if (!found && system_proxy_enabled(settings, kCFNetworkProxiesHTTPEnable))
        found = system_proxy_host(settings, kCFNetworkProxiesHTTPProxy, kCFNetworkProxiesHTTPPort,
                                  "http://", out, cap);
    if (!found && system_proxy_enabled(settings, kCFNetworkProxiesSOCKSEnable))
        found = system_proxy_host(settings, kCFNetworkProxiesSOCKSProxy, kCFNetworkProxiesSOCKSPort,
                                  "socks5h://", out, cap);
    CFRelease(settings);
    return found;
}

#elif defined(_WIN32)

/* 去掉首尾空白并补全协议头；socks 代理的域名解析也交给代理完成。 */
static bool format_proxy(const char *value, size_t len, const char *scheme, char *out, size_t cap) {
    while (len && (*value == ' ' || *value == '\t')) {
        value++;
        len--;
    }
    while (len && strchr(" \t\r\n", value[len - 1])) len--;
    char text[256];
    if (len >= sizeof(text)) return false;
    memcpy(text, value, len);
    text[len] = '\0';
    int n = strstr(text, "://") ? snprintf(out, cap, "%s", text)
                                : snprintf(out, cap, "%s%s", scheme, text);
    return n > 0 && (size_t)n < cap && proxy_text_is_simple(out);
}

/* 代理列表形如 "host:port" 或 "http=h:p;https=h:p;socks=h:p"，按 https、http、socks 的顺序取用。 */
static bool proxy_from_list(const char *list, char *out, size_t cap) {
    const char *http = NULL, *socks = NULL;
    size_t http_len = 0, socks_len = 0;
    bool named = strchr(list, '=') != NULL;
    const char *p = list;
    while (*p) {
        const char *end = strchr(p, ';');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        const char *eq = named ? memchr(p, '=', len) : NULL;
        if (!named) return format_proxy(p, len, "http://", out, cap);
        if (eq) {
            size_t name_len = (size_t)(eq - p);
            const char *value = eq + 1;
            size_t value_len = len - name_len - 1;
            if (name_len == 5 && memcmp(p, "https", 5) == 0)
                return format_proxy(value, value_len, "http://", out, cap);
            if (name_len == 4 && memcmp(p, "http", 4) == 0) {
                http = value;
                http_len = value_len;
            } else if (name_len == 5 && memcmp(p, "socks", 5) == 0) {
                socks = value;
                socks_len = value_len;
            }
        }
        p = end ? end + 1 : p + len;
    }
    if (http) return format_proxy(http, http_len, "http://", out, cap);
    if (socks) return format_proxy(socks, socks_len, "socks5h://", out, cap);
    return false;
}

/* 系统代理读取当前用户的设置，与浏览器一致；自动配置（PAC）无法交给 curl。 */
static bool system_proxy(char *out, size_t cap) {
    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG config;
    memset(&config, 0, sizeof(config));
    bool found = false;
    if (WinHttpGetIEProxyConfigForCurrentUser(&config)) {
        char list[512];
        if (config.lpszProxy &&
            WideCharToMultiByte(CP_UTF8, 0, config.lpszProxy, -1, list, sizeof(list), NULL, NULL) > 1)
            found = proxy_from_list(list, out, cap);
    }
    if (config.lpszProxy) GlobalFree(config.lpszProxy);
    if (config.lpszProxyBypass) GlobalFree(config.lpszProxyBypass);
    if (config.lpszAutoConfigUrl) GlobalFree(config.lpszAutoConfigUrl);
    return found;
}

#endif

/* 环境变量里指定了代理时交给 curl 自己处理，否则读取系统代理。 */
static void detect_proxy(char *out, size_t cap) {
    static const char *const names[] = {"https_proxy", "HTTPS_PROXY", "all_proxy", "ALL_PROXY"};
    out[0] = '\0';
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        const char *value = getenv(names[i]);
        if (value && value[0]) return;
    }
#if defined(__APPLE__) || defined(_WIN32)
    system_proxy(out, cap);
#endif
}

/* -------------------- 请求 GitHub -------------------- */

/* 读取不大的文本文件，超过上限的部分丢弃。 */
static char *read_text(const char *path, size_t limit) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    char *text = malloc(limit + 1);
    if (text) {
        size_t size = fread(text, 1, limit, file);
        text[size] = '\0';
    }
    fclose(file);
    return text;
}

/* 用 curl 发送请求，正文写入 stage/output，响应头写入 stage/headers；返回 HTTP 状态码，0 表示没有响应。 */
static int http_request(const char *proxy, const char *url, const char *method, const char *stage,
                        curl_cancel_fn cancel, void *user) {
    char config[SYNC_PATH_CAP], output[SYNC_PATH_CAP], headers[SYNC_PATH_CAP];
    if (sync_join(config, sizeof(config), stage, "curl.conf") != 0 ||
        sync_join(output, sizeof(output), stage, "output") != 0 ||
        sync_join(headers, sizeof(headers), stage, "headers") != 0) return 0;

    FILE *file = fopen(config, "wb");
    if (!file) return 0;
    fputs("silent\nproto = \"=https\"\nconnect-timeout = 5\nmax-time = 12\n", file);
    curl_config_option(file, "url", url);
    curl_config_option(file, "request", method);
    curl_config_option(file, "output", output);
    curl_config_option(file, "dump-header", headers);
    curl_config_option(file, "header", "Accept: application/vnd.github+json");
    curl_config_option(file, "user-agent", "skillboard/" SKILLBOARD_VERSION);
    if (proxy[0]) curl_config_option(file, "proxy", proxy);
    bool ok = !ferror(file);
    if (fclose(file) != 0) ok = false;
    if (!ok || curl_config_run(config, cancel, user) != 0) return 0;

    char *text = read_text(headers, 64 * 1024);
    if (!text) return 0;
    /* 经过代理时响应头里有多段响应，取最后一个状态行 */
    int status = 0;
    const char *line = text;
    while (line && *line) {
        int code;
        if (sscanf(line, "HTTP/%*s %d", &code) == 1) status = code;
        line = strchr(line, '\n');
        if (line) line++;
    }
    free(text);
    return status;
}

/* GitHub REST 接口返回最新的正式发布版本，未认证配额为每 IP 每小时 60 次。 */
static bool query_api(const char *proxy, const char *stage, char *latest, size_t latest_cap,
                      curl_cancel_fn cancel, void *user) {
    if (http_request(proxy, UPDATE_API_URL, "GET", stage, cancel, user) != 200) return false;
    char output[SYNC_PATH_CAP];
    if (sync_join(output, sizeof(output), stage, "output") != 0) return false;
    char *body = read_text(output, UPDATE_BODY_LIMIT);
    if (!body) return false;
    bool found = update_api_tag(body, latest, latest_cap);
    free(body);
    return found;
}

/* 兜底：releases/latest 会重定向到最新版本的发布页，地址末尾就是版本号，不占接口配额。 */
static bool query_redirect(const char *proxy, const char *stage, char *latest, size_t latest_cap,
                           curl_cancel_fn cancel, void *user) {
    int status = http_request(proxy, UPDATE_RELEASES_URL, "HEAD", stage, cancel, user);
    if (status < 300 || status >= 400) return false;
    char headers[SYNC_PATH_CAP];
    if (sync_join(headers, sizeof(headers), stage, "headers") != 0) return false;
    char *text = read_text(headers, 64 * 1024);
    if (!text) return false;
    bool found = update_redirect_tag(text, latest, latest_cap);
    free(text);
    return found;
}

static void release_url(const char *tag, char *out, size_t cap) {
    snprintf(out, cap, "https://github.com/" UPDATE_REPO "/releases/tag/%s", tag);
}

static void fetch_latest(app_update_job_t *job, curl_cancel_fn cancel, void *user) {
    char proxy[256], stage[SYNC_PATH_CAP];
    detect_proxy(proxy, sizeof(proxy));
    if (sync_make_temp_stage(stage, sizeof(stage)) != 0) return;

    bool fetched = query_api(proxy, stage, job->latest, sizeof(job->latest), cancel, user);
    if (!fetched && !cancel(user))
        fetched = query_redirect(proxy, stage, job->latest, sizeof(job->latest), cancel, user);
    sync_remove_tree(stage);

    if (!fetched) return;
    /* 只在新版本更高时提示：GitHub 的 latest 按提交时间选取，给旧版本出补丁后可能回退。 */
    if (!update_version_newer(job->latest, SKILLBOARD_VERSION)) {
        job->latest[0] = '\0';
        job->status = UPDATE_LATEST;
        return;
    }
    release_url(job->latest, job->url, sizeof(job->url));
    job->status = UPDATE_AVAILABLE;
}

static bool update_cancelled(void *user) {
    return app_task_cancelled(user);
}

static void *update_worker(void *arg) {
    app_update_job_t *job = arg;
    fetch_latest(job, update_cancelled, &job->task);
    app_task_complete(&job->task);
    return NULL;
}

/* -------------------- 调度 -------------------- */

static void start_check(app_state_t *s, bool manual) {
    if (s->update_job) return;
    bool started = false;
    app_update_job_t *job = calloc(1, sizeof(*job));
    if (job) {
        job->manual = manual;
        job->status = UPDATE_FAILED;
        started = app_task_start(&job->task, update_worker, job) == 0;
        if (!started) free(job);
    }
    if (!started) {
        /* 手动检查立即给出失败提示；自动检查靠 retry_at 退避，避免每帧重复尝试。 */
        if (manual) s->update.status = UPDATE_FAILED;
        s->update.retry_at = time(NULL) + UPDATE_RETRY;
        return;
    }
    s->update_job = job;
}

static void finish_check(cui_ctx *ui, app_state_t *s, app_update_job_t *job) {
    time_t now = time(NULL);
    char checked[32];
    s->update.status = (update_status_t)job->status;
    s->update.retry_at = job->status == UPDATE_FAILED ? now + UPDATE_RETRY : 0;
    if (job->status != UPDATE_FAILED) {
        /* 检查成功才覆盖已知的新版本；失败时保留上次的结果。 */
        s->update.last_checked = now;
        snprintf(s->update.latest, sizeof(s->update.latest), "%s", job->latest);
        snprintf(s->update.url, sizeof(s->update.url), "%s", job->url);
        snprintf(checked, sizeof(checked), "%lld", (long long)now);
        db_set_setting(s->db, "update_last_checked", checked);
        db_set_setting(s->db, "update_latest", job->latest);
    }

    if (job->status == UPDATE_AVAILABLE) {
        char title[64], description[64];
        snprintf(title, sizeof(title), "发现新版本 %s", s->update.latest);
        snprintf(description, sizeof(description), "当前版本 %s", g_skillboard_version);
        /* 描述必须单行放得下：换行后文字列会把动作按钮挤出提示框。 */
        s->update.toast = cui_toast(ui, title, .description = description,
                                    .action = "前往发布页", .tone = CUI_TONE_ACCENT, .duration = 10.0f);
    } else if (job->manual && job->status == UPDATE_LATEST) {
        cui_toast(ui, "已是最新版本", .description = g_skillboard_version, .tone = CUI_TONE_SUCCESS);
    } else if (job->manual) {
        cui_toast(ui, "检查更新失败", .description = "没能连上 GitHub，请检查网络或代理设置",
                  .tone = CUI_TONE_WARNING);
    }
}

/* -------------------- 对外接口 -------------------- */

void app_update_init(app_state_t *s) {
    char value[64];
    time_t now = time(NULL);
    s->update.started = now;
    s->update.toast = -1;

    /* 上次运行已知有新版本时先沿用，不必等到本次检查才提示。 */
    db_get_setting(s->db, "update_latest", value, sizeof(value), "");
    if (update_version_newer(value, SKILLBOARD_VERSION)) {
        s->update.status = UPDATE_AVAILABLE;
        snprintf(s->update.latest, sizeof(s->update.latest), "%s", value);
        release_url(s->update.latest, s->update.url, sizeof(s->update.url));
    }

    db_get_setting(s->db, "update_last_checked", value, sizeof(value), "0");
    s->update.last_checked = (time_t)strtoll(value, NULL, 10);
    if (s->update.last_checked > now + UPDATE_INTERVAL) s->update.last_checked = 0;
    /* 上次检查成功且没有已知的新版本时恢复为“已是最新”，与缓存的检查时间保持一致。 */
    if (s->update.status == UPDATE_UNKNOWN && s->update.last_checked > 0)
        s->update.status = UPDATE_LATEST;
}

void app_update_check_now(app_state_t *s) {
    start_check(s, true);
}

void app_update_poll(cui_ctx *ui, app_state_t *s) {
    update_state_t *u = &s->update;
    if (u->toast >= 0 && cui_toast_action_clicked(ui, u->toast)) {
        u->toast = -1;
        app_update_open_release(s);
    }

    time_t now = time(NULL);
    if (s->update_job) {
        float percent;
        char message[256];
        if (!app_task_poll(&s->update_job->task, &percent, message, sizeof(message))) {
            /* 界面空闲时帧循环不会自行唤醒，定时请求一帧来收回结果。 */
            cui_request_wakeup(ui, UPDATE_POLL_SECONDS);
            return;
        }
        app_update_job_t *job = s->update_job;
        app_task_join(&job->task);
        s->update_job = NULL;
        finish_check(ui, s, job);
        free(job);
        now = time(NULL);
    }

    if (!s->setting_auto_update_check) return;
    time_t due = u->started + UPDATE_STARTUP_DELAY;
    if (due < u->last_checked + UPDATE_INTERVAL) due = u->last_checked + UPDATE_INTERVAL;
    if (due < u->retry_at) due = u->retry_at;
    if (now >= due) {
        start_check(s, false);
        /* 任务在后台运行，安排定时唤醒以收回结果，不必等用户输入产生新帧。 */
        if (s->update_job) cui_request_wakeup(ui, UPDATE_POLL_SECONDS);
    }
    else cui_request_wakeup(ui, (float)(due - now));
}

void app_update_shutdown(app_state_t *s) {
    if (!s->update_job) return;
    /* 终止正在等待的 curl，退出应用时不必等到它超时。 */
    app_task_cancel(&s->update_job->task);
    app_task_join(&s->update_job->task);
    free(s->update_job);
    s->update_job = NULL;
}

bool app_update_open_release(app_state_t *s) {
    return cui_app_open_url(s->update.url[0] ? s->update.url : UPDATE_RELEASES_URL);
}

/* -------------------- AI 提示词 -------------------- */

static void append_text(char *out, size_t cap, size_t *used, const char *text) {
    if (*used >= cap) return;
    size_t len = strlen(text);
    size_t room = cap - *used - 1;
    size_t n = len < room ? len : room;
    memcpy(out + *used, text, n);
    *used += n;
    out[*used] = '\0';
}

#if defined(__aarch64__)
#define UPDATE_ARCH "arm64"
#else
#define UPDATE_ARCH "x64"
#endif

typedef struct {
    const char *os_name;      /* "macOS arm64" */
    const char *asset;        /* 本机对应的安装包，<版本号> 是占位符 */
    const char *package;      /* 安装形式的说明 */
    const char *caution;      /* 替换时的注意事项 */
} update_platform_t;

/* 与 CI 产物命名保持一致，提示词据此告诉 AI 助手本机该下载哪个安装包。 */
static update_platform_t update_platform(void) {
#if defined(_WIN32)
    return (update_platform_t){
        .os_name = "Windows " UPDATE_ARCH,
        .asset = "skillboard-<版本号>-windows-" UPDATE_ARCH ".zip",
        .package = "压缩包（skillboard.exe 与同目录的 fonts、dll 等文件）",
        .caution = "替换前先退出正在运行的 SkillBoard，并保持 skillboard.exe 与 fonts 目录的相对位置不变",
    };
#elif defined(__APPLE__)
    return (update_platform_t){
        .os_name = "macOS " UPDATE_ARCH,
        .asset = "skillboard-<版本号>-macos-" UPDATE_ARCH ".zip",
        .package = "SkillBoard.app（zip 解压后得到的 .app 包，内含字体和动态库）",
        .caution = "新版本如果提示无法打开，对 SkillBoard.app 执行 xattr -dr com.apple.quarantine 后再打开",
    };
#else
    const char *appimage = getenv("APPIMAGE");
    if (appimage && appimage[0]) {
        return (update_platform_t){
            .os_name = "Linux " UPDATE_ARCH,
            .asset = "skillboard-<版本号>-linux-" UPDATE_ARCH ".AppImage",
            .package = "AppImage 单文件",
            .caution = "替换后确认 AppImage 仍保有可执行权限",
        };
    }
    return (update_platform_t){
        .os_name = "Linux " UPDATE_ARCH,
        .asset = "skillboard-<版本号>-linux-" UPDATE_ARCH ".tar.gz",
        .package = "tar.gz 压缩包（可执行文件与同目录的 fonts、so 等文件）",
        .caution = "保持可执行文件与 fonts 目录的相对位置不变",
    };
#endif
}

/* 当前程序的安装位置：macOS 取 .app 包，AppImage 取文件本身，其余取可执行文件所在目录。 */
static void update_location(char *out, size_t cap) {
    out[0] = '\0';
    const char *appimage = getenv("APPIMAGE");
    if (appimage && appimage[0]) {
        snprintf(out, cap, "%s", appimage);
        return;
    }
    if (ai_exe_dir(out, cap) != 0) return;
    char *bundle = strstr(out, ".app/Contents/MacOS");
    if (bundle) bundle[4] = '\0';
}

void app_update_prompt(const app_state_t *s, char *out, size_t cap) {
    update_platform_t info = update_platform();
    char location[SYNC_PATH_CAP], line[SYNC_PATH_CAP * 3 + 512];
    const char *url = s->update.url[0] ? s->update.url : UPDATE_RELEASES_URL;
    update_location(location, sizeof(location));
#if defined(__APPLE__)
    /* 不在 .app 包里运行时（例如开发构建），不要让 AI 助手去找 .app。 */
    static const char *const packages[] = {
        "独立可执行文件（不在 .app 包内，例如开发构建）",
        "SkillBoard.app（zip 解压后得到的 .app 包，内含字体和动态库）",
    };
    size_t len = strlen(location);
    info.package = len > 4 && strcmp(location + len - 4, ".app") == 0 ? packages[1] : packages[0];
#endif

    size_t used = 0;
    out[0] = '\0';
    append_text(out, cap, &used, "请帮我把 SkillBoard 更新到 GitHub 上的最新发布版本。\n\n【当前环境】\n");
    snprintf(line, sizeof(line), "- 操作系统：%s\n- 当前版本：%s\n- 安装位置：%s\n- 安装形式：%s\n\n",
             info.os_name, g_skillboard_version, location[0] ? location : "未知", info.package);
    append_text(out, cap, &used, line);
    if (s->update.latest[0]) {
        snprintf(line, sizeof(line), "【目标】\n- 最新版本：%s（SkillBoard 自动检测到的版本，以发布页为准）\n",
                 s->update.latest);
    } else {
        snprintf(line, sizeof(line), "【目标】\n- 最新版本：未知（SkillBoard 未能连上 GitHub，请以发布页为准）\n");
    }
    append_text(out, cap, &used, line);
    snprintf(line, sizeof(line), "- 发布页：%s\n- 本机对应的安装包：%s\n\n", url, info.asset);
    append_text(out, cap, &used, line);
    append_text(out, cap, &used,
                "【需要你完成】\n"
                "1. 打开发布页确认最新版本号，下载本机对应的安装包；\n"
                "2. 先备份当前的 SkillBoard 程序，再把新版本原地替换进去；\n");
    /* 数据位置按应用当前的实际配置生成，避免把错误的目录交给 AI 助手。 */
    snprintf(line, sizeof(line), "3. 不要改动用户数据：数据库文件（%s）、技能主仓目录（%s）",
             s->db_path[0] ? s->db_path : "~/.skillboard/skillboard.db",
             s->setting_hub_dir[0] ? s->setting_hub_dir : "~/.skillboard/skills");
    if (s->setting_backup_dir[0])
        snprintf(line + strlen(line), sizeof(line) - strlen(line), "、快照备份目录（%s）",
                 s->setting_backup_dir);
    snprintf(line + strlen(line), sizeof(line) - strlen(line), "；\n");
    append_text(out, cap, &used, line);
    append_text(out, cap, &used,
                "4. 启动新版本，确认「关于系统」页显示的版本号已经更新。\n\n");
    snprintf(line, sizeof(line), "【注意】\n- %s\n", info.caution);
    append_text(out, cap, &used, line);
}
