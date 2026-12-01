#!/usr/bin/env bash
set -euo pipefail

# 사용법: ./scripts/rotate.sh [대상_디렉터리] [임계_바이트] [백업_디렉터리]
LOG_DIR="${1:-${LOG_WATCH_DIR:-/tmp/logwatch/logs}}"
MAX_BYTES="${2:-1048576}"  # 기본 1MB
ARCHIVE_DIR="${3:-/tmp/logwatch/archive}"

if [ ! -d "$LOG_DIR" ]; then
    echo "[ERROR] 로그 디렉터리가 존재하지 않습니다: $LOG_DIR" >&2
    exit 1
fi

mkdir -p "$ARCHIVE_DIR"

shopt -s nullglob
log_files=("$LOG_DIR"/*.log)

if [ ${#log_files[@]} -eq 0 ]; then
    echo "[INFO] 로테이션할 .log 파일이 없습니다: $LOG_DIR"
    exit 0
fi

timestamp="$(date +%Y%m%d_%H%M%S)"
rotated_count=0

for logfile in "${log_files[@]}"; do
    if [ ! -f "$logfile" ]; then
        continue
    fi

    # macOS와 Linux 모두 호환되도록 wc -c로 바이트 크기 확인
    size_bytes="$(wc -c < "$logfile" | tr -d '[:space:]')"

    if [ "$size_bytes" -ge "$MAX_BYTES" ]; then
        base_name="$(basename "$logfile" .log)"
        archived_log="$ARCHIVE_DIR/${base_name}_${timestamp}.log"

        echo "[ROTATE] $logfile (${size_bytes}B >= ${MAX_BYTES}B) -> $archived_log"

        # 기존 로그 파일을 백업 경로로 이동
        mv "$logfile" "$archived_log"

        # 새 빈 로그 파일 생성 (워커가 새 inode를 인지할 수 있도록 준비)
        : > "$logfile"
        chmod 0644 "$logfile"

        # 백업 파일 gzip 압축
        gzip -f "$archived_log"
        echo "[COMPRESSED] ${archived_log}.gz"

        rotated_count=$((rotated_count + 1))
    fi
done

echo "[DONE] 총 ${rotated_count}개 로그 파일 로테이션 완료."
