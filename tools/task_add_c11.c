#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file_all(const char *path, size_t *out_len) {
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
    if (out_len) *out_len = n;
    return buf;
}

static int write_file_all(const char *path, const char *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        perror("fopen");
        return 0;
    }
    size_t n = fwrite(data, 1, len, fp);
    fclose(fp);
    return n == len;
}

static void print_json_escaped(FILE *out, const char *s) {
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '"':  fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\n': fputs("\\n", out);  break;
            case '\r': fputs("\\r", out);  break;
            case '\t': fputs("\\t", out);  break;
            default:   fputc(*p, out);      break;
        }
    }
}

static char *escape_json_to_str(const char *s) {
    size_t cap = strlen(s) * 2 + 1;
    char *out = malloc(cap);
    if (!out) return NULL;
    size_t pos = 0;

    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        const char *rep = NULL;
        switch (*p) {
            case '"':  rep = "\\\""; break;
            case '\\': rep = "\\\\"; break;
            case '\n': rep = "\\n";  break;
            case '\r': rep = "\\r";  break;
            case '\t': rep = "\\t";  break;
            default:   break;
        }
        if (rep) {
            size_t rlen = strlen(rep);
            if (pos + rlen + 1 > cap) {
                cap = (pos + rlen + 1) * 2;
                char *tmp = realloc(out, cap);
                if (!tmp) { free(out); return NULL; }
                out = tmp;
            }
            memcpy(out + pos, rep, rlen);
            pos += rlen;
        } else {
            if (pos + 2 > cap) {
                cap *= 2;
                char *tmp = realloc(out, cap);
                if (!tmp) { free(out); return NULL; }
                out = tmp;
            }
            out[pos++] = (char)*p;
        }
    }
    out[pos] = '\0';
    return out;
}

static int append_tasks_to_json(const char *path, char **titles, const int *dones, size_t count) {
    if (count == 0) return 1;

    size_t len = 0;
    char *json = read_file_all(path, &len);
    if (!json) return 0;

    int only_ws = 1;
    for (size_t i = 0; i < len; i++) {
        if (json[i] != ' ' && json[i] != '\t' && json[i] != '\r' && json[i] != '\n') {
            only_ws = 0;
            break;
        }
    }
    if (len == 0 || only_ws) {
        free(json);
        json = malloc(3);
        if (!json) return 0;
        strcpy(json, "[]");
        len = 2;
    }

    const char *last_bracket = strrchr(json, ']');
    if (!last_bracket) {
        fprintf(stderr, "خطا: ']' پیدا نشد.\n");
        free(json);
        return 0;
    }

    size_t prefix_len = (size_t)(last_bracket - json);
    const char *scan = last_bracket;
    int has_existing_item = 0;
    while (scan > json) {
        scan--;
        if (*scan == ' ' || *scan == '\t' || *scan == '\r' || *scan == '\n') continue;
        if (*scan != '[') has_existing_item = 1;
        break;
    }

    /* ساخت رشته‌ی تسک‌های جدید در حافظه */
    size_t added_cap = 256;
    size_t added_len = 0;
    char *added_buf = malloc(added_cap);
    if (!added_buf) {
        free(json);
        return 0;
    }
    added_buf[0] = '\0';

    for (size_t i = 0; i < count; i++) {
        char *esc = escape_json_to_str(titles[i]);
        if (!esc) {
            free(added_buf);
            free(json);
            return 0;
        }
        const char *sep = (has_existing_item || i > 0) ? ",\n" : "\n";
        const char *done_str = dones[i] ? "true" : "false";
        size_t need = strlen(sep) + strlen("  {\"title\": \"") + strlen(esc) + strlen("\", \"done\": ") + strlen(done_str) + 3;
        if (added_len + need + 1 > added_cap) {
            while (added_len + need + 1 > added_cap) added_cap *= 2;
            char *tmp = realloc(added_buf, added_cap);
            if (!tmp) {
                free(esc);
                free(added_buf);
                free(json);
                return 0;
            }
            added_buf = tmp;
        }
        int w = snprintf(added_buf + added_len, added_cap - added_len,
                         "%s  {\"title\": \"%s\", \"done\": %s}", sep, esc, done_str);
        if (w > 0) added_len += (size_t)w;
        free(esc);
    }

    size_t suffix_len = strlen(last_bracket);
    size_t final_len = prefix_len + added_len + suffix_len;
    char *out = malloc(final_len + 1);
    if (!out) {
        free(added_buf);
        free(json);
        return 0;
    }

    memcpy(out, json, prefix_len);
    memcpy(out + prefix_len, added_buf, added_len);
    memcpy(out + prefix_len + added_len, last_bracket, suffix_len + 1);

    int ok = write_file_all(path, out, final_len);

    free(out);
    free(added_buf);
    free(json);
    return ok;
}

int main(int argc, char **argv) {
    if (argc >= 3 && strcmp(argv[1], "--batch") == 0) {
        const char *path = argv[2];
        size_t cap = 64, n = 0;
        char **titles = malloc(cap * sizeof(char *));
        int *dones = malloc(cap * sizeof(int));
        if (!titles || !dones) {
            free(titles);
            free(dones);
            return 1;
        }

        char *line = NULL;
        size_t lcap = 0;
        ssize_t r;
        while ((r = getline(&line, &lcap, stdin)) != -1) {
            while (r > 0 && (line[r - 1] == '\n' || line[r - 1] == '\r')) {
                line[--r] = '\0';
            }
            if (r == 0) continue;

            int done_val = 0;
            char *title_ptr = line;
            /* فرمت اختیاری: true|عنوان یا false|عنوان یا 1|عنوان یا 0|عنوان */
            if (strncmp(line, "true|", 5) == 0) {
                done_val = 1;
                title_ptr = line + 5;
            } else if (strncmp(line, "false|", 6) == 0) {
                done_val = 0;
                title_ptr = line + 6;
            } else if (strncmp(line, "1|", 2) == 0) {
                done_val = 1;
                title_ptr = line + 2;
            } else if (strncmp(line, "0|", 2) == 0) {
                done_val = 0;
                title_ptr = line + 2;
            }

            if (n == cap) {
                cap *= 2;
                char **t_tmp = realloc(titles, cap * sizeof(char *));
                int *d_tmp = realloc(dones, cap * sizeof(int));
                if (!t_tmp || !d_tmp) {
                    for (size_t j = 0; j < n; j++) free(titles[j]);
                    free(titles);
                    free(dones);
                    free(line);
                    return 1;
                }
                titles = t_tmp;
                dones = d_tmp;
            }
            titles[n] = strdup(title_ptr);
            dones[n] = done_val;
            if (!titles[n]) {
                for (size_t j = 0; j < n; j++) free(titles[j]);
                free(titles);
                free(dones);
                free(line);
                return 1;
            }
            n++;
        }
        free(line);

        if (!append_tasks_to_json(path, titles, dones, n)) {
            for (size_t j = 0; j < n; j++) free(titles[j]);
            free(titles);
            free(dones);
            return 1;
        }

        printf("%zu تسک به‌صورت دسته‌ای اضافه شد.\n", n);
        for (size_t j = 0; j < n; j++) free(titles[j]);
        free(titles);
        free(dones);
        return 0;
    }

    if (argc < 3 || argc > 4) {
        fprintf(stderr, "استفاده: %s <مسیر_json> <عنوان> [true|false] یا %s --batch <مسیر_json>\n", argv[0], argv[0]);
        return 1;
    }

    const char *path = argv[1];
    const char *title = argv[2];
    int done_val = 0;
    if (argc == 4) {
        if (strcmp(argv[3], "true") == 0) done_val = 1;
        else if (strcmp(argv[3], "false") == 0) done_val = 0;
        else {
            fprintf(stderr, "خطا: مقدار done باید true یا false باشد.\n");
            return 1;
        }
    }

    char *single_title[1] = { (char *)title };
    int single_done[1] = { done_val };
    if (!append_tasks_to_json(path, single_title, single_done, 1)) {
        return 1;
    }

    printf("تسک جدید اضافه شد: ");
    print_json_escaped(stdout, title);
    printf(" (done=%s)\n", done_val ? "true" : "false");
    return 0;
}
