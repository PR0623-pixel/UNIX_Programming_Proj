#ifndef IPC_SYSV_H
#define IPC_SYSV_H

#include "common.h"

typedef struct {
    int msqid;
    int shmid;
    int semid;
    shared_state_t *shm_ptr;
} ipc_context_t;

/* 서버(Daemon)용: IPC 객체 생성 및 초기화 */
int ipc_init_server(ipc_context_t *ctx);

/* 클라이언트(CLI)용: 기존 IPC 객체 연결 */
int ipc_attach_client(ipc_context_t *ctx, int readonly_shm);

/* 세마포어 P() / V() 연산 (SEM_UNDO 적용) */
int ipc_sem_lock(int semid);
int ipc_sem_unlock(int semid);

/* 메시지 큐 송수신 */
int ipc_msg_send(int msqid, const ipc_msg_t *msg, int nowait);
ssize_t ipc_msg_recv(int msqid, ipc_msg_t *msg, long msgtyp, int nowait);

/* 자원 해제 (서버는 IPC_RMID로 커널 객체 삭제) */
void ipc_cleanup_server(ipc_context_t *ctx);
void ipc_detach_client(ipc_context_t *ctx);

#endif
