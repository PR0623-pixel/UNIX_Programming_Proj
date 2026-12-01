#include "common.h"
#include "log_analyzer.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>

static int contains_bytes(const char *line, size_t line_len,
                          const char *keyword, size_t keyword_len) {
    if (keyword_len > line_len) {
        return 0;
    }

    for (size_t i = 0; i <= line_len - keyword_len; i++) {
        if (memcmp(line + i, keyword, keyword_len) == 0) {
            return 1;
        }
    }
    return 0;
}

int analyze_log_mmap(const char *filepath, const char *keyword, int save_report) {
    if (!filepath || filepath[0] == '\0' || !keyword || keyword[0] == '\0') {
        fprintf(stderr, "[ERROR] 파일 경로와 검색 키워드는 비어 있을 수 없습니다.\n");
        return -1;
    }

    int input_fd = open(filepath, O_RDONLY);
    if (input_fd == -1) {
        perror("open log file");
        return -1;
    }

    struct stat st;
    if (fstat(input_fd, &st) == -1) {
        perror("fstat log file");
        close(input_fd);
        return -1;
    }
    if (!S_ISREG(st.st_mode)) {
        fprintf(stderr, "[ERROR] 일반 파일만 검색할 수 있습니다: %s\n", filepath);
        close(input_fd);
        return -1;
    }
    if (st.st_size == 0) {
        printf("[INFO] 검색할 내용이 없는 빈 파일입니다.\n");
        close(input_fd);
        return 0;
    }

    void *mapping = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, input_fd, 0);
    if (mapping == MAP_FAILED) {
        perror("mmap log file");
        close(input_fd);
        return -1;
    }
    close(input_fd);

    FILE *report = NULL;
    if (save_report) {
        char report_path[512];
        int path_len = snprintf(report_path, sizeof(report_path), "%s/alert.log", REPORT_DIR);
        if (path_len < 0 || (size_t)path_len >= sizeof(report_path)) {
            fprintf(stderr, "[ERROR] 결과 파일 경로가 너무 깁니다.\n");
            munmap(mapping, (size_t)st.st_size);
            return -1;
        }

        int report_fd = open(report_path, O_WRONLY | O_CREAT | O_TRUNC, 0640);
        if (report_fd == -1) {
            perror("open report file (먼저 ./scripts/setup.sh를 실행하세요)");
            munmap(mapping, (size_t)st.st_size);
            return -1;
        }
        report = fdopen(report_fd, "w");
        if (!report) {
            perror("fdopen report file");
            close(report_fd);
            munmap(mapping, (size_t)st.st_size);
            return -1;
        }
    }

    const char *data = mapping;
    const size_t keyword_len = strlen(keyword);
    size_t line_start = 0;
    size_t matches = 0;

    for (size_t pos = 0; pos <= (size_t)st.st_size; pos++) {
        if (pos != (size_t)st.st_size && data[pos] != '\n') {
            continue;
        }

        size_t line_end = pos;
        size_t line_len = line_end - line_start;
        if (contains_bytes(data + line_start, line_len, keyword, keyword_len)) {
            if (fwrite(data + line_start, 1, line_len, stdout) != line_len ||
                (pos < (size_t)st.st_size && fputc('\n', stdout) == EOF)) {
                perror("write matching log line");
                if (report) fclose(report);
                munmap(mapping, (size_t)st.st_size);
                return -1;
            }
            if (report &&
                (fwrite(data + line_start, 1, line_len, report) != line_len ||
                 (pos < (size_t)st.st_size && fputc('\n', report) == EOF))) {
                perror("write report");
                fclose(report);
                munmap(mapping, (size_t)st.st_size);
                return -1;
            }
            matches++;
        }
        line_start = pos + 1;
    }

    if (report && fclose(report) != 0) {
        perror("close report file");
        munmap(mapping, (size_t)st.st_size);
        return -1;
    }
    if (munmap(mapping, (size_t)st.st_size) == -1) {
        perror("munmap log file");
        return -1;
    }

    printf("[INFO] 검색 완료: %zu개 행이 일치했습니다.\n", matches);
    if (save_report) {
        printf("[INFO] 검색 결과 저장: %s/alert.log\n", REPORT_DIR);
    }
    return 0;
}
