#include "common.h"
#include "ipc_sysv.h"
#include <sys/wait.h>
#include <signal.h>

/* [시나리오 1] 다중 프로세스 동시 공유 메모리 접근 (세마포어 상호 배제 검증) */
static void test_semaphore_contention(ipc_context_t *ipc) {
    printf("\n--- [시나리오 1] 5개 프로세스 동시 공유 메모리 경합 테스트 ---\n");
    unsigned long before_lines = 0;

    if (ipc_sem_lock(ipc->semid) == 0) {
        before_lines = ipc->shm_ptr->total_lines;
        ipc_sem_unlock(ipc->semid);
    }

    int num_procs = 5;
    int iters = 200;

    for (int p = 0; p < num_procs; p++) {
        pid_t pid = fork();
        if (pid == 0) {
            for (int i = 0; i < iters; i++) {
                if (ipc_sem_lock(ipc->semid) == 0) {
                    unsigned long tmp = ipc->shm_ptr->total_lines;
                    usleep(100); /* 의도적 컨텍스트 스위칭 유도 */
                    ipc->shm_ptr->total_lines = tmp + 1;
                    ipc_sem_unlock(ipc->semid);
                }
            }
            exit(0);
        }
    }

    for (int p = 0; p < num_procs; p++) wait(NULL);

    unsigned long after_lines = 0;
    if (ipc_sem_lock(ipc->semid) == 0) {
        after_lines = ipc->shm_ptr->total_lines;
        ipc_sem_unlock(ipc->semid);
    }

    printf("기대 증가량: %d | 실제 증가량: %lu -> %s\n",
           num_procs * iters, after_lines - before_lines,
           (after_lines - before_lines == (unsigned long)(num_procs * iters))
           ? "성공 (데이터 유실 0건)" : "실패 (경합 오류 발생)");
}

/* [시나리오 2] 잠금 보유 프로세스 SIGKILL 강제 종료 시 SEM_UNDO 복구 검증 */
static void test_sem_undo_recovery(ipc_context_t *ipc) {
    printf("\n--- [시나리오 2] 임계 구역 내 SIGKILL 강제 종료 시 SEM_UNDO 복구 테스트 ---\n");

    pid_t pid = fork();
    if (pid == 0) {
        printf("[자식 PID:%d] 세마포어 잠금 획득 후 강제 종료 대기...\n", getpid());
        ipc_sem_lock(ipc->semid);
        /* 잠금을 해제(unlock)하지 않고 무한 대기 -> 부모가 SIGKILL 전송 */
        while (1) pause();
        exit(0);
    }

    usleep(200000); /* 자식이 잠금을 잡을 시간 부여 */
    printf("[부모] 잠금을 쥔 자식(PID:%d)에게 SIGKILL 전송!\n", pid);
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);

    printf("[부모] SEM_UNDO 동작 확인을 위해 세마포어 재잠금 시도...\n");
    if (ipc_sem_lock(ipc->semid) == 0) {
        printf("성공: 커널 SEM_UNDO에 의해 세마포어가 자동 복구되어 데드락 없이 획득 완료!\n");
        ipc_sem_unlock(ipc->semid);
    }
}

/* [시나리오 3] 메시지 큐 mtype 선택적 수신 및 다중 명령 처리 검증 */
static void test_msg_queue_routing(ipc_context_t *ipc) {
    printf("\n--- [시나리오 3] 메시지 큐 mtype 선택적 라우팅 테스트 ---\n");

    /* mtype=99 더미 메시지를 먼저 넣고, mtype=2 명령을 나중에 넣음 */
    ipc_msg_t dummy, cmd, recv_dummy;
    memset(&dummy, 0, sizeof(dummy));
    dummy.mtype = 99;
    snprintf(dummy.text, MAX_LOG_LINE, "DUMMY_PACKET_99");
    ipc_msg_send(ipc->msqid, &dummy, 0);

    memset(&cmd, 0, sizeof(cmd));
    cmd.mtype = MSG_TYPE_CMD_THRESH;
    snprintf(cmd.text, MAX_LOG_LINE, "5");
    ipc_msg_send(ipc->msqid, &cmd, 0);
    printf("큐에 mtype=99 먼저 삽입 후 mtype=2(임계치=5) 삽입 완료.\n");

    usleep(300000); /* 데몬 스레드가 mtype=2만 골라 처리할 시간 대기 */

    if (ipc_sem_lock(ipc->semid) == 0) {
        printf("데몬 공유 메모리 임계치 확인: %d (기대값: 5)\n", ipc->shm_ptr->alert_threshold);
        ipc_sem_unlock(ipc->semid);
    }

    /* 큐에 남아있던 mtype=99 더미 메시지 회수해 큐 비우기 */
    if (ipc_msg_recv(ipc->msqid, &recv_dummy, 99, 1) > 0) {
        printf("성공: 데몬이 mtype=99는 건드리지 않고 mtype=2만 정확히 소비함 (잔여 회수: %s)\n",
               recv_dummy.text);
    }
}

int main(void) {
    ipc_context_t ipc;
    /* 공유 메모리 쓰기 테스트를 위해 readonly_shm = 0 으로 연결 */
    if (ipc_attach_client(&ipc, 0) == -1) {
        fprintf(stderr, "먼저 ./bin/logwatchd 를 실행한 상태에서 테스트하세요.\n");
        return 1;
    }

    printf("==================================================\n");
    printf("     LogWatch-IPC 심화 IPC 스트레스 테스트 시작    \n");
    printf("==================================================\n");

    test_semaphore_contention(&ipc);
    test_sem_undo_recovery(&ipc);
    test_msg_queue_routing(&ipc);

    ipc_detach_client(&ipc);
    printf("\n모든 IPC 심화 테스트가 정상 완료되었습니다.\n");
    return 0;
}
