#include "log_analyzer.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>

static int ensure_report_dir(void) {
    struct stat st;

    if (stat(BASE_WORK_DIR, &st) != 0) {
        if (mkdir(BASE_WORK_DIR, 0755) != 0 && errno != EEXIST) {
            perror("mkdir BASE_WORK_DIR");
            return -1;
        }
    }

    if (stat(REPORT_DIR, &st) != 0) {
        if (mkdir(REPORT_DIR, 0755) != 0 && errno != EEXIST) {
            perror("mkdir REPORT_DIR");
            return -1;
        }
    }

    return 0;
}

int append_alert_report(const char *source_tag, const char *line_text) {
    if (!line_text) {
        return -1;
    }

    if (ensure_report_dir() != 0) {
        return -1;
    }

    char report_path[256];
    snprintf(report_path, sizeof(report_path), "%s/alert.log", REPORT_DIR);

    int fd = open(report_path, O_WRONLY | O_CREAT | O_APPEND, 0640);
    if (fd < 0) {
        perror("open alert.log");
        return -1;
    }

    /* umask 영향을 줄여 0640 권한 보장 */
    if (fchmod(fd, 0640) != 0) {
        perror("fchmod alert.log");
    }

    char buf[MAX_LOG_LINE * 2];
    int len;
    if (source_tag && source_tag[0] != '\0') {
        len = snprintf(buf, sizeof(buf), "[%s] %s\n", source_tag, line_text);
    } else {
        len = snprintf(buf, sizeof(buf), "%s\n", line_text);
    }

    if (len > 0) {
        size_t total = (size_t)len;
        size_t written = 0;
        while (written < total) {
            ssize_t n = write(fd, buf + written, total - written);
            if (n < 0) {
                if (errno == EINTR) {
                    continue;
                }
                perror("write alert.log");
                close(fd);
                return -1;
            }
            written += (size_t)n;
        }
    }

    if (close(fd) != 0) {
        perror("close alert.log");
        return -1;
    }

    return 0;
}

int analyze_log_mmap(const char *filepath, const char *keyword, int save_to_report) {
    if (!filepath || !keyword || keyword[0] == '\0') {
        fprintf(stderr, "[ERROR] 잘못된 검색 인자입니다.\n");
        return -1;
    }

    int fd = open(filepath, O_RDONLY);
    if (fd < 0) {
        perror("open log file");
        return -1;
    }

    struct stat st;
    if (fstat(fd, &st) != 0) {
        perror("fstat");
        close(fd);
        return -1;
    }

    if (st.st_size == 0) {
        printf("[INFO] 빈 파일입니다: %s\n", filepath);
        close(fd);
        return 0;
    }

    size_t map_len = (size_t)st.st_size;
    char *mapped = mmap(NULL, map_len, PROT_READ, MAP_PRIVATE, fd, 0);
    if (mapped == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return -1;
    }

#if defined(MADV_SEQUENTIAL)
    madvise(mapped, map_len, MADV_SEQUENTIAL);
#endif

    int match_count = 0;
    size_t line_no = 1;
    const char *cur = mapped;
    const char *end = mapped + map_len;

    printf("\n=== mmap 검색 결과 (파일: %s | 키워드: \"%s\") ===\n", filepath, keyword);

    while (cur < end) {
        const char *nl = memchr(cur, '\n', (size_t)(end - cur));
        size_t line_len = nl ? (size_t)(nl - cur) : (size_t)(end - cur);

        size_t clean_len = line_len;
        if (clean_len > 0 && cur[clean_len - 1] == '\r') {
            clean_len--;
        }

        char line_buf[MAX_LOG_LINE * 2];
        size_t copy_len = clean_len < sizeof(line_buf) - 1 ? clean_len : sizeof(line_buf) - 1;
        memcpy(line_buf, cur, copy_len);
        line_buf[copy_len] = '\0';

        if (strstr(line_buf, keyword) != NULL) {
            match_count++;
            printf("[Line %zu] %s\n", line_no, line_buf);

            if (save_to_report) {
                char tag[256];
                snprintf(tag, sizeof(tag), "%s:%zu", filepath, line_no);
                append_alert_report(tag, line_buf);
            }
        }

        line_no++;
        if (nl) {
            cur = nl + 1;
        } else {
            break;
        }
    }

    printf("=== 총 %d건 매칭 ===\n\n", match_count);

    if (munmap(mapped, map_len) != 0) {
        perror("munmap");
        close(fd);
        return -1;
    }

    if (close(fd) != 0) {
        perror("close");
        return -1;
    }

    return match_count;
}
