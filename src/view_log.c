#include "common.h"
#include <dirent.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <time.h>

#define ARCHIVE_DIR "/tmp/logwatch/archive"

/* mmap을 이용해 파일의 마지막 N줄을 빠르게 출력 */
static void print_tail_mmap(const char *filepath, int max_lines) {
    int fd = open(filepath, O_RDONLY);
    if (fd == -1) {
        perror("파일 열기 실패");
        return;
    }

    struct stat st;
    if (fstat(fd, &st) == -1 || st.st_size == 0) {
        printf("  (내용이 비어 있습니다)\n");
        close(fd);
        return;
    }

    size_t sz = (size_t)st.st_size;
    char *mapped = (char *)mmap(NULL, sz, PROT_READ, MAP_PRIVATE, fd, 0);
    if (mapped == MAP_FAILED) {
        perror("mmap 실패");
        close(fd);
        return;
    }

    /* 파일 끝에서부터 역방향으로 개행 문자(\n) 위치를 찾아 시작 오프셋 계산 */
    size_t start_pos = 0;
    int newline_count = 0;
    for (size_t i = sz; i > 0; i--) {
        if (mapped[i - 1] == '\n') {
            newline_count++;
            if (newline_count > max_lines) {
                start_pos = i;
                break;
            }
        }
    }

    fwrite(mapped + start_pos, 1, sz - start_pos, stdout);
    if (mapped[sz - 1] != '\n') printf("\n");

    munmap(mapped, sz);
    close(fd);
}

/* 전체 로그 및 아카이브 현황 요약 출력 */
static void show_all_logs_summary(void) {
    printf("============================================================\n");
    printf("   LogWatch-IPC 통합 로그 뷰어 (경로: %s)\n", BASE_WORK_DIR);
    printf("============================================================\n");

    DIR *dp = opendir(LOG_WATCH_DIR);
    if (!dp) {
        fprintf(stderr, "로그 디렉터리가 없습니다. 먼저 ./scripts/setup.sh 를 실행하세요.\n");
        return;
    }

    struct dirent *entry;
    char fullpath[512];
    struct stat st;

    while ((entry = readdir(dp)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        snprintf(fullpath, sizeof(fullpath), "%s/%.255s", LOG_WATCH_DIR, entry->d_name);
        if (stat(fullpath, &st) == 0 && S_ISREG(st.st_mode)) {
            printf("\n[활성 로그] %-15s (크기: %lld bytes)\n", entry->d_name, (long long)st.st_size);
            printf("------------------------------------------------------------\n");
            print_tail_mmap(fullpath, 5); /* 최근 5줄 출력 */
        }
    }
    closedir(dp);

    /* 데몬 백그라운드 로그(/tmp/logwatch/daemon.log)가 있으면 최근 5줄 함께 표시 */
    snprintf(fullpath, sizeof(fullpath), "%s/daemon.log", BASE_WORK_DIR);
    if (stat(fullpath, &st) == 0 && S_ISREG(st.st_mode)) {
        printf("\n[데몬 시스템 로그] daemon.log (크기: %lld bytes)\n", (long long)st.st_size);
        printf("------------------------------------------------------------\n");
        print_tail_mmap(fullpath, 5);
    }

    /* 압축된 아카이브(.gz) 목록 표시 */
    DIR *adp = opendir(ARCHIVE_DIR);
    if (adp) {
        int gz_cnt = 0;
        printf("\n[압축 아카이브 목록 (%s)]\n", ARCHIVE_DIR);
        while ((entry = readdir(adp)) != NULL) {
            if (entry->d_name[0] == '.') continue;
            snprintf(fullpath, sizeof(fullpath), "%s/%.255s", ARCHIVE_DIR, entry->d_name);
            if (stat(fullpath, &st) == 0 && S_ISREG(st.st_mode)) {
                printf("  - %-30s (%lld bytes)\n", entry->d_name, (long long)st.st_size);
                gz_cnt++;
            }
        }
        if (gz_cnt == 0) printf("  (생성된 아카이브 파일 없음)\n");
        closedir(adp);
    }
    printf("============================================================\n");
    printf("사용법 팁:\n");
    printf("  ./bin/view_log                : 전체 로그 최근 5줄 및 아카이브 요약\n");
    printf("  ./bin/view_log web.log        : 특정 로그 전체 내용 출력\n");
    printf("  ./bin/view_log -f web.log     : 특정 로그 실시간 추적 (tail -f 모드)\n");
    printf("  ./bin/view_log daemon         : 백그라운드 데몬 로그 전체 출력\n");
    printf("============================================================\n");
}

int main(int argc, char *argv[]) {
    if (argc == 1) {
        show_all_logs_summary();
        return 0;
    }

    /* 실시간 추적 모드 (-f 옵션) */
    if (argc == 3 && strcmp(argv[1], "-f") == 0) {
        char path[512];
        if (strcmp(argv[2], "daemon") == 0 || strcmp(argv[2], "daemon.log") == 0) {
            snprintf(path, sizeof(path), "%s/daemon.log", BASE_WORK_DIR);
        } else {
            snprintf(path, sizeof(path), "%s/%.255s", LOG_WATCH_DIR, argv[2]);
        }
        printf("[실시간 로그 추적] %s (종료: Ctrl+C)\n", path);
        execlp("tail", "tail", "-n", "20", "-f", path, NULL);
        perror("execlp tail failed");
        return 1;
    }

    /* 특정 로그 파일 전체 출력 */
    char target_path[512];
    if (strcmp(argv[1], "daemon") == 0 || strcmp(argv[1], "daemon.log") == 0) {
        snprintf(target_path, sizeof(target_path), "%s/daemon.log", BASE_WORK_DIR);
    } else {
        snprintf(target_path, sizeof(target_path), "%s/%.255s", LOG_WATCH_DIR, argv[1]);
    }

    struct stat st;
    if (stat(target_path, &st) != 0) {
        fprintf(stderr, "파일을 찾을 수 없습니다: %s\n", target_path);
        return 1;
    }

    printf("=== [%s] 전체 로그 (크기: %lld bytes) ===\n", target_path, (long long)st.st_size);
    print_tail_mmap(target_path, 100000);
    return 0;
}
