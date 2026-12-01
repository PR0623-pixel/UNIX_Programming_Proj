cat << 'EOF' > scripts/cleanup.sh
#!/usr/bin/env bash
echo "=== 정리 전 System V IPC 상태 ==="
ipcs -a

# 현재 사용자 소유의 잔여 IPC 자원 제거
USER_NAME=$(whoami)
for id in $(ipcs -q | awk -v u="$USER_NAME" '$3==u {print $2}'); do ipcrm -q "$id"; done
for id in $(ipcs -m | awk -v u="$USER_NAME" '$3==u {print $2}'); do ipcrm -m "$id"; done
for id in $(ipcs -s | awk -v u="$USER_NAME" '$3==u {print $2}'); do ipcrm -s "$id"; done

echo "=== 정리 후 System V IPC 상태 ==="
ipcs -a
EOF
chmod +x scripts/cleanup.sh
