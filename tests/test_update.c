#include "update_parse.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_version_compare(void) {
    /* 按数字逐段比较，不是字符串比较 */
    assert(update_version_newer("v1.10.0", "v1.9.0"));
    assert(!update_version_newer("v1.9.0", "v1.10.0"));
    assert(update_version_newer("v1.10.1", "v1.10.0"));
    assert(update_version_newer("v2.0", "v1.99.99"));
    assert(update_version_newer("1.11.0", "v1.10.0"));
    assert(!update_version_newer("v1.10.0", "v1.10.0"));
    assert(!update_version_newer("v1.10", "v1.10.0"));
    /* 给旧版本出补丁后 latest 可能回退，本地更高时不能提示 */
    assert(!update_version_newer("v1.9.1", "v1.10.0"));
    /* 无法识别的版本号一律不提示 */
    assert(!update_version_newer("release-1", "v1.10.0"));
    assert(!update_version_newer("v1.11.0-beta", "v1.10.0"));
    assert(!update_version_newer("v1.11.0 extra", "v1.10.0"));
    assert(!update_version_newer("v", "v1.10.0"));
    assert(!update_version_newer("", "v1.10.0"));
    assert(!update_version_newer("v1.11.0", "dev"));
}

static void check_api_tag(void) {
    char tag[32];
    const char *body =
        "{\"url\":\"https://api.github.com/\",\"author\":{\"login\":\"x\",\"tag_name\":\"v9.9.9\"},"
        "\"tag_name\": \"v1.11.0\",\"body\":\"mentions \\\"tag_name\\\": \\\"v9.9.9\\\" and { braces : }\","
        "\"assets\":[{\"name\":\"skillboard-v1.11.0-macos-arm64.zip\"}]}";
    assert(update_api_tag(body, tag, sizeof(tag)) && strcmp(tag, "v1.11.0") == 0);
    assert(update_api_tag("{\"tag_name\":\"v1.11.0\"}", tag, sizeof(tag)) && strcmp(tag, "v1.11.0") == 0);
    assert(update_api_tag("{ }", tag, sizeof(tag)) == false);
    assert(update_api_tag("{\"message\":\"Not Found\"}", tag, sizeof(tag)) == false);
    assert(update_api_tag("{\"tag_name\":123}", tag, sizeof(tag)) == false);
    assert(update_api_tag("[{\"tag_name\":\"v1.11.0\"}]", tag, sizeof(tag)) == false);
    assert(update_api_tag("{\"tag_name\":\"v1.11.0\"}", tag, 4) == false);
    /* 响应被截断时不能越界 */
    assert(update_api_tag("{\"url\":\"https://api.github.com/\",\"tag_na", tag, sizeof(tag)) == false);
    /* 很长的字段名同样要跳过它的值 */
    assert(update_api_tag("{\"a-very-long-field-name\":[1,{\"tag_name\":\"v9.9.9\"}],\"tag_name\":\"v1.11.0\"}",
                          tag, sizeof(tag)) && strcmp(tag, "v1.11.0") == 0);
    /* 嵌套对象/数组里允许出现空白：闭合符前的换行与空格都要跳过 */
    assert(update_api_tag("{\"author\":{\"login\":\"x\"\n},\n  \"tag_name\":\"v1.11.0\"}",
                          tag, sizeof(tag)) && strcmp(tag, "v1.11.0") == 0);
    /* 嵌套对象中的同名字段不能被误认为顶层字段 */
    assert(update_api_tag("{\"author\":{\"login\":\"x\" ,\"tag_name\":\"v9.9.9\"},\"tag_name\":\"v1.11.0\"}",
                          tag, sizeof(tag)) && strcmp(tag, "v1.11.0") == 0);
    assert(update_api_tag("{\"assets\":[ \n{\"name\":\"a.zip\"} ] ,\"tag_name\":\"v1.11.0\"}",
                          tag, sizeof(tag)) && strcmp(tag, "v1.11.0") == 0);
}

static void check_redirect_tag(void) {
    char tag[32];
    const char *headers =
        "HTTP/1.1 200 Connection established\r\n\r\n"
        "HTTP/2 302 \r\n"
        "location: https://github.com/weibaohui/ai-space/releases/tag/v1.11.0\r\n"
        "content-type: text/html\r\n";
    assert(update_redirect_tag(headers, tag, sizeof(tag)) && strcmp(tag, "v1.11.0") == 0);
    assert(update_redirect_tag("HTTP/2 302\nLOCATION: https://github.com/o/r/releases/tag/v1.2", tag,
                               sizeof(tag)) && strcmp(tag, "v1.2") == 0);
    assert(update_redirect_tag("HTTP/2 302\nlocation: https://github.com/o/r/releases/tag/v1.2?x=1#y\n",
                               tag, sizeof(tag)) && strcmp(tag, "v1.2") == 0);
    assert(update_redirect_tag("HTTP/2 200\r\ncontent-type: text/html\r\n", tag, sizeof(tag)) == false);
    assert(update_redirect_tag("HTTP/2 302\nlocation: https://github.com/o/r/releases/tag/\n", tag,
                               sizeof(tag)) == false);
    assert(update_redirect_tag("", tag, sizeof(tag)) == false);
}

int main(void) {
    check_version_compare();
    check_api_tag();
    check_redirect_tag();
    printf("update parse: ok\n");
    return 0;
}
