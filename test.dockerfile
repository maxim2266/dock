# "dock" builder
FROM	alpine:latest AS builder
RUN		[ "apk", "add", "--no-cache", "gcc", "make", "musl-dev", "git" ]
WORKDIR	/build
COPY	. .
RUN		[ "make", "clean", "static" ]

# "dock" test runner
FROM	alpine:latest
COPY	--from=builder /build/dock /bin/dock
WORKDIR	tests
COPY	./test-cases .
CMD		[ "/bin/sh", "test-cases" ]
