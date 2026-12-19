BIN    := dock
CFILES := dock.c
CFLAGS := -s -Os -std=c11 -Wall -Wextra

.PHONY: local static clean test

# local build
local: $(BIN)

$(BIN): $(CFILES) ./version
	$(CC) $(CFLAGS) -DPROG=$@ -DVER=$(shell ./version) -o $@ $(CFILES)
	chmod 0711 $@

# build with static linking (used inside containers)
static: CFLAGS := -static $(CFLAGS)
static: $(BIN)

# cleanup
clean:
	$(RM) $(BIN)

# run tests
test:
	./run-tests
