cat << 'EOF' > scripts/log_gen.sh
#!/usr/bin/env bash
LOG_DIR="/tmp/logwatch/logs"

if [ ! -d "$LOG_DIR" ]; then
    echo "에러: $LOG_DIR 가 없습니다. ./scripts/setup.sh 를 먼저 실행하세요."
    exit 1
fi

echo "실시간 다중 로그 생성을 시작합니다. (중지: Ctrl+C)"
SERVICES=("web.log" "auth.log" "db.log")
LEVELS=("INFO" "INFO" "INFO" "WARN" "ERROR" "CRITICAL")
MESSAGES=(
    "GET /api/v1/users 200 OK"
    "User login succeeded (uid=1004)"
    "Query executed in 12ms"
    "High memory latency detected on pool-2"
    "Connection refused from 192.168.1.45"
    "CRITICAL: Disk I/O timeout or deadlock occurred!"
)

while true; do
    SVC=${SERVICES[$RANDOM % ${#SERVICES[@]}]}
    LVL=${LEVELS[$RANDOM % ${#LEVELS[@]}]}
    MSG=${MESSAGES[$RANDOM % ${#MESSAGES[@]}]}
    TS=$(date "+%Y-%m-%d %H:%M:%S")

    echo "[$TS] [$LVL] $MSG" >> "$LOG_DIR/$SVC"
    sleep 0.5
done
EOF
chmod +x scripts/log_gen.sh
