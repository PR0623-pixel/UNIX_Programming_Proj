#include "common.h"
#include "ipc_sysv.h"
#include "log_analyzer.h"
#include <limits.h>
#include <signal.h>

static volatile sig_atomic_t g_monitor_stop = 0;
static int g_input_eof = 0;

static void handle_monitor_sigint(int sig) {
    (void)sig;
    g_monitor_stop = 1;
}

static int read_int_input(const char *prompt, int *out_val) {
    char input[64];
    printf("%s", prompt);
    fflush(stdout);

    if (fgets(input, sizeof(input), stdin) == NULL) {
        g_input_eof = 1;
        return 1;
    }
    size_t input_len = strlen(input);
    if (input_len > 0 && input[input_len - 1] != '\n' && !feof(stdin)) {
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {
        }
        printf("[WARN] 입력이 너무 깁니다.\n");
        return -1;
    }

    char *end = NULL;
    errno = 0;
    long value = strtol(input, &end, 10);
    while (end && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) {
        end++;
    }
    if (end == input || !end || *end != '\0' || errno == ERANGE ||
        value < INT_MIN || value > INT_MAX) {
        printf("[WARN] 숫자를 정확히 입력해 주세요.\n");
        return -1;
    }
    *out_val = (int)value;
    return 0;
}

static int read_line_input(const char *prompt, char *buf, size_t size) {
    printf("%s", prompt);
    fflush(stdout);

    if (fgets(buf, (int)size, stdin) == NULL) {
        g_input_eof = 1;
        buf[0] = '\0';
        return 1;
    }

    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') {
        buf[len - 1] = '\0';
    } else if (!feof(stdin)) {
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {
        }
        buf[0] = '\0';
        printf("[WARN] 입력이 너무 깁니다.\n");
        return -1;
    }
    return 0;
}

static void show_dashboard(ipc_context_t *ctx) {
    if (!ctx || !ctx->shm_ptr) {
        printf("[ERROR] 공유 메모리가 연결되어 있지 않습니다.\n");
        return;
    }

    if (ipc_sem_lock(ctx->semid) != 0) {
        perror("ipc_sem_lock");
        return;
    }

    shared_state_t snap = *(ctx->shm_ptr);

    if (ipc_sem_unlock(ctx->semid) != 0) {
        perror("ipc_sem_unlock");
    }

    printf("\n==================== [ 실시간 모니터링 대시보드 ] ====================\n");
    if (!snap.daemon_running) {
        printf("[WARN] 데몬이 종료되었거나 중지 중입니다. (IPC 자원이 정리되었을 수 있습니다.)\n");
    }
    printf("데몬 상태      : %s\n", snap.daemon_running ? "RUNNING" : "STOPPED");
    printf("알람 임계치    : %d\n", snap.alert_threshold);
    printf("수집 주기      : %d ms\n", snap.poll_interval_ms);
    printf("1분 평균 부하  : %.2f\n", snap.load_avg_1m);
    printf("전체 처리 라인 : %lu\n", snap.total_lines);
    printf("--------------------------------------------------------------------\n");
    printf("%-8s %-10s %-24s %-12s\n", "CH", "WORKER PID", "CHANNEL NAME", "ERROR COUNT");
    printf("--------------------------------------------------------------------\n");

    for (int i = 0; i < MAX_CHANNELS; i++) {
        const char *ch_name = snap.channel_names[i][0] != '\0' ? snap.channel_names[i] : "-";
        if (snap.worker_pids[i] > 0 || snap.error_counts[i] > 0 || snap.channel_names[i][0] != '\0') {
            printf("%-8d %-10d %-24s %-12lu\n",
                   i,
                   (int)snap.worker_pids[i],
                   ch_name,
                   snap.error_counts[i]);
        }
    }
    printf("====================================================================\n\n");
}

static void change_threshold(ipc_context_t *ctx) {
    int new_thresh = 0;
    if (read_int_input("새 알람 임계치 입력: ", &new_thresh) != 0) {
        return;
    }

    if (new_thresh <= 0) {
        printf("[WARN] 임계치는 1 이상의 값이어야 합니다.\n");
        return;
    }

    ipc_msg_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.mtype = MSG_TYPE_CMD_THRESH;
    msg.channel_id = -1;
    msg.severity = 0;
    snprintf(msg.text, sizeof(msg.text), "%d", new_thresh);

    if (ipc_msg_send(ctx->msqid, &msg, 0) != 0) {
        perror("ipc_msg_send (MSG_TYPE_CMD_THRESH)");
        return;
    }

    printf("[OK] 알람 임계치 변경 명령(%d)을 전송했습니다.\n\n", new_thresh);
}

static void monitor_alerts_loop(ipc_context_t *ctx) {
    struct sigaction sa, old_sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_monitor_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* EINTR로 msgrcv를 깨우기 위해 SA_RESTART 미사용 */

    if (sigaction(SIGINT, &sa, &old_sa) != 0) {
        perror("sigaction");
        return;
    }

    g_monitor_stop = 0;
    printf("\n[실시간 알람 모니터 모드] 긴급 알람 대기 중... (메뉴로 돌아가려면 Ctrl+C)\n\n");

    while (!g_monitor_stop) {
        ipc_msg_t msg;
        memset(&msg, 0, sizeof(msg));

        ssize_t n = ipc_msg_recv(ctx->msqid, &msg, MSG_TYPE_ALERT, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EIDRM || errno == EINVAL) {
                printf("\n[INFO] 메시지 큐가 종료되었습니다.\n");
                g_monitor_stop = 1;
                break;
            }
            perror("ipc_msg_recv (MSG_TYPE_ALERT)");
            break;
        }

        const char *sev_str = "INFO";
        if (msg.severity == 1) {
            sev_str = "WARN";
        } else if (msg.severity >= 2) {
            sev_str = "CRITICAL";
        }

        printf("[ALERT][CH %d][%s] %s\n", msg.channel_id, sev_str, msg.text);
        fflush(stdout);
    }

    sigaction(SIGINT, &old_sa, NULL);
    printf("\n[INFO] 실시간 알람 모니터 모드를 종료했습니다.\n\n");
}

static void search_logs_menu(void) {
    char filepath[256];
    char keyword[128];
    int save_flag = 0;

    if (read_line_input("검색할 로그 파일 경로 (예: " LOG_WATCH_DIR "/web.log): ",
                        filepath, sizeof(filepath)) != 0) {
        return;
    }
    if (filepath[0] == '\0') {
        printf("[WARN] 파일 경로가 비어 있습니다.\n");
        return;
    }

    if (read_line_input("검색 키워드 (예: CRITICAL, ERROR, 192.168): ",
                        keyword, sizeof(keyword)) != 0) {
        return;
    }
    if (keyword[0] == '\0') {
        printf("[WARN] 키워드가 비어 있습니다.\n");
        return;
    }

    if (read_int_input("매칭 결과를 " REPORT_DIR "/alert.log에 저장할까요? (1: 예, 0: 아니오): ", &save_flag) != 0) {
        return;
    }
    if (save_flag != 0 && save_flag != 1) {
        printf("[WARN] 1 또는 0을 입력해 주세요.\n");
        return;
    }

    if (analyze_log_mmap(filepath, keyword, save_flag) != 0) {
        printf("[ERROR] 로그 검색에 실패했습니다.\n");
    }
}

static void print_cli_menu(void) {
    printf("====================================\n");
    printf("       LogWatch 관리자 CLI\n");
    printf("====================================\n");
    printf("[1] 실시간 대시보드 보기\n");
    printf("[2] 알람 임계치 동적 변경\n");
    printf("[3] 실시간 알람 모니터 모드\n");
    printf("[4] 과거 로그 고속 검색 (mmap)\n");
    printf("[0] 종료\n");
    printf("------------------------------------\n");
}

int main(void) {
    ipc_context_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.msqid = -1;
    ctx.shmid = -1;
    ctx.semid = -1;

    if (ipc_attach_client(&ctx, 1) != 0) {
        printf("[WARN] 실행 중인 데몬 IPC에 연결하지 못했습니다.\n");
        printf("[INFO] [4] 과거 로그 고속 검색(mmap)은 단독으로 사용할 수 있으며, [1~3]은 데몬 실행 후 이용하세요.\n\n");
        ctx.shm_ptr = NULL;
        ctx.msqid = -1;
        ctx.semid = -1;
        ctx.shmid = -1;
    } else {
        printf("[OK] 데몬 IPC 연결 완료 (msqid=%d, shmid=%d, semid=%d)\n\n",
               ctx.msqid, ctx.shmid, ctx.semid);
    }

    int running = 1;
    while (running) {
        int choice = -1;
        print_cli_menu();
        if (read_int_input("메뉴 선택: ", &choice) != 0) {
            if (g_input_eof) {
                running = 0;
            }
            continue;
        }

        switch (choice) {
            case 1:
                if (!ctx.shm_ptr) {
                    printf("[WARN] 데몬이 실행 중이지 않아 대시보드를 볼 수 없습니다.\n\n");
                } else {
                    show_dashboard(&ctx);
                }
                break;
            case 2:
                if (ctx.msqid < 0) {
                    printf("[WARN] 데몬 메시지 큐에 연결되어 있지 않습니다.\n\n");
                } else {
                    change_threshold(&ctx);
                }
                break;
            case 3:
                if (ctx.msqid < 0) {
                    printf("[WARN] 데몬 메시지 큐에 연결되어 있지 않습니다.\n\n");
                } else {
                    monitor_alerts_loop(&ctx);
                }
                break;
            case 4:
                search_logs_menu();
                break;
            case 0:
                running = 0;
                break;
            default:
                printf("[WARN] 올바른 메뉴 번호를 선택해 주세요.\n\n");
                break;
        }
        if (g_input_eof) {
            running = 0;
        }
    }

    if (ctx.shm_ptr != NULL || ctx.msqid >= 0 || ctx.semid >= 0 || ctx.shmid >= 0) {
        ipc_detach_client(&ctx);
    }

    printf("관리자 CLI를 종료합니다.\n");
    return 0;
}
