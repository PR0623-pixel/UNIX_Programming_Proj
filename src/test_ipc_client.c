#include "common.h"
#include "ipc_sysv.h"

int main(void) {
    ipc_context_t ipc;
    if (ipc_attach_client(&ipc, 1) == -1) {
        fprintf(stderr, "먼저 ./bin/logwatchd 를 실행한 상태에서 테스트하세요.\n");
        return 1;
    }

    printf("=== [구역 A IPC 단위 테스트 시작] ===\n");

    /* 1. 공유 메모리 + 세마포어 읽기 검증 */
    if (ipc_sem_lock(ipc.semid) == 0) {
        printf("[1. SHM/SEM 검증] 초기 임계치=%d, 폴링주기=%dms, 총로그=%lu\n",
               ipc.shm_ptr->alert_threshold,
               ipc.shm_ptr->poll_interval_ms,
               ipc.shm_ptr->total_lines);
        ipc_sem_unlock(ipc.semid);
    }

    /* 2. 메시지 큐로 임계치 변경 명령(mtype=2) 전송 검증 */
    ipc_msg_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.mtype = MSG_TYPE_CMD_THRESH;
    snprintf(cmd.text, MAX_LOG_LINE, "2");
    ipc_msg_send(ipc.msqid, &cmd, 0);
    printf("[2. MSGQ 명령 전송] 임계치를 2로 변경 요청 완료\n");
    usleep(300000);

    /* 3. 메시지 큐로 상태 요약 요청(mtype=3) 및 응답(mtype=4) 수신 검증 */
    memset(&cmd, 0, sizeof(cmd));
    cmd.mtype = MSG_TYPE_CMD_STAT;
    ipc_msg_send(ipc.msqid, &cmd, 0);

    ipc_msg_t resp;
    if (ipc_msg_recv(ipc.msqid, &resp, MSG_TYPE_STAT_RESP, 0) > 0) {
        printf("[3. MSGQ 통계 응답] %s\n", resp.text);
    }

    /* 4. 데몬이 보낸 긴급 알람(mtype=1)이 큐에 있으면 꺼내서 확인 */
    ipc_msg_t alert;
    int alert_cnt = 0;
    while (ipc_msg_recv(ipc.msqid, &alert, MSG_TYPE_ALERT, 1) > 0) {
        printf("[4. MSGQ 알람 수신] %s\n", alert.text);
        alert_cnt++;
    }
    if (alert_cnt == 0) {
        printf("[4. MSGQ 알람 확인] 현재 큐에 대기 중인 긴급 알람 없음 (log_gen.sh 실행 후 재확인 가능)\n");
    }

    ipc_detach_client(&ipc);
    printf("=== [구역 A IPC 단위 테스트 종료] ===\n");
    return 0;
}
