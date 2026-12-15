# Build with:  make            (Termux: pkg install clang make libsqlite libcurl cjson)
# Container/dev without headers: make SHIM=/path/to/shim
CC      ?= clang
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror=implicit-function-declaration -Iinclude $(EXTRA_CFLAGS)
SRCS    := $(shell find src -name '*.c')
OBJS    := $(patsubst src/%.c,build/obj/%.o,$(SRCS))
LIB_OBJS:= $(filter-out build/obj/app/main.o,$(OBJS))
ifdef SHIM
  CFLAGS += -I$(SHIM)/include
  LIBS   := $(SHIM)/lib/libsqlite3.so $(SHIM)/lib/libcurl.so $(SHIM)/lib/libcjson.so -lpthread -lm
else
  CFLAGS += $(shell pkg-config --cflags sqlite3 libcurl libcjson)
  LIBS   := $(shell pkg-config --libs sqlite3 libcurl libcjson) -lm
  ifneq ($(shell uname -o 2>/dev/null),Android)
    LIBS += -lpthread
  endif
endif
UNIT    := $(wildcard tests/unit/test_*.c)
UNIT_BIN:= $(patsubst tests/unit/%.c,build/tests/%,$(UNIT))

all: build/aip-engine
-include $(OBJS:.o=.d)
build/aip-engine: $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LIBS)
build/obj/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@
build/tests/%: tests/unit/%.c $(LIB_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Itests/unit $< $(LIB_OBJS) -o $@ $(LIBS)
test: $(UNIT_BIN)
	@for t in $(UNIT_BIN); do echo "== $$t"; ASAN_OPTIONS=detect_leaks=0 ./$$t || exit 1; done
clean:
	rm -rf build
.PHONY: all test clean
