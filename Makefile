BIN    := dock
CFILES := dock.c
CFLAGS := -s -Os -std=c11 -Wall -Wextra

.PHONY: local static clean test

# local build
local: $(BIN)

$(BIN): $(CFILES)
	$(CC) $(CFLAGS) -DPROG=$@ -o $@ $(CFILES)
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
