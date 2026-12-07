#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* بررسی اینکه در بازه آبجکت کلید "title" وجود داشته و مقدار آن رشته معتبر باشد */
static int has_valid_title(const char *obj_start, const char *obj_end) {
    const char *k = strstr(obj_start, "\"title\"");
    if (!k || k >= obj_end) {
        return 0;
    }

    const char *colon = strchr(k + 7, ':');
    if (!colon || colon >= obj_end) {
        return 0;
    }

    const char *val = skip_ws(colon + 1);
    if (val >= obj_end || *val != '"') {
        return 0;
    }

    const char *p = val + 1;
    while (p < obj_end) {
        if (*p == '\\') {
            p += 2;
            continue;
        }
        if (*p == '"') {
            return (p > val + 1); /* عنوان نباید خالی باشد */
        }
        p++;
    }
    return 0;
}

/* بررسی اینکه کلید "done" وجود داشته و مقدار آن دقیقاً true یا false باشد */
static int has_valid_done(const char *obj_start, const char *obj_end) {
    const char *k = strstr(obj_start, "\"done\"");
    if (!k || k >= obj_end) {
        return 0;
    }

    const char *colon = strchr(k + 6, ':');
    if (!colon || colon >= obj_end) {
        return 0;
    }

    const char *val = skip_ws(colon + 1);
    if (val + 4 <= obj_end && strncmp(val, "true", 4) == 0) {
        const char *after = skip_ws(val + 4);
        return (after == obj_end || *after == ',' || *after == '}');
    }
    if (val + 5 <= obj_end && strncmp(val, "false", 5) == 0) {
        const char *after = skip_ws(val + 5);
        return (after == obj_end || *after == ',' || *after == '}');
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *path = (argc > 1) ? argv[1] : "tasks.json";
    char *json = read_file_all(path);
    if (!json) {
        return 1;
    }

    const char *p = skip_ws(json);
    if (*p != '[') {
        fprintf(stderr, "خطای اعتبارسنجی: ریشه JSON باید '[' باشد.\n");
        free(json);
        return 1;
    }

    int item_index = 0;
    const char *cur = p + 1;
    int saw_any_item = 0;

    while (*cur != '\0') {
        cur = skip_ws(cur);
        if (*cur == ']') {
            const char *tail = skip_ws(cur + 1);
            if (*tail != '\0') {
                fprintf(stderr, "خطای اعتبارسنجی: کاراکتر اضافه بعد از بسته شدن آرایه ']' یافت شد.\n");
                free(json);
                return 1;
            }
            printf("VALID: %s (%d تسک معتبر)\n", path, item_index);
            free(json);
            return 0;
        }

        if (*cur == ',') {
            if (!saw_any_item) {
                fprintf(stderr, "خطای اعتبارسنجی: ویرگول اضافه قبل از اولین آبجکت.\n");
                free(json);
                return 1;
            }
            cur++;
            cur = skip_ws(cur);
            if (*cur == ']') {
                fprintf(stderr, "خطای اعتبارسنجی: ویرگول اضافه قبل از ']' مجاز نیست.\n");
                free(json);
                return 1;
            }
            continue;
        }

        if (*cur != '{') {
            fprintf(stderr, "خطای اعتبارسنجی: انتظار آبجکت '{' در عنصر شماره %d می‌رفت.\n", item_index + 1);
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
            fprintf(stderr, "خطای اعتبارسنجی: آبجکت شماره %d به‌درستی بسته نشده است.\n", item_index + 1);
            free(json);
            return 1;
        }

        if (!has_valid_title(obj_start, scan)) {
            fprintf(stderr, "خطای اعتبارسنجی: آبجکت شماره %d فاقد کلید 'title' معتبر است.\n", item_index + 1);
            free(json);
            return 1;
        }

        if (!has_valid_done(obj_start, scan)) {
            fprintf(stderr, "خطای اعتبارسنجی: آبجکت شماره %d فاقد کلید بولین 'done' معتبر است.\n", item_index + 1);
            free(json);
            return 1;
        }

        item_index++;
        saw_any_item = 1;
        cur = scan + 1;
    }

    fprintf(stderr, "خطای اعتبارسنجی: آرایه JSON با ']' بسته نشده است.\n");
    free(json);
    return 1;
}
