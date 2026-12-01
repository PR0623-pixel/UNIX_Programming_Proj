#include "common.h"
#include "ipc_sysv.h"
#include "log_collector.h"
#include "sys_monitor.h"
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <time.h>

#define AUTO_ARCHIVE_BYTES (100 * 1024) /* 100KB 초과 시 자동 gzip 아카이빙 */

static ipc_context_t g_ipc;
static volatile sig_atomic_t g_daemon_running = 1;
static int g_pipe_fd[2] = {-1, -1};
static int g_channel_count = 0;
static int g_bg_mode = 0;

/* 시그널 핸들러: Ctrl+C 또는 kill(SIGTERM) 수신 시 안전한 종료 */
static void daemon_sig_handler(int sig) {
    (void)sig;
    g_daemon_running = 0;
}

/* 진짜 유닉스 데몬화 (fork -> setsid -> umask -> dup2 리다이렉션) */
static void daemonize_process(void) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("daemon fork failed");
        exit(1);
    }
    if (pid > 0) {
        printf("[DAEMON] 백그라운드 데몬 시작 완료 (Daemon PID: %d)\n", pid);
        printf("[DAEMON] 로그 확인: tail -f /tmp/logwatch/daemon.log | 종료: kill -TERM %d\n", pid);
        exit(0);
    }

    if (setsid() < 0) {
        perror("setsid failed");
        exit(1);
    }

    umask(027);

    int null_fd = open("/dev/null", O_RDONLY);
    int log_fd = open("/tmp/logwatch/daemon.log", O_WRONLY | O_CREAT | O_APPEND, 0640);
    if (null_fd != -1) {
        dup2(null_fd, STDIN_FILENO);
        close(null_fd);
    }
    if (log_fd != -1) {
        dup2(log_fd, STDOUT_FILENO);
        dup2(log_fd, STDERR_FILENO);
        close(log_fd);
    }
}

/* fork() + execvp()를 이용해 대용량 로그를 백업 후 gzip으로 압축 */
static void archive_large_log(const char *filename) {
    char src_path[1024], dst_path[1024];
    snprintf(src_path, sizeof(src_path), "%s/%.63s", LOG_WATCH_DIR, filename);

    struct stat st;
    if (stat(src_path, &st) != 0 || st.st_size < AUTO_ARCHIVE_BYTES) {
        return;
    }

    mkdir("/tmp/logwatch/archive", 0750);
    snprintf(dst_path, sizeof(dst_path), "/tmp/logwatch/archive/%.63s.%ld", filename, (long)time(NULL));

    /* 원본을 아카이브 경로로 이동(rename) 후 새 빈 로그 파일 생성 */
    if (rename(src_path, dst_path) == 0) {
        int new_fd = open(src_path, O_WRONLY | O_CREAT | O_TRUNC, 0640);
        if (new_fd != -1) close(new_fd);

        pid_t pid = fork();
        if (pid == 0) {
            char *args[] = {"gzip", "-f", dst_path, NULL};
            execvp("gzip", args);
            perror("execvp gzip failed");
            exit(1);
        } else if (pid > 0) {
            waitpid(pid, NULL, 0);
            printf(">>> [ARCHIVE] %s 크기 초과(%lldB) -> %s.gz 압축 완료\n",
                   filename, (long long)st.st_size, dst_path);
            fflush(stdout);
        }
    }
}

/* 로그 심각도 분석 */
static int classify_severity(const char *line) {
    if (strstr(line, "CRITICAL") != NULL || strstr(line, "ERROR") != NULL) return 2;
    if (strstr(line, "WARN") != NULL) return 1;
    return 0;
}

/* [Thread 1] 파이프 수신 및 공유 메모리 통계 갱신 / 긴급 알람 발송 */
static void *pipe_receiver_thread(void *arg) {
    (void)arg;
    pipe_packet_t pkt;
    size_t packet_bytes = 0;

    while (g_daemon_running) {
        ssize_t n = read(g_pipe_fd[0], (char *)&pkt + packet_bytes,
                         sizeof(pkt) - packet_bytes);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                perror("read worker pipe");
                break;
            }
            usleep(50000);
            continue;
        }
        if (n == 0) {
            usleep(50000);
            continue;
        }
        packet_bytes += (size_t)n;
        if (packet_bytes != sizeof(pkt)) continue;
        packet_bytes = 0;

        int sev = classify_severity(pkt.line);
        int ch = pkt.channel_id;
        if (ch < 0 || ch >= g_channel_count) continue;

        int trigger_alert = 0;
        unsigned long cur_err = 0;
        int cur_thresh = 0;
        char ch_name[64] = {0};

        if (ipc_sem_lock(g_ipc.semid) == 0) {
            g_ipc.shm_ptr->total_lines++;
            if (sev >= 2) {
                g_ipc.shm_ptr->error_counts[ch]++;
            }
            cur_err = g_ipc.shm_ptr->error_counts[ch];
            cur_thresh = g_ipc.shm_ptr->alert_threshold;
            snprintf(ch_name, sizeof(ch_name), "%.63s", g_ipc.shm_ptr->channel_names[ch]);

            if (sev >= 2 && cur_thresh > 0 && (cur_err % (unsigned long)cur_thresh == 0)) {
                trigger_alert = 1;
            }
            ipc_sem_unlock(g_ipc.semid);
        }

        const char *sev_str = (sev == 2) ? "CRIT/ERR" : (sev == 1 ? "WARN" : "INFO");
        printf("[LOG][%s][%s] %s\n", ch_name, sev_str, pkt.line);
        fflush(stdout);

        if (trigger_alert) {
            ipc_msg_t alert_msg;
            memset(&alert_msg, 0, sizeof(alert_msg));
            alert_msg.mtype = MSG_TYPE_ALERT;
            alert_msg.channel_id = ch;
            alert_msg.severity = 2;
            snprintf(alert_msg.text, MAX_LOG_LINE,
                     "[ALERT] %s 에러 누적 %lu회 (임계치 %d 도달): %.380s",
                     ch_name, cur_err, cur_thresh, pkt.line);

            if (ipc_msg_send(g_ipc.msqid, &alert_msg, 1) == 0) {
                printf(">>> [QUEUE SENT] 긴급 알람 전송 완료 (%s)\n", ch_name);
                fflush(stdout);
            }
        }
    }
    return NULL;
}

/* [Thread 2] CLI 제어 명령 처리, 시스템 부하 감시, 자동 아카이빙 검사 */
static void *cmd_and_sys_thread(void *arg) {
    (void)arg;
    ipc_msg_t cmd_msg;
    int tick = 0;

    while (g_daemon_running) {
        /* 1. 임계치 변경 명령 수신 (mtype = 2) */
        if (ipc_msg_recv(g_ipc.msqid, &cmd_msg, MSG_TYPE_CMD_THRESH, 1) > 0) {
            int new_thresh = atoi(cmd_msg.text);
            if (new_thresh > 0 && ipc_sem_lock(g_ipc.semid) == 0) {
                g_ipc.shm_ptr->alert_threshold = new_thresh;
                ipc_sem_unlock(g_ipc.semid);
                printf(">>> [CMD] 알람 임계치가 %d(으)로 변경되었습니다.\n", new_thresh);
                fflush(stdout);
            }
        }

        /* 2. 통계 요약 요청 수신 (mtype = 3) */
        if (ipc_msg_recv(g_ipc.msqid, &cmd_msg, MSG_TYPE_CMD_STAT, 1) > 0) {
            ipc_msg_t resp;
            memset(&resp, 0, sizeof(resp));
            resp.mtype = MSG_TYPE_STAT_RESP;
            if (ipc_sem_lock(g_ipc.semid) == 0) {
                snprintf(resp.text, MAX_LOG_LINE,
                         "Total=%lu | Thresh=%d | Poll=%dms | Load1m=%.2f | MasterRSS=%ldKB",
                         g_ipc.shm_ptr->total_lines,
                         g_ipc.shm_ptr->alert_threshold,
                         g_ipc.shm_ptr->poll_interval_ms,
                         g_ipc.shm_ptr->load_avg_1m,
                         get_process_rss_kb(getpid()));
                ipc_sem_unlock(g_ipc.semid);
            }
            ipc_msg_send(g_ipc.msqid, &resp, 1);
        }

        /* 3. 매 2초마다 시스템 부하 감시 및 로그 크기 아카이빙 검사 */
        if (++tick >= 20) {
            tick = 0;
            double load1m = get_system_load_1m();
            int new_poll = (load1m > 2.0) ? 1000 : ((load1m > 1.0) ? 500 : 200);

            char names_copy[MAX_CHANNELS][64];
            if (ipc_sem_lock(g_ipc.semid) == 0) {
                g_ipc.shm_ptr->load_avg_1m = load1m;
                g_ipc.shm_ptr->poll_interval_ms = new_poll;
                for (int i = 0; i < g_channel_count; i++) {
                    snprintf(names_copy[i], 64, "%.63s", g_ipc.shm_ptr->channel_names[i]);
                }
                ipc_sem_unlock(g_ipc.semid);
            }

            for (int i = 0; i < g_channel_count; i++) {
                archive_large_log(names_copy[i]);
            }
        }

        usleep(100000);
    }
    return NULL;
}

int main(int argc, char *argv[]) {
    if (argc > 1 && strcmp(argv[1], "-d") == 0) {
        g_bg_mode = 1;
        daemonize_process();
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = daemon_sig_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    print_system_banner();

    if (ipc_init_server(&g_ipc) == -1) {
        fprintf(stderr, "IPC 초기화 실패. ./scripts/setup.sh 및 ./scripts/cleanup.sh를 확인하세요.\n");
        return 1;
    }

    g_ipc.shm_ptr->daemon_running = 1;
    g_ipc.shm_ptr->alert_threshold = 3;
    g_ipc.shm_ptr->poll_interval_ms = 200;

    char filenames[MAX_CHANNELS][64];
    g_channel_count = scan_log_files(LOG_WATCH_DIR, filenames, MAX_CHANNELS);
    if (g_channel_count <= 0) {
        fprintf(stderr, "감시할 .log 파일이 %s 에 없습니다.\n", LOG_WATCH_DIR);
        ipc_cleanup_server(&g_ipc);
        return 1;
    }

    if (pipe(g_pipe_fd) == -1) {
        perror("pipe failed");
        ipc_cleanup_server(&g_ipc);
        return 1;
    }
    int flags = fcntl(g_pipe_fd[0], F_GETFL, 0);
    fcntl(g_pipe_fd[0], F_SETFL, flags | O_NONBLOCK);

    for (int i = 0; i < g_channel_count; i++) {
        snprintf(g_ipc.shm_ptr->channel_names[i], 64, "%.63s", filenames[i]);
        char filepath[1024];
        snprintf(filepath, sizeof(filepath), "%s/%.63s", LOG_WATCH_DIR, filenames[i]);

        pid_t pid = fork();
        if (pid == 0) {
            close(g_pipe_fd[0]);
            run_worker_process(i, filepath, g_pipe_fd[1], &g_ipc);
            exit(0);
        } else if (pid > 0) {
            g_ipc.shm_ptr->worker_pids[i] = pid;
            printf("[DAEMON] 워커 생성 완료 -> 채널[%d]: %s (PID: %d)\n", i, filenames[i], pid);
        }
    }

    close(g_pipe_fd[1]);

    pthread_t tid_recv, tid_cmd;
    pthread_create(&tid_recv, NULL, pipe_receiver_thread, NULL);
    pthread_create(&tid_cmd, NULL, cmd_and_sys_thread, NULL);

    printf("[DAEMON] LogWatch-IPC 마스터 데몬 가동 시작 (모드: %s)\n",
           g_bg_mode ? "Background(-d)" : "Foreground");
    fflush(stdout);

    while (g_daemon_running) {
        sleep(1);
    }

    printf("\n[DAEMON] 종료 신호 수신. 자원 정리 중...\n");
    g_ipc.shm_ptr->daemon_running = 0;

    pthread_join(tid_recv, NULL);
    pthread_join(tid_cmd, NULL);

    for (int i = 0; i < g_channel_count; i++) {
        pid_t wpid = g_ipc.shm_ptr->worker_pids[i];
        if (wpid > 0) {
            kill(wpid, SIGTERM);
            waitpid(wpid, NULL, 0);
        }
    }

    close(g_pipe_fd[0]);
    ipc_cleanup_server(&g_ipc);
    printf("[DAEMON] 모든 IPC 객체(IPC_RMID) 및 프로세스 정리 완료.\n");
    return 0;
}
