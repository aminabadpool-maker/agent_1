#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

static int write_file_atomic(const char *path, const char *data, size_t len) {
    size_t plen = strlen(path);
    char *tmp_path = malloc(plen + 32);
    if (!tmp_path) return 0;

    snprintf(tmp_path, plen + 32, "%s.tmp.%ld.%d", path, (long)getpid(), rand());

    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        perror("fopen tmp");
        free(tmp_path);
        return 0;
    }

    size_t n = fwrite(data, 1, len, fp);
    int flushed = (fflush(fp) == 0);
    int closed = (fclose(fp) == 0);

    if (n != len || !flushed || !closed) {
        unlink(tmp_path);
        free(tmp_path);
        return 0;
    }

    if (rename(tmp_path, path) != 0) {
        perror("rename");
        unlink(tmp_path);
        free(tmp_path);
        return 0;
    }

    free(tmp_path);
    return 1;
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

static int is_blank_title(const char *s) {
    if (!s) return 1;
    for (size_t i = 0; s[i] != '\0'; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            return 0;
        }
    }
    return 1;
}

static int valid_priority(const char *p) {
    return p && (strcmp(p, "low") == 0 || strcmp(p, "normal") == 0 || strcmp(p, "high") == 0);
}

static int append_tasks_to_json(const char *path, char **titles, const int *dones, char *const *priorities, size_t count) {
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
        const char *prio = (priorities && priorities[i] && priorities[i][0] != '\0') ? priorities[i] : NULL;

        size_t need = strlen(sep) + strlen(esc) + strlen(done_str) + (prio ? strlen(prio) + 64 : 48);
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

        int w = 0;
        if (prio) {
            w = snprintf(added_buf + added_len, added_cap - added_len,
                         "%s  {\"title\": \"%s\", \"done\": %s, \"priority\": \"%s\"}",
                         sep, esc, done_str, prio);
        } else {
            w = snprintf(added_buf + added_len, added_cap - added_len,
                         "%s  {\"title\": \"%s\", \"done\": %s}",
                         sep, esc, done_str);
        }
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

    int ok = write_file_atomic(path, out, final_len);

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
        char **prios = malloc(cap * sizeof(char *));
        if (!titles || !dones || !prios) {
            free(titles);
            free(dones);
            free(prios);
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
            char *cur_ptr = line;
            if (strncmp(cur_ptr, "true|", 5) == 0) {
                done_val = 1;
                cur_ptr += 5;
            } else if (strncmp(cur_ptr, "false|", 6) == 0) {
                done_val = 0;
                cur_ptr += 6;
            } else if (strncmp(cur_ptr, "1|", 2) == 0) {
                done_val = 1;
                cur_ptr += 2;
            } else if (strncmp(cur_ptr, "0|", 2) == 0) {
                done_val = 0;
                cur_ptr += 2;
            }

            char prio_copy[16] = {0};
            const char *prio_val = NULL;
            char *sep_pos = strchr(cur_ptr, '|');
            if (sep_pos) {
                size_t p_len = (size_t)(sep_pos - cur_ptr);
                if (p_len < sizeof(prio_copy)) {
                    memcpy(prio_copy, cur_ptr, p_len);
                    prio_copy[p_len] = '\0';
                    if (valid_priority(prio_copy)) {
                        prio_val = prio_copy;
                        cur_ptr = sep_pos + 1;
                    }
                }
            }

            if (n == cap) {
                cap *= 2;
                char **t_tmp = realloc(titles, cap * sizeof(char *));
                int *d_tmp = realloc(dones, cap * sizeof(int));
                char **p_tmp = realloc(prios, cap * sizeof(char *));
                if (!t_tmp || !d_tmp || !p_tmp) {
                    for (size_t j = 0; j < n; j++) { free(titles[j]); free(prios[j]); }
                    free(titles); free(dones); free(prios); free(line);
                    return 1;
                }
                titles = t_tmp; dones = d_tmp; prios = p_tmp;
            }

            titles[n] = strdup(cur_ptr);
            dones[n] = done_val;
            prios[n] = prio_val ? strdup(prio_val) : NULL;
            if (!titles[n] || (prio_val && !prios[n])) {
                for (size_t j = 0; j < n; j++) { free(titles[j]); free(prios[j]); }
                free(titles[n]); free(prios[n]);
                free(titles); free(dones); free(prios); free(line);
                return 1;
            }
            n++;
        }
        free(line);

        if (!append_tasks_to_json(path, titles, dones, (char *const *)prios, n)) {
            for (size_t j = 0; j < n; j++) { free(titles[j]); free(prios[j]); }
            free(titles); free(dones); free(prios);
            return 1;
        }

        printf("%zu تسک به‌صورت دسته‌ای اضافه شد.\n", n);
        for (size_t j = 0; j < n; j++) { free(titles[j]); free(prios[j]); }
        free(titles); free(dones); free(prios);
        return 0;
    }

    if (argc < 3 || argc > 5) {
        fprintf(stderr, "استفاده: %s <مسیر_json> <عنوان> [true|false] [low|normal|high]\n", argv[0]);
        return 1;
    }

    const char *path = argv[1];
    const char *title = argv[2];
    if (is_blank_title(title)) {
        fprintf(stderr, "خطا: عنوان تسک نمی‌تواند خالی باشد.\n");
        return 1;
    }
    int done_val = 0;
    const char *prio_val = NULL;

    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "true") == 0) {
            done_val = 1;
        } else if (strcmp(argv[i], "false") == 0) {
            done_val = 0;
        } else if (valid_priority(argv[i])) {
            prio_val = argv[i];
        } else {
            fprintf(stderr, "خطا: مقدار نامعتبر '%s' (مجاز: true/false یا low/normal/high).\n", argv[i]);
            return 1;
        }
    }

    char *single_title[1] = { (char *)title };
    int single_done[1] = { done_val };
    const char *single_prio[1] = { prio_val };
    if (!append_tasks_to_json(path, single_title, single_done, (char *const *)single_prio, 1)) {
        return 1;
    }

    printf("تسک جدید اضافه شد: ");
    print_json_escaped(stdout, title);
    if (prio_val) {
        printf(" (done=%s, priority=%s)\n", done_val ? "true" : "false", prio_val);
    } else {
        printf(" (done=%s)\n", done_val ? "true" : "false");
    }
    return 0;
}
