# Makefile - du an quan ly su kien (IT4062)
#
#   make            bien dich server
#   make test       chay unit test (thu vien protocol, SHA-256)
#   make gui        bien dich client giao dien Qt (bin/client_gui)
#   make run        chay server tren cong 5500
#   make debug      chay server voi log muc DEBUG
#   make clean      xoa file bien dich
#
# Server can thu vien SQLite: sudo apt install libsqlite3-dev

CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Wno-unused-parameter -O2 -g -D_GNU_SOURCE -Iinclude
LDFLAGS ?=
LDLIBS  ?=
LDLIBS  += -lsqlite3

PORT ?= 5500
DB   ?= events.db

SRC_COMMON   := $(wildcard src/common/*.c)
SRC_SERVER   := $(wildcard src/server/*.c)
SRC_HANDLERS := $(wildcard src/handlers/*.c)
SRC_DB       := $(wildcard src/db/*.c)
SRC_CLIENT   := $(wildcard src/client/*.c)

SERVER_SRC := $(SRC_COMMON) $(SRC_SERVER) $(SRC_HANDLERS) $(SRC_DB)
SERVER_OBJ := $(SERVER_SRC:.c=.o)

CLIENT_SRC := $(SRC_COMMON) $(SRC_CLIENT)
CLIENT_OBJ := $(CLIENT_SRC:.c=.o)

.PHONY: all server client gui test test-c test-limits test-integration run debug clean

all: server client

server: bin/server

bin/server: $(SERVER_OBJ)
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(LDLIBS)
	@echo "Da bien dich $@"

client: bin/client
bin/client: $(CLIENT_OBJ)
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Client Qt: can sudo apt install qt6-base-dev cmake
gui:
	cmake -S src/gui -B build/gui -DCMAKE_BUILD_TYPE=Release
	cmake --build build/gui -j

test: bin/test_protocol bin/test_sha256
	./bin/test_protocol
	./bin/test_sha256

test-c: all
	python3 tests/test_c.py
	python3 tests/test_client.py

test-limits: all
	python3 tests/test_limits.py

test-integration: all
	python3 tests/test_integration.py

bin/test_protocol: tests/test_protocol.c $(SRC_COMMON)
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ $^

bin/test_sha256: tests/test_sha256.c src/common/sha256.c
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ $^

run: bin/server
	./bin/server $(PORT) $(DB)

debug: bin/server
	LOG_LEVEL=3 ./bin/server $(PORT) $(DB)

# -MMD ghi lai cac file .h da dung, de sua .h thi bien dich lai dung file .c
%.o: %.c
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

-include $(SERVER_OBJ:.o=.d) $(CLIENT_OBJ:.o=.d)

clean:
	rm -f $(SERVER_OBJ) $(CLIENT_OBJ) $(SERVER_OBJ:.o=.d) $(CLIENT_OBJ:.o=.d) bin/server bin/client bin/test_protocol bin/test_sha256 bin/client_gui
	rm -rf build
	@echo "Da don sach"
