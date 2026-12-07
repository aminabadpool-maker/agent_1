#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum filter_mode {
    FILTER_ALL = 0,
    FILTER_TODO = 1,
    FILTER_DONE = 2
};

static char *read_file_all(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        perror("fopen");
        return NULL;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }

    long sz = ftell(fp);
    if (sz < 0) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);

    char *buf = malloc((size_t)sz + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }

    size_t n = fread(buf, 1, (size_t)sz, fp);
    buf[n] = '\0';
    fclose(fp);
    return buf;
}

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

static int extract_title(const char *obj_start, const char *obj_end, char *out, size_t out_sz) {
    const char *k = strstr(obj_start, "\"title\"");
    if (!k || k >= obj_end) {
        return 0;
    }

    const char *colon = strchr(k + 7, ':');
    if (!colon || colon >= obj_end) {
        return 0;
    }

    const char *q1 = strchr(colon + 1, '"');
    if (!q1 || q1 >= obj_end) {
        return 0;
    }
    q1++;

    size_t idx = 0;
    const char *p = q1;
    while (p < obj_end && *p != '"') {
        if (*p == '\\' && (p + 1) < obj_end) {
            p++;
            if (*p == 'n') {
                if (idx + 1 < out_sz) out[idx++] = '\n';
            } else if (*p == 't') {
                if (idx + 1 < out_sz) out[idx++] = '\t';
            } else {
                if (idx + 1 < out_sz) out[idx++] = *p;
            }
        } else {
            if (idx + 1 < out_sz) out[idx++] = *p;
        }
        p++;
    }

    if (p >= obj_end || *p != '"') {
        return 0;
    }
    out[idx] = '\0';
    return 1;
}

static int extract_done(const char *obj_start, const char *obj_end, int *done_out) {
    const char *k = strstr(obj_start, "\"done\"");
    if (!k || k >= obj_end) {
        *done_out = 0;
        return 0;
    }

    const char *colon = strchr(k + 6, ':');
    if (!colon || colon >= obj_end) {
        *done_out = 0;
        return 0;
    }

    const char *val = skip_ws(colon + 1);
    if (val + 4 <= obj_end && strncmp(val, "true", 4) == 0) {
        *done_out = 1;
        return 1;
    }
    if (val + 5 <= obj_end && strncmp(val, "false", 5) == 0) {
        *done_out = 0;
        return 1;
    }

    *done_out = 0;
    return 0;
}

static int matches_filter(enum filter_mode mode, int is_done) {
    if (mode == FILTER_TODO) return !is_done;
    if (mode == FILTER_DONE) return is_done;
    return 1;
}

int main(int argc, char **argv) {
    const char *path = "tasks.json";
    enum filter_mode mode = FILTER_ALL;
    int count_only = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--todo") == 0) {
            mode = FILTER_TODO;
        } else if (strcmp(argv[i], "--done") == 0) {
            mode = FILTER_DONE;
        } else if (strcmp(argv[i], "--count") == 0) {
            count_only = 1;
        } else if (argv[i][0] != '-') {
            path = argv[i];
        } else {
            fprintf(stderr, "آرگومان ناشناخته: %s\n", argv[i]);
            return 1;
        }
    }

    char *json = read_file_all(path);
    if (!json) {
        return 1;
    }

    const char *p = skip_ws(json);
    if (*p != '[') {
        fprintf(stderr, "خطا: ساختار ریشه باید آرایه JSON باشد.\n");
        free(json);
        return 1;
    }

    int total = 0;
    int done_count = 0;
    int shown_count = 0;
    const char *cur = p + 1;

    while (*cur != '\0') {
        cur = skip_ws(cur);
        if (*cur == ']') {
            break;
        }
        if (*cur == ',') {
            cur++;
            continue;
        }
        if (*cur != '{') {
            fprintf(stderr, "خطا: انتظار آبجکت '{' در تسک‌ها می‌رفت.\n");
            free(json);
            return 1;
        }

        const char *obj_start = cur;
        int depth = 0;
        int in_str = 0;
        const char *scan = obj_start;

        while (*scan != '\0') {
            if (*scan == '"' && (scan == obj_start || *(scan - 1) != '\\')) {
                in_str = !in_str;
            } else if (!in_str) {
                if (*scan == '{') depth++;
                else if (*scan == '}') {
                    depth--;
                    if (depth == 0) break;
                }
            }
            scan++;
        }

        if (*scan != '}' || depth != 0) {
            fprintf(stderr, "خطا: آبجکت JSON به‌درستی بسته نشده است.\n");
            free(json);
            return 1;
        }

        const char *obj_end = scan;
        char title[512];
        int is_done = 0;

        if (!extract_title(obj_start, obj_end, title, sizeof(title))) {
            snprintf(title, sizeof(title), "<بدون عنوان>");
        }
        extract_done(obj_start, obj_end, &is_done);

        total++;
        if (is_done) done_count++;

        if (matches_filter(mode, is_done)) {
            shown_count++;
            if (!count_only) {
                printf("%d. [%s] %s\n", total, is_done ? "DONE" : "TODO", title);
            }
        }

        cur = obj_end + 1;
    }

    if (count_only) {
        printf("%d\n", shown_count);
    } else {
        printf("نمایش‌داده‌شده: %d | خلاصه کل: %d/%d تسک انجام شده.\n", shown_count, done_count, total);
    }

    free(json);
    return 0;
}
