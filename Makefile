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

SRCS = $(wildcard $(SRC_DIR)/*.c)
# main이 포함된 실행 파일별 분리 예시
COMMON_OBJS = $(OBJ_DIR)/ipc_sysv.o $(OBJ_DIR)/log_collector.o $(OBJ_DIR)/log_analyzer.o $(OBJ_DIR)/sys_monitor.o

all: directories $(BIN_DIR)/logwatchd $(BIN_DIR)/logwatch_cli

directories:
	@mkdir -p $(OBJ_DIR) $(BIN_DIR)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(BIN_DIR)/logwatchd: $(OBJ_DIR)/main_daemon.o $(OBJ_DIR)/worker.o $(COMMON_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(BIN_DIR)/logwatch_cli: $(OBJ_DIR)/admin_cli.o $(COMMON_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)

.PHONY: all directories clean
