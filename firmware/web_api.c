#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "storage.h"
#include "pico/stdlib.h"
#include "lwip/apps/fs.h"
#include "lwip/apps/httpd.h"
#include "lwip/def.h"
#include "lwip/mem.h"
#include "lwip/pbuf.h"

#define BODY_MAX 96
#define RESPONSE_MAX 768

typedef enum {
    POST_NONE,
    POST_SAVE,
    POST_PREVIEW,
    POST_STOP,
    POST_RESET,
    POST_BOOTSEL
} post_action_t;

static struct {
    void *connection;
    post_action_t action;
    size_t expected;
    size_t length;
    bool invalid;
    char body[BODY_MAX + 1];
} post;

static void response_uri(char *destination, u16_t size, const char *path) {
    if (size) snprintf(destination, size, "%s", path);
}

static bool octet_stream_request(const char *request, size_t length) {
    const char *header = "\r\ncontent-type: application/octet-stream";
    char *match = lwip_strnistr(request, header, length);
    if (!match) return false;
    size_t end = (size_t)(match - request) + strlen(header);
    return end == length || request[end] == '\r' || request[end] == '\0';
}

err_t httpd_post_begin(void *connection, const char *uri, const char *http_request,
                       u16_t http_request_len, int content_len, char *response,
                       u16_t response_len, u8_t *post_auto_wnd) {
    (void)post_auto_wnd;
    response_uri(response, response_len, "/api/invalid.json");
    if (post.connection) {
        response_uri(response, response_len, "/api/busy.json");
        return ERR_USE;
    }

    post_action_t action = POST_NONE;
    if (strcmp(uri, "/api/save") == 0) action = POST_SAVE;
    else if (strcmp(uri, "/api/preview") == 0) action = POST_PREVIEW;
    else if (strcmp(uri, "/api/stop") == 0) action = POST_STOP;
    else if (strcmp(uri, "/api/reset") == 0) action = POST_RESET;
    else if (strcmp(uri, "/api/bootsel") == 0) action = POST_BOOTSEL;

    if (action == POST_NONE || content_len < 0 || content_len > BODY_MAX ||
        !octet_stream_request(http_request, http_request_len) ||
        ((action == POST_SAVE || action == POST_PREVIEW) ? content_len == 0 : content_len != 0)) {
        return ERR_ARG;
    }

    memset(&post, 0, sizeof(post));
    post.connection = connection;
    post.action = action;
    post.expected = (size_t)content_len;
    return ERR_OK;
}

err_t httpd_post_receive_data(void *connection, struct pbuf *p) {
    if (connection != post.connection || p == NULL) {
        if (p) pbuf_free(p);
        return ERR_ARG;
    }
    if (post.length + p->tot_len > post.expected) {
        post.invalid = true;
    } else {
        u16_t copied = pbuf_copy_partial(p, post.body + post.length, p->tot_len, 0);
        if (copied != p->tot_len) post.invalid = true;
        post.length += copied;
    }
    pbuf_free(p);
    return post.invalid ? ERR_VAL : ERR_OK;
}

static bool parse_values(const char *text, uint8_t *values, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (!isdigit((unsigned char)*text)) return false;
        char *end;
        unsigned long value = strtoul(text, &end, 10);
        if (value > 255 || (i + 1 < count ? *end != ',' : *end != '\0')) return false;
        values[i] = (uint8_t)value;
        text = end + (i + 1 < count ? 1 : 0);
    }
    return true;
}

void httpd_post_finished(void *connection, char *response, u16_t response_len) {
    response_uri(response, response_len, "/api/invalid.json");
    if (connection != post.connection) return;

    if (!post.invalid && post.length == post.expected &&
        memchr(post.body, '\0', post.length) == NULL) {
        post.body[post.length] = '\0';
        uint32_t now = to_ms_since_boot(get_absolute_time());
        bool valid = true;
        bool success = true;
        uint8_t values[6];
        switch (post.action) {
            case POST_SAVE: {
                valid = parse_values(post.body, values, 6);
                if (valid) {
                    settings_t settings = {
                        .on = {values[0], values[1], values[2]},
                        .standby = {values[3], values[4], values[5]}
                    };
                    valid = settings_valid(&settings);
                    if (valid) success = app_save(&settings, now);
                }
                break;
            }
            case POST_PREVIEW: {
                valid = parse_values(post.body, values, 4) && values[0] <= 1;
                if (valid) {
                    mode_settings_t mode = {values[1], values[2], values[3]};
                    settings_t check = {.on = mode, .standby = mode};
                    valid = settings_valid(&check);
                    if (valid) app_preview_start(values[0], &mode, now);
                }
                break;
            }
            case POST_STOP:
                app_preview_stop(now);
                break;
            case POST_RESET:
                success = app_factory_reset(now);
                break;
            case POST_BOOTSEL:
                app_schedule_bootsel(now);
                break;
            default:
                valid = false;
        }
        response_uri(response, response_len, !valid ? "/api/invalid.json" :
                     success ? "/api/ok.json" : "/api/failure.json");
    }
    memset(&post, 0, sizeof(post));
}

int fs_open_custom(struct fs_file *file, const char *name) {
    const char *status = "200 OK";
    char body[384];
    if (strcmp(name, "/api/state.json") == 0) {
        const settings_t *settings = app_settings();
        const power_detector_t *detector = app_detector();
        const char *state = detector->state == POWER_ON ? "on" :
                            detector->state == POWER_STANDBY ? "standby" : "off";
        snprintf(body, sizeof(body),
                 "{\"state\":\"%s\",\"input\":%u,\"preview\":%d,"
                 "\"on\":[%u,%u,%u],\"standby\":[%u,%u,%u],\"storage_recovered\":%s}",
                 state, detector->input ? 1u : 0u, app_preview_mode(),
                 settings->on.pattern, settings->on.brightness, settings->on.solid_on,
                 settings->standby.pattern, settings->standby.brightness, settings->standby.solid_on,
                 storage_recovered() ? "true" : "false");
    } else if (strcmp(name, "/api/ok.json") == 0) {
        strcpy(body, "{\"ok\":true}");
    } else if (strcmp(name, "/api/invalid.json") == 0) {
        status = "400 Bad Request";
        strcpy(body, "{\"error\":\"Invalid request\"}");
    } else if (strcmp(name, "/api/busy.json") == 0) {
        status = "409 Conflict";
        strcpy(body, "{\"error\":\"Another request is in progress\"}");
    } else if (strcmp(name, "/api/failure.json") == 0) {
        status = "500 Internal Server Error";
        strcpy(body, "{\"error\":\"Flash write failed\"}");
    } else {
        return 0;
    }

    char *buffer = mem_malloc(RESPONSE_MAX);
    if (!buffer) return 0;
    int length = snprintf(buffer, RESPONSE_MAX,
                          "HTTP/1.0 %s\r\nContent-Type: application/json\r\n"
                          "Cache-Control: no-store\r\nContent-Length: %u\r\n"
                          "Connection: close\r\n\r\n%s",
                          status, (unsigned)strlen(body), body);
    if (length < 0 || length >= RESPONSE_MAX) {
        mem_free(buffer);
        return 0;
    }
    file->data = buffer;
    file->len = length;
    file->index = length;
    file->flags = FS_FILE_FLAGS_HEADER_INCLUDED;
#if HTTPD_PRECALCULATED_CHECKSUM
    file->chksum_count = 0;
    file->chksum = NULL;
#endif
#if LWIP_HTTPD_FILE_EXTENSION
    file->pextension = NULL;
#endif
    return 1;
}

void fs_close_custom(struct fs_file *file) {
    mem_free((void *)file->data);
}
