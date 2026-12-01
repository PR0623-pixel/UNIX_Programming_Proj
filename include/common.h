#ifndef COMMON_H
#define COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/shm.h>
#include <sys/sem.h>

/* VirtualBox 공유 폴더 이슈 방지를 위해 /tmp 하위 네이티브 경로 사용 */
#define BASE_WORK_DIR   "/tmp/logwatch"
#define LOG_WATCH_DIR   "/tmp/logwatch/logs"
#define REPORT_DIR      "/tmp/logwatch/reports"
#define FTOK_KEY_PATH   "/tmp/logwatch/ipc.key"

#define PROJ_ID_MSG     10
#define PROJ_ID_SHM     20
#define PROJ_ID_SEM     30

/* macOS 메시지 큐 기본 한도(2048B)를 고려한 안전한 페이로드 크기 */
#define MAX_LOG_LINE    512
#define MAX_CHANNELS    8

/* 메시지 큐 mtype 정의 */
#define MSG_TYPE_ALERT      1   /* 긴급 알람 (Daemon -> CLI) */
#define MSG_TYPE_CMD_THRESH 2   /* 임계치 변경 명령 (CLI -> Daemon) */
#define MSG_TYPE_CMD_STAT   3   /* 통계 조회 요청 (CLI -> Daemon) */
#define MSG_TYPE_STAT_RESP  4   /* 통계 조회 응답 (Daemon -> CLI) */

/* Linux는 union semun 직접 선언 필요, macOS는 sys/sem.h에 내장[cite: 55] */
#if defined(__linux__)
union semun {
    int val;
    struct semid_ds *buf;
    unsigned short *array;
};
#endif

/* 메시지 큐 구조체[cite: 23] */
typedef struct {
    long mtype;
    int channel_id;
    int severity;               /* 0: INFO, 1: WARN, 2: CRITICAL */
    char text[MAX_LOG_LINE];
} ipc_msg_t;

/* 공유 메모리 상태 테이블 구조체[cite: 6] */
typedef struct {
    int daemon_running;
    int alert_threshold;        /* 1분당 에러 임계치 (동적 변경 가능) */
    int poll_interval_ms;       /* 시스템 부하에 따라 자동 조절되는 수집 주기 */
    double load_avg_1m;         /* 최근 1분 시스템 평균 부하 */
    unsigned long total_lines;
    unsigned long error_counts[MAX_CHANNELS];
    char channel_names[MAX_CHANNELS][64];
    pid_t worker_pids[MAX_CHANNELS];
} shared_state_t;

#endif
