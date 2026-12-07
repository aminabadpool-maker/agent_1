#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ensure_cap(char **buf, size_t *cap, size_t needed) {
    if (needed <= *cap) return 1;
    size_t next_cap = (*cap > 0) ? *cap : 256;
    while (next_cap < needed) {
        next_cap = next_cap + (next_cap >> 1) + 64;
    }
    char *tmp = realloc(*buf, next_cap);
    if (!tmp) return 0;
    *buf = tmp;
    *cap = next_cap;
    return 1;
}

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

static int has_odd_backslashes(const char *start, const char *pos) {
    int count = 0;
    while (pos > start && *(pos - 1) == '\\') {
        count++;
        pos--;
    }
    return (count % 2) != 0;
}

static const char *find_matching_quote(const char *start, const char *p) {
    while (*p != '\0') {
        if (*p == '"' && !has_odd_backslashes(start, p)) {
            return p;
        }
        p++;
    }
    return NULL;
}

static int normalize_into_buf(const char *s, int ignore_case, char **out_buf, size_t *out_cap) {
    size_t len = strlen(s);
    if (!ensure_cap(out_buf, out_cap, len * 2 + 4)) return 0;
    char *out = *out_buf;

    size_t i = 0, o = 0;
    while (i < len) {
        unsigned char c0 = (unsigned char)s[i];
        /* ي عربی (0xD9 0x8A) -> ی فارسی (0xDB 0x8C) */
        if (c0 == 0xD9 && i + 1 < len && (unsigned char)s[i + 1] == 0x8A) {
            out[o++] = (char)0xDB;
            out[o++] = (char)0x8C;
            i += 2;
            continue;
        }
        /* ك عربی (0xD9 0x83) -> ک فارسی (0xDA 0xA9) */
        if (c0 == 0xD9 && i + 1 < len && (unsigned char)s[i + 1] == 0x83) {
            out[o++] = (char)0xDA;
            out[o++] = (char)0xA9;
            i += 2;
            continue;
        }
        /* ئ (0xD8 0xA6) -> ی فارسی (0xDB 0x8C) */
        if (c0 == 0xD8 && i + 1 < len && (unsigned char)s[i + 1] == 0xA6) {
            out[o++] = (char)0xDB;
            out[o++] = (char)0x8C;
            i += 2;
            continue;
        }
        /* ؤ (0xD8 0xA4) -> و (0xD9 0x88) */
        if (c0 == 0xD8 && i + 1 < len && (unsigned char)s[i + 1] == 0xA4) {
            out[o++] = (char)0xD9;
            out[o++] = (char)0x88;
            i += 2;
            continue;
        }
        /* أ (0xD8 0xA3)، إ (0xD8 0xA5)، آ (0xD8 0xA2) -> ا (0xD8 0xA7) */
        if (c0 == 0xD8 && i + 1 < len) {
            unsigned char c1 = (unsigned char)s[i + 1];
            if (c1 == 0xA3 || c1 == 0xA5 || c1 == 0xA2) {
                out[o++] = (char)0xD8;
                out[o++] = (char)0xA7;
                i += 2;
                continue;
            }
        }
        /* ة عربی (0xD8 0xA9) -> ه (0xD9 0x87) */
        if (c0 == 0xD8 && i + 1 < len && (unsigned char)s[i + 1] == 0xA9) {
            out[o++] = (char)0xD9;
            out[o++] = (char)0x87;
            i += 2;
            continue;
        }
        char ch = (char)c0;
        if (ignore_case && ch >= 'A' && ch <= 'Z') {
            ch = (char)(ch - 'A' + 'a');
        }
        out[o++] = ch;
        i++;
    }
    out[o] = '\0';
    return 1;
}

static char *normalize_new(const char *s, int ignore_case) {
    size_t cap = 0;
    char *buf = NULL;
    if (!normalize_into_buf(s, ignore_case, &buf, &cap)) {
        free(buf);
        return NULL;
    }
    return buf;
}

static void extract_optional_priority(const char *obj_start, const char *obj_end, char *prio_out, size_t prio_cap) {
    prio_out[0] = '\0';
    int in_str = 0;
    for (const char *p = obj_start; p < obj_end; p++) {
        if (in_str) {
            if (*p == '"' && !has_odd_backslashes(obj_start, p)) {
                in_str = 0;
            }
            continue;
        }
        if ((size_t)(obj_end - p) >= 10 && strncmp(p, "\"priority\"", 10) == 0) {
            const char *q = skip_ws(p + 10);
            if (q < obj_end && *q == ':') {
                q = skip_ws(q + 1);
                if (q < obj_end && *q == '"') {
                    q++;
                    const char *v_end = q;
                    while (v_end < obj_end && !(*v_end == '"' && !has_odd_backslashes(q, v_end))) {
                        v_end++;
                    }
                    size_t vlen = (size_t)(v_end - q);
                    if (vlen >= prio_cap) vlen = prio_cap - 1;
                    memcpy(prio_out, q, vlen);
                    prio_out[vlen] = '\0';
                    return;
                }
            }
        }
        if (*p == '"') {
            in_str = 1;
        }
    }
}

static int parse_title_and_done(const char *obj_start, const char *obj_end,
                                 char **title_out, size_t *title_cap, int *done_out) {
    int has_title = 0;
    int has_done = 0;
    if (*title_out && *title_cap > 0) (*title_out)[0] = '\0';
    *done_out = 0;

    const char *p = obj_start + 1;
    while (p < obj_end) {
        p = skip_ws(p);
        if (p >= obj_end || *p == '}') break;
        if (*p == ',') { p++; continue; }
        if (*p != '"') { p++; continue; }

        const char *key_start = p + 1;
        const char *key_end = find_matching_quote(key_start, key_start);
        if (!key_end || key_end >= obj_end) break;

        size_t key_len = (size_t)(key_end - key_start);
        char key[64];
        if (key_len >= sizeof(key)) key_len = sizeof(key) - 1;
        memcpy(key, key_start, key_len);
        key[key_len] = '\0';

        p = skip_ws(key_end + 1);
        if (p >= obj_end || *p != ':') continue;
        p = skip_ws(p + 1);

        if (strcmp(key, "title") == 0 && *p == '"') {
            const char *val_start = p + 1;
            const char *val_end = find_matching_quote(val_start, val_start);
            if (val_end && val_end <= obj_end) {
                size_t raw_len = (size_t)(val_end - val_start);
                if (!ensure_cap(title_out, title_cap, raw_len + 4)) return -1;
                size_t out_pos = 0;
                const char *s = val_start;
                while (s < val_end) {
                    if (*s == '\\' && s + 1 < val_end) {
                        s++;
                        if (*s == 'n') (*title_out)[out_pos++] = '\n';
                        else if (*s == 't') (*title_out)[out_pos++] = '\t';
                        else if (*s == 'r') (*title_out)[out_pos++] = '\r';
                        else (*title_out)[out_pos++] = *s;
                        s++;
                    } else {
                        (*title_out)[out_pos++] = *s++;
                    }
                }
                (*title_out)[out_pos] = '\0';
                has_title = 1;
                p = val_end + 1;
            } else {
                p++;
            }
        } else if (strcmp(key, "done") == 0) {
            if ((size_t)(obj_end - p) >= 4 && strncmp(p, "true", 4) == 0) {
                *done_out = 1;
                has_done = 1;
                p += 4;
            } else if ((size_t)(obj_end - p) >= 5 && strncmp(p, "false", 5) == 0) {
                *done_out = 0;
                has_done = 1;
                p += 5;
            } else {
                p++;
            }
        } else {
            if (*p == '"') {
                const char *skip_end = find_matching_quote(p + 1, p + 1);
                p = skip_end ? skip_end + 1 : p + 1;
            } else {
                p++;
            }
        }
    }

    return (has_title && has_done) ? 1 : 0;
}

int main(int argc, char **argv) {
    int filter_mode = 0; /* 0 = همه، 1 = انجام‌شده، 2 = باقیمانده */
    int count_only = 0;
    int ignore_case = 0;
    const char *search_query = NULL;
    const char *priority_filter = NULL;
    const char *path = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--done") == 0) {
            filter_mode = 1;
        } else if (strcmp(arg, "--todo") == 0) {
            filter_mode = 2;
        } else if (strcmp(arg, "--count") == 0) {
            count_only = 1;
        } else if (strcmp(arg, "--ignore-case") == 0 || strcmp(arg, "-i") == 0) {
            ignore_case = 1;
        } else if (strcmp(arg, "--priority") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "خطا: مقدار --priority مشخص نشده است.\n");
                return 1;
            }
            priority_filter = argv[++i];
        } else if (strcmp(arg, "--search") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "خطا: مقدار --search مشخص نشده است.\n");
                return 1;
            }
            search_query = argv[++i];
        } else if (arg[0] != '-') {
            path = arg;
        } else {
            fprintf(stderr, "آرگومان ناشناخته: %s\n", arg);
            return 1;
        }
    }

    if (!path) {
        fprintf(stderr, "استفاده: %s [--done|--todo|--count] [--search <متن>] [--ignore-case|-i] <مسیر_json>\n", argv[0]);
        return 1;
    }

    char *json = read_file_all(path);
    if (!json) return 1;

    const char *p = skip_ws(json);
    if (*p != '[') {
        fprintf(stderr, "خطا: ساختار ریشه JSON باید آرایه '[' باشد.\n");
        free(json);
        return 1;
    }

    char *needle_norm = search_query ? normalize_new(search_query, ignore_case) : NULL;
    int has_needle = (needle_norm != NULL && needle_norm[0] != '\0');

    size_t title_cap = 1024;
    char *title = malloc(title_cap);
    size_t h_norm_cap = 2048;
    char *h_norm = has_needle ? malloc(h_norm_cap) : NULL;

    if (!title || (has_needle && !h_norm)) {
        free(title);
        free(h_norm);
        free(needle_norm);
        free(json);
        return 1;
    }
    title[0] = '\0';

    int total_all = 0;
    int done_all = 0;
    int shown_count = 0;
    int task_num = 0;

    const char *cur = p + 1;
    while (*cur != '\0') {
        cur = skip_ws(cur);
        if (*cur == ']') break;
        if (*cur == ',') { cur++; continue; }
        if (*cur != '{') {
            fprintf(stderr, "خطا: آیتم نامعتبر در آرایه JSON.\n");
            free(title); free(h_norm); free(needle_norm); free(json);
            return 1;
        }

        const char *obj_start = cur;
        int depth = 0;
        int in_str = 0;
        const char *s = obj_start;
        while (*s != '\0') {
            if (*s == '"' && !has_odd_backslashes(obj_start, s)) {
                in_str = !in_str;
            } else if (!in_str) {
                if (*s == '{') depth++;
                else if (*s == '}') {
                    depth--;
                    if (depth == 0) break;
                }
            }
            s++;
        }

        if (*s != '}' || depth != 0) {
            fprintf(stderr, "خطا: آبجکت JSON بسته نشده است.\n");
            free(title); free(h_norm); free(needle_norm); free(json);
            return 1;
        }

        char prio[32];
        int done = 0;
        int parsed = parse_title_and_done(obj_start, s, &title, &title_cap, &done);
        if (parsed <= 0) {
            fprintf(stderr, "خطا: تسک فاقد title یا done معتبر است.\n");
            free(title); free(h_norm); free(needle_norm); free(json);
            return 1;
        }

        task_num++;
        extract_optional_priority(obj_start, s, prio, sizeof(prio));
        total_all++;
        if (done) done_all++;

        int match_filter = (filter_mode == 0) ||
                           (filter_mode == 1 && done) ||
                           (filter_mode == 2 && !done);
        int match_search = 1;
        if (has_needle) {
            if (!normalize_into_buf(title, ignore_case, &h_norm, &h_norm_cap)) {
                free(title); free(h_norm); free(needle_norm); free(json);
                return 1;
            }
            match_search = (strstr(h_norm, needle_norm) != NULL);
        }
        int match_priority = (priority_filter == NULL) ||
                             (strcmp(prio, priority_filter) == 0);

        if (match_filter && match_search && match_priority) {
            shown_count++;
            if (!count_only) {
                if (prio[0] != '\0') {
                    printf("%d. [%s] (%s) %s\n", task_num, done ? "DONE" : "TODO", prio, title);
                } else {
                    printf("%d. [%s] %s\n", task_num, done ? "DONE" : "TODO", title);
                }
            }
        }

        cur = s + 1;
    }

    int todo_all = total_all - done_all;
    int pct = (total_all > 0) ? ((done_all * 100) / total_all) : 0;

    if (count_only) {
        if (search_query != NULL || priority_filter != NULL) printf("%d\n", shown_count);
        else if (filter_mode == 1) printf("%d\n", done_all);
        else if (filter_mode == 2) printf("%d\n", todo_all);
        else printf("%d\n", total_all);
    } else {
        if (search_query != NULL) {
            printf("جستجو: \"%s\" | یافته‌شده: %d | کل تسک‌ها: %d (انجام‌شده: %d، باقیمانده: %d، پیشرفت: %d%%)\n",
                   search_query, shown_count, total_all, done_all, todo_all, pct);
        } else {
            printf("نمایش‌داده‌شده: %d | انجام‌شده: %d | باقیمانده: %d | کل: %d (%d%% انجام شده)\n",
                   shown_count, done_all, todo_all, total_all, pct);
        }
    }

    free(title);
    free(h_norm);
    free(needle_norm);
    free(json);
    return 0;
}
