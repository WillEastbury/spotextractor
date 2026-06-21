# spotextractor — pure C, no library dependencies.
# HTTPS/TLS is delegated to the `curl` binary at runtime.

CC      ?= cc
CSTD    ?= c11
CFLAGS  ?= -std=$(CSTD) -O2 -Wall -Wextra -Wshadow -Wpointer-arith \
           -Wstrict-prototypes -Wmissing-prototypes -D_GNU_SOURCE -g
LDFLAGS ?=

BIN     := spotextractor
BUILD   := build
SRCDIR  := src

SRCS    := $(wildcard $(SRCDIR)/*.c)
OBJS    := $(patsubst $(SRCDIR)/%.c,$(BUILD)/%.o,$(SRCS))
DEPS    := $(OBJS:.o=.d)

.PHONY: all clean test run

all: $(BIN)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

$(BUILD)/%.o: $(SRCDIR)/%.c | $(BUILD)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD) $(BIN)

run: $(BIN)
	./$(BIN)

-include $(DEPS)
