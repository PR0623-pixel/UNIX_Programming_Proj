#include "ipc_sysv.h"

int ipc_init_server(ipc_context_t *ctx) {
    key_t key_msg, key_shm, key_sem;
    union semun sem_arg;

    memset(ctx, 0, sizeof(ipc_context_t));
    ctx->msqid = -1;
    ctx->shmid = -1;
    ctx->semid = -1;

    /* 1. ftok()로 3종의 고유 키 생성 */
    if ((key_msg = ftok(FTOK_KEY_PATH, PROJ_ID_MSG)) == -1 ||
        (key_shm = ftok(FTOK_KEY_PATH, PROJ_ID_SHM)) == -1 ||
        (key_sem = ftok(FTOK_KEY_PATH, PROJ_ID_SEM)) == -1) {
        perror("ftok failed (setup.sh 실행 여부를 확인하세요)");
        return -1;
    }

    /* 2. 메시지 큐 생성 */
    ctx->msqid = msgget(key_msg, IPC_CREAT | 0660);
    if (ctx->msqid == -1) {
        perror("msgget failed");
        return -1;
    }

    /* 3. 공유 메모리 생성 및 연결 */
    ctx->shmid = shmget(key_shm, sizeof(shared_state_t), IPC_CREAT | 0660);
    if (ctx->shmid == -1) {
        perror("shmget failed");
        ipc_cleanup_server(ctx);
        return -1;
    }

    ctx->shm_ptr = (shared_state_t *)shmat(ctx->shmid, NULL, 0);
    if (ctx->shm_ptr == (void *)-1) {
        perror("shmat failed");
        ctx->shm_ptr = NULL;
        ipc_cleanup_server(ctx);
        return -1;
    }
    memset(ctx->shm_ptr, 0, sizeof(shared_state_t));

    /* 4. 세마포어 생성 및 값 1로 초기화 */
    ctx->semid = semget(key_sem, 1, IPC_CREAT | 0660);
    if (ctx->semid == -1) {
        perror("semget failed");
        ipc_cleanup_server(ctx);
        return -1;
    }

    sem_arg.val = 1;
    if (semctl(ctx->semid, 0, SETVAL, sem_arg) == -1) {
        perror("semctl SETVAL failed");
        ipc_cleanup_server(ctx);
        return -1;
    }

    return 0;
}

int ipc_attach_client(ipc_context_t *ctx, int readonly_shm) {
    key_t key_msg, key_shm, key_sem;

    if ((key_msg = ftok(FTOK_KEY_PATH, PROJ_ID_MSG)) == -1 ||
        (key_shm = ftok(FTOK_KEY_PATH, PROJ_ID_SHM)) == -1 ||
        (key_sem = ftok(FTOK_KEY_PATH, PROJ_ID_SEM)) == -1) {
        perror("ftok failed");
        return -1;
    }

    if ((ctx->msqid = msgget(key_msg, 0)) == -1 ||
        (ctx->shmid = shmget(key_shm, sizeof(shared_state_t), 0)) == -1 ||
        (ctx->semid = semget(key_sem, 1, 0)) == -1) {
        perror("IPC get failed (데몬이 실행 중인지 확인하세요)");
        return -1;
    }

    int shmflg = readonly_shm ? SHM_RDONLY : 0;
    ctx->shm_ptr = (shared_state_t *)shmat(ctx->shmid, NULL, shmflg);
    if (ctx->shm_ptr == (void *)-1) {
        perror("shmat failed");
        return -1;
    }
    return 0;
}

int ipc_sem_lock(int semid) {
    struct sembuf op = {0, -1, SEM_UNDO};
    while (semop(semid, &op, 1) == -1) {
        if (errno == EINTR) continue;
        perror("semop lock failed");
        return -1;
    }
    return 0;
}

int ipc_sem_unlock(int semid) {
    struct sembuf op = {0, 1, SEM_UNDO};
    while (semop(semid, &op, 1) == -1) {
        if (errno == EINTR) continue;
        perror("semop unlock failed");
        return -1;
    }
    return 0;
}

int ipc_msg_send(int msqid, const ipc_msg_t *msg, int nowait) {
    size_t payload_sz = sizeof(ipc_msg_t) - sizeof(long);
    int flags = nowait ? IPC_NOWAIT : 0;
    return msgsnd(msqid, msg, payload_sz, flags);
}

ssize_t ipc_msg_recv(int msqid, ipc_msg_t *msg, long msgtyp, int nowait) {
    size_t payload_sz = sizeof(ipc_msg_t) - sizeof(long);
    int flags = nowait ? IPC_NOWAIT : 0;
    return msgrcv(msqid, msg, payload_sz, msgtyp, flags);
}

void ipc_cleanup_server(ipc_context_t *ctx) {
    if (ctx->shm_ptr && ctx->shm_ptr != (void *)-1) {
        shmdt(ctx->shm_ptr);
        ctx->shm_ptr = NULL;
    }
    if (ctx->msqid != -1) msgctl(ctx->msqid, IPC_RMID, NULL);
    if (ctx->shmid != -1) shmctl(ctx->shmid, IPC_RMID, NULL);
    if (ctx->semid != -1) semctl(ctx->semid, 0, IPC_RMID);
}

void ipc_detach_client(ipc_context_t *ctx) {
    if (ctx->shm_ptr && ctx->shm_ptr != (void *)-1) {
        shmdt(ctx->shm_ptr);
        ctx->shm_ptr = NULL;
    }
}
