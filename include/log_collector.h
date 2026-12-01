#ifndef LOG_COLLECTOR_H
#define LOG_COLLECTOR_H

#include "common.h"
#include "ipc_sysv.h"
#include <limits.h>

/* 파이프를 통해 워커(자식) -> 마스터(부모)로 전달되는 패킷 */
#define PIPE_PACKET_MAX_BYTES 512

typedef struct {
    int channel_id;
    char line[PIPE_PACKET_MAX_BYTES - sizeof(int)];
} pipe_packet_t;

_Static_assert(sizeof(pipe_packet_t) <= PIPE_BUF, "worker pipe packets must be atomic");

/* 디렉터리 내 .log 파일 목록 자동 탐색 */
int scan_log_files(const char *dir_path, char filenames[][64], int max_files);

/* 개별 워커 프로세스 메인 루프 (자식 프로세스에서 실행) */
void run_worker_process(int channel_id, const char *filepath, int write_fd, ipc_context_t *ipc);

#endif
