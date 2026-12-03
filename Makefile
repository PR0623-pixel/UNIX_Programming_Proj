CC = gcc
CFLAGS = -Wall -Wextra -O2 -Iinclude -pthread
LDFLAGS = -pthread

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S), Linux)
    CFLAGS += -D_GNU_SOURCE
endif
ifeq ($(UNAME_S), Darwin)
    CFLAGS += -D_DARWIN_C_SOURCE
endif

SRC_DIR = src
OBJ_DIR = obj
BIN_DIR = bin

# 구역 A + 구역 B 공통 모듈 오브젝트
COMMON_OBJS = $(OBJ_DIR)/ipc_sysv.o \
              $(OBJ_DIR)/log_collector.o \
              $(OBJ_DIR)/log_analyzer.o \
              $(OBJ_DIR)/sys_monitor.o

# 전체 빌드 대상 실행 파일
TARGETS = $(BIN_DIR)/logwatchd \
          $(BIN_DIR)/logwatch_cli \
          $(BIN_DIR)/view_log \
          $(BIN_DIR)/test_ipc_client \
          $(BIN_DIR)/stress_ipc_test

all: directories $(TARGETS)

directories:
	@mkdir -p $(OBJ_DIR) $(BIN_DIR)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

# 1. 마스터 데몬 (구역 A)
$(BIN_DIR)/logwatchd: $(OBJ_DIR)/main_daemon.o $(COMMON_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

# 2. 관리자 CLI 클라이언트 (구역 B: log_analyzer 포함)
$(BIN_DIR)/logwatch_cli: $(OBJ_DIR)/admin_cli.o $(COMMON_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

# 3. 통합 로그 뷰어 (구역 A)
$(BIN_DIR)/view_log: $(OBJ_DIR)/view_log.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

# 4. IPC 단위/스트레스 테스트 도구 (구역 A)
$(BIN_DIR)/test_ipc_client: $(OBJ_DIR)/test_ipc_client.o $(OBJ_DIR)/ipc_sysv.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(BIN_DIR)/stress_ipc_test: $(OBJ_DIR)/stress_ipc_test.o $(OBJ_DIR)/ipc_sysv.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

setup:
	./scripts/setup.sh

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)

.PHONY: all directories setup clean
