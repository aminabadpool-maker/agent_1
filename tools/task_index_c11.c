#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * ماژول ایندکس سریع برای agent_1:
 * از روی فایل JSON یک فایل ایندکس خطی سبک می‌سازد تا شمارش و بررسی سریع‌تر شود.
 * اگر فایل JSON نسبت به ایندکس تغییر کرده باشد، ایندکس را بازسازی می‌کند.
 */

static char *slurp_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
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
    fclose(fp);
    buf[n] = '\0';
    if (out_len) *out_len = n;
    return buf;
}

static int atomic_write_str(const char *path, const char *data, size_t len) {
    size_t plen = strlen(path);
    size_t cap = plen + 64;
    char *tmp = malloc(cap);
    if (!tmp) return 0;
    int written = snprintf(tmp, cap, "%s.idxtmp.%ld.%d", path, (long)getpid(), rand());
    if (written <= 0 || (size_t)written >= cap) {
        free(tmp);
        return 0;
    }

    FILE *fp = fopen(tmp, "wb");
    if (!fp) {
        free(tmp);
        return 0;
    }
    size_t w = (len > 0) ? fwrite(data, 1, len, fp) : 0;
    int ok = (w == len && fflush(fp) == 0 && fclose(fp) == 0);
    if (!ok) {
        unlink(tmp);
        free(tmp);
        return 0;
    }
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        free(tmp);
        return 0;
    }
    free(tmp);
    return 1;
}

static int has_odd_backslashes(const char *start, const char *pos) {
    int count = 0;
    while (pos > start && *(pos - 1) == '\\') {
        count++;
        pos--;
    }
    return (count % 2) != 0;
}

/* شمارش آبجکت‌های top-level درون آرایه با پیمایش یک‌باره و ایمن در برابر رشته‌ها */
static size_t count_json_tasks(const char *json, int *out_valid_root) {
    if (out_valid_root) *out_valid_root = 0;
    const char *p = json;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '[') return 0;

    size_t count = 0;
    int in_string = 0;
    int depth = 0;
    const char *root = p;

    for (const char *cur = p; *cur != '\0'; cur++) {
        char c = *cur;
        if (in_string) {
            if (c == '"' && !has_odd_backslashes(root, cur)) {
                in_string = 0;
            }
            continue;
        }
        if (c == '"') {
            in_string = 1;
        } else if (c == '[' || c == '{') {
            if (c == '{' && depth == 1) count++;
            depth++;
        } else if (c == ']' || c == '}') {
            if (depth > 0) depth--;
            if (c == ']' && depth == 0) {
                if (out_valid_root) *out_valid_root = 1;
                break;
            }
        }
    }
    return count;
}

static int build_index(const char *json_path, const char *idx_path) {
    struct stat st;
    if (stat(json_path, &st) != 0) return 0;

    size_t jlen = 0;
    char *json = slurp_file(json_path, &jlen);
    if (!json) return 0;

    int valid_root = 0;
    size_t total = count_json_tasks(json, &valid_root);
    free(json);
    if (!valid_root) return 0;

    char meta[256];
    int mlen = snprintf(
        meta,
        sizeof(meta),
        "v=1\nsize=%lld\nmtime=%lld\ntotal=%zu\n",
        (long long)st.st_size,
        (long long)st.st_mtime,
        total
    );
    if (mlen <= 0 || (size_t)mlen >= sizeof(meta)) return 0;
    return atomic_write_str(idx_path, meta, (size_t)mlen);
}

static int index_is_fresh(const char *json_path, const char *idx_path, size_t *out_total) {
    struct stat jst, ist;
    if (stat(json_path, &jst) != 0 || stat(idx_path, &ist) != 0) return 0;

    FILE *fp = fopen(idx_path, "rb");
    if (!fp) return 0;

    long long r_size = -1, r_mtime = -1;
    size_t r_total = 0;
    char hdr[512];
    size_t nread = fread(hdr, 1, sizeof(hdr) - 1, fp);
    hdr[nread] = '\0';

    int ok = 0;
    const char *p_ver = hdr;
    if (strncmp(p_ver, "v=1\n", 4) == 0) {
        const char *s_pos = strstr(p_ver + 4, "size=");
        const char *m_pos = strstr(p_ver + 4, "mtime=");
        const char *t_pos = strstr(p_ver + 4, "total=");
        if (s_pos && m_pos && t_pos && s_pos < m_pos && m_pos < t_pos) {
            char *e1 = NULL, *e2 = NULL, *e3 = NULL;
            long long v_size = strtoll(s_pos + 5, &e1, 10);
            long long v_mtime = strtoll(m_pos + 6, &e2, 10);
            unsigned long long v_total = strtoull(t_pos + 6, &e3, 10);
            if (e1 != s_pos + 5 && e2 != m_pos + 6 && e3 != t_pos + 6 &&
                (*e1 == '\n' || *e1 == '\r') &&
                (*e2 == '\n' || *e2 == '\r') &&
                (*e3 == '\n' || *e3 == '\r' || *e3 == '\0')) {
                r_size = v_size;
                r_mtime = v_mtime;
                r_total = (size_t)v_total;
                ok = 1;
            }
        }
    }
    fclose(fp);

    if (!ok) return 0;
    if (r_size != (long long)jst.st_size || r_mtime != (long long)jst.st_mtime) return 0;
    if (out_total) *out_total = r_total;
    return 1;
}

#include <sys/file.h>

typedef struct {
    int fd;
} agent1_lock_t;

static int agent1_lock_acquire_SH(const char *target_path, agent1_lock_t *lk) {
    if (!target_path || !lk) return -1;
    lk->fd = -1;

    char lock_path[4096];
    int n = snprintf(lock_path, sizeof(lock_path), "%s.lock", target_path);
    if (n <= 0 || (size_t)n >= sizeof(lock_path)) {
        errno = ENAMETOOLONG;
        return -1;
    }

    int fd = -1;
    do {
        fd = open(lock_path, O_CREAT | O_RDWR, 0666);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) return -1;

    int rc;
    do {
        rc = flock(fd, LOCK_SH);
    } while (rc != 0 && errno == EINTR);

    if (rc != 0) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }

    lk->fd = fd;
    return 0;
}

static void agent1_lock_release(agent1_lock_t *lk) {
    if (!lk || lk->fd < 0) return;
    int rc;
    do {
        rc = flock(lk->fd, LOCK_UN);
    } while (rc != 0 && errno == EINTR);
    close(lk->fd);
    lk->fd = -1;
}

static agent1_lock_t *g_agent1_lock_ptr = NULL;
static void agent1_lock_release_atexit(void) {
    if (g_agent1_lock_ptr) {
        agent1_lock_release(g_agent1_lock_ptr);
        g_agent1_lock_ptr = NULL;
    }
}


int main(int argc, char **argv) {
    agent1_lock_t g_agent1_lock = { -1 };
    if (argc >= 2 && agent1_lock_acquire_SH(argv[1], &g_agent1_lock) != 0) {
        perror("flock");
        return 1;
    }
    g_agent1_lock_ptr = &g_agent1_lock;
    atexit(agent1_lock_release_atexit);

    if (argc < 3) {
        fprintf(stderr, "Usage: %s <json_file> <idx_file> [--count]\n", argv[0]);
        return 2;
    }
    const char *json_path = argv[1];
    const char *idx_path  = argv[2];
    int print_count = (argc >= 4 && strcmp(argv[3], "--count") == 0);

    size_t total = 0;
    if (!index_is_fresh(json_path, idx_path, &total)) {
        if (!build_index(json_path, idx_path)) {
            fprintf(stderr, "خطا در ساخت ایندکس.\n");
            return 1;
        }
        if (!index_is_fresh(json_path, idx_path, &total)) {
            fprintf(stderr, "خطا در خواندن ایندکس تازه.\n");
            return 1;
        }
    }

    if (print_count) {
        printf("%zu\n", total);
    }
    return 0;
}
