#include "log_collector.h"
#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <signal.h>

static volatile sig_atomic_t worker_running = 1;

static void worker_sig_handler(int sig) {
    (void)sig;
    worker_running = 0;
}

/* 디렉터리에서 .log 확장자 파일 목록 탐색 */
int scan_log_files(const char *dir_path, char filenames[][64], int max_files) {
    DIR *dp = opendir(dir_path);
    if (!dp) {
        perror("opendir failed");
        return -1;
    }

    struct dirent *entry;
    int count = 0;
    while ((entry = readdir(dp)) != NULL && count < max_files) {
        if (entry->d_name[0] == '.') continue;

        size_t len = strlen(entry->d_name);
        if (len > 4 && strcmp(entry->d_name + len - 4, ".log") == 0) {
            char fullpath[512];
            snprintf(fullpath, sizeof(fullpath), "%s/%s", dir_path, entry->d_name);

            /* 읽기 권한 확인 (access 시스템 콜) */
            if (access(fullpath, R_OK) == 0) {
                snprintf(filenames[count], 64, "%.63s", entry->d_name);
                count++;
            }
        }
    }
    closedir(dp);
    return count;
}

/* 자식 프로세스(Worker): tail -f 방식으로 파일을 감시하여 파이프로 전송 */
void run_worker_process(int channel_id, const char *filepath, int write_fd, ipc_context_t *ipc) {
    signal(SIGTERM, worker_sig_handler);
    signal(SIGINT, worker_sig_handler);

    int fd = open(filepath, O_RDONLY);
    if (fd == -1) {
        perror("worker open log file failed");
        close(write_fd);
        exit(1);
    }

    struct stat st;
    if (fstat(fd, &st) == -1) {
        perror("worker fstat failed");
        close(fd);
        close(write_fd);
        exit(1);
    }

    /* 시작 시점 기존 로그 끝으로 이동 */
    off_t offset = lseek(fd, 0, SEEK_END);
    ino_t current_ino = st.st_ino;

    char read_buf[2048];
    char line_acc[MAX_LOG_LINE];
    size_t line_pos = 0;

    while (worker_running) {
        int poll_ms = 200;
        if (ipc->shm_ptr && ipc_sem_lock(ipc->semid) == 0) {
            poll_ms = ipc->shm_ptr->poll_interval_ms;
            ipc_sem_unlock(ipc->semid);
            if (poll_ms < 50) poll_ms = 50;
        }
        usleep((useconds_t)poll_ms * 1000);

        /* 로그 로테이션 감지 (경로상의 파일 inode 변경 또는 크기 축소 확인) */
        struct stat path_st;
        if (stat(filepath, &path_st) == 0) {
            if (path_st.st_ino != current_ino || path_st.st_size < offset) {
                close(fd);
                fd = open(filepath, O_RDONLY);
                if (fd == -1) continue;
                current_ino = path_st.st_ino;
                offset = 0;
            }
        }

        if (fstat(fd, &st) == -1) continue;

        /* 새로 추가된 데이터가 있으면 lseek + read로 읽기 */
        if (st.st_size > offset) {
            lseek(fd, offset, SEEK_SET);
            ssize_t n;
            while ((n = read(fd, read_buf, sizeof(read_buf))) > 0) {
                offset += n;
                for (ssize_t i = 0; i < n; i++) {
                    if (read_buf[i] == '\n') {
                        line_acc[line_pos] = '\0';
                        if (line_pos > 0) {
                            pipe_packet_t pkt;
                            pkt.channel_id = channel_id;
                            size_t packet_line_len = strlen(line_acc);
                            if (packet_line_len >= sizeof(pkt.line)) {
                                packet_line_len = sizeof(pkt.line) - 1;
                            }
                            memcpy(pkt.line, line_acc, packet_line_len);
                            pkt.line[packet_line_len] = '\0';
                            ssize_t written;
                            do {
                                written = write(write_fd, &pkt, sizeof(pkt));
                            } while (written == -1 && errno == EINTR && worker_running);
                            if (written != (ssize_t)sizeof(pkt)) {
                                if (written == -1) perror("write worker packet");
                                worker_running = 0;
                                break;
                            }
                        }
                        line_pos = 0;
                    } else if (line_pos < MAX_LOG_LINE - 1) {
                        line_acc[line_pos++] = read_buf[i];
                    }
                }
            }
        }
    }

    close(fd);
    close(write_fd);
    exit(0);
}
