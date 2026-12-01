#!/usr/bin/env bash
set -e

BASE_DIR="/tmp/logwatch"
LOG_DIR="$BASE_DIR/logs"
REPORT_DIR="$BASE_DIR/reports"
KEY_FILE="$BASE_DIR/ipc.key"

echo "[1/3] 작업 디렉터리 및 권한(0750) 설정..."
mkdir -p "$LOG_DIR" "$REPORT_DIR"
chmod 750 "$BASE_DIR" "$LOG_DIR" "$REPORT_DIR"

echo "[2/3] ftok() 키 생성용 기준 파일 생성..."
touch "$KEY_FILE"
chmod 644 "$KEY_FILE"

echo "[3/3] 초기 모니터링 대상 로그 파일 생성..."
touch "$LOG_DIR/web.log" "$LOG_DIR/auth.log" "$LOG_DIR/db.log"
chmod 640 "$LOG_DIR"/*.log

echo "초기화 완료: $BASE_DIR"
ls -la "$BASE_DIR"
