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

COMMON_OBJS = $(OBJ_DIR)/ipc_sysv.o $(OBJ_DIR)/log_collector.o $(OBJ_DIR)/sys_monitor.o

all: directories $(BIN_DIR)/logwatchd $(BIN_DIR)/logwatch_cli $(BIN_DIR)/test_ipc_client $(BIN_DIR)/stress_ipc_test

directories:
	@mkdir -p $(OBJ_DIR) $(BIN_DIR)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(BIN_DIR)/logwatchd: $(OBJ_DIR)/main_daemon.o $(COMMON_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(BIN_DIR)/logwatch_cli: $(OBJ_DIR)/admin_cli.o $(OBJ_DIR)/log_analyzer.o $(OBJ_DIR)/ipc_sysv.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(BIN_DIR)/test_ipc_client: $(OBJ_DIR)/test_ipc_client.o $(OBJ_DIR)/ipc_sysv.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(BIN_DIR)/stress_ipc_test: $(OBJ_DIR)/stress_ipc_test.o $(OBJ_DIR)/ipc_sysv.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

setup:
	./scripts/setup.sh

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)

.PHONY: all directories setup clean
