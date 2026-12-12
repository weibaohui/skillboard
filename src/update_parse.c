#include "update_parse.h"

#include <ctype.h>
#include <string.h>

/* 解析 vMAJOR[.MINOR[.PATCH]]，缺少的部分按 0 计；带有预发布后缀等额外内容时视为无法识别。 */
static bool parse_version(const char *text, int parts[3]) {
    if (*text == 'v' || *text == 'V') text++;
    parts[0] = parts[1] = parts[2] = 0;
    for (int i = 0; i < 3; i++) {
        if (*text < '0' || *text > '9') return false;
        long value = 0;
        while (*text >= '0' && *text <= '9') {
            value = value * 10 + (*text++ - '0');
            if (value > 1000000) return false;
        }
        parts[i] = (int)value;
        if (*text != '.') break;
        text++;
    }
    return *text == '\0';
}

bool update_version_newer(const char *remote, const char *local) {
    int a[3], b[3];
    if (!parse_version(remote, a) || !parse_version(local, b)) return false;
    for (int i = 0; i < 3; i++) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return false;
}

static void json_skip_space(const char **p) {
    while (**p == ' ' || **p == '\t' || **p == '\n' || **p == '\r') (*p)++;
}

/* 跳过一个 JSON 值；字符串里的括号和冒号不参与结构判断。 */
static void json_skip_value(const char **p) {
    json_skip_space(p);
    if (**p == '"') {
        for ((*p)++; **p && **p != '"'; (*p) += **p == '\\' && (*p)[1] ? 2 : 1) {}
        if (**p) (*p)++;
    } else if (**p == '{' || **p == '[') {
        char end = **p == '{' ? '}' : ']';
        for ((*p)++; **p;) {
            json_skip_value(p);
            json_skip_space(p);
            if (**p == ':') {
                (*p)++;
                json_skip_value(p);
                json_skip_space(p);
            }
            if (**p == ',') {
                (*p)++;
                continue;
            }
            break;
        }
        if (**p == end) (*p)++;
    } else {
        while (**p && **p != ',' && **p != '}' && **p != ']') (*p)++;
    }
}

/* 复制 p 指向的字符串，转义的引号不算结束；放不下时只跳过不复制。 */
static bool json_copy_string(const char **p, char *out, size_t cap) {
    if (**p != '"') return false;
    const char *value = ++*p;
    while (**p && **p != '"') *p += **p == '\\' && (*p)[1] ? 2 : 1;
    if (!**p) return false;
    size_t len = (size_t)(*p - value);
    (*p)++;
    if (len >= cap) return false;
    memcpy(out, value, len);
    out[len] = '\0';
    return true;
}

/* 只在顶层查找；嵌套在对象或数组里的同名字段不会被取到。 */
bool update_api_tag(const char *json, char *out, size_t cap) {
    static const char key[] = "tag_name";
    const char *p = json;
    json_skip_space(&p);
    if (*p != '{') return false;
    for (p++; *p;) {
        json_skip_space(&p);
        if (*p == ',') {
            p++;
            continue;
        }
        const char *start = p;
        json_skip_value(&p);
        if (*start != '"') return false;
        size_t name_len = (size_t)(p - start - 2);
        json_skip_space(&p);
        if (*p++ != ':') return false;
        if (name_len == sizeof(key) - 1 && memcmp(start + 1, key, name_len) == 0) {
            json_skip_space(&p);
            return json_copy_string(&p, out, cap);
        }
        json_skip_value(&p);
    }
    return false;
}

bool update_redirect_tag(const char *headers, char *out, size_t cap) {
    static const char field[] = "location:";
    const char *p = headers;
    const char *tag = NULL;
    size_t tag_len = 0;
    /* 经过代理时响应头里会有多段响应，取最后一个 Location。 */
    while (*p) {
        const char *end = strchr(p, '\n');
        const char *stop = end ? end : p + strlen(p);
        size_t i = 0;
        while (i < sizeof(field) - 1 && p < stop &&
               tolower((unsigned char)p[i]) == (unsigned char)field[i]) i++;
        if (i == sizeof(field) - 1) {
            const char *value = p + i;
            while (value < stop && (*value == ' ' || *value == '\t')) value++;
            while (stop > value && (stop[-1] == '\r' || stop[-1] == ' ')) stop--;
            /* 路径的最后一段就是版本号，其后的查询串和片段不算 */
            for (const char *q = value; q < stop; q++) {
                if (*q == '?' || *q == '#') {
                    stop = q;
                    break;
                }
            }
            tag = stop;
            while (tag > value && tag[-1] != '/') tag--;
            tag_len = (size_t)(stop - tag);
        }
        if (!end) break;
        p = end + 1;
    }
    if (!tag || tag_len == 0 || tag_len >= cap) return false;
    memcpy(out, tag, tag_len);
    out[tag_len] = '\0';
    return true;
}
