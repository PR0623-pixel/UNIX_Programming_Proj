#!/usr/bin/env bash
LOG_FILE="/tmp/logwatch/logs/web.log"

if [ ! -f "$LOG_FILE" ]; then
    echo "에러: $LOG_FILE 이 없습니다. ./scripts/setup.sh 를 먼저 실행하세요."
    exit 1
fi

echo "=== [시나리오 4] 대량 로그 폭주(120KB) 및 자동 gzip 아카이빙 트리거 테스트 ==="
TS=$(date "+%Y-%m-%d %H:%M:%S")

# 약 120KB 분량의 로그를 단시간에 주입하여 AUTO_ARCHIVE_BYTES(100KB) 초과 유도
for i in $(seq 1 1500); do
    if (( i % 10 == 0 )); then
        echo "[$TS] [CRITICAL] Stress burst packet #$i - Database connection pool exhausted!" >> "$LOG_FILE"
    else
        echo "[$TS] [INFO] Stress burst packet #$i - GET /healthcheck 200 OK" >> "$LOG_FILE"
    fi
done

echo "1500줄(약 120KB) 주입 완료! 3초 후 아카이브 디렉터리를 확인합니다..."
sleep 3
ls -lh /tmp/logwatch/archive/
