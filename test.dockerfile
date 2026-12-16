# "dock" builder
FROM	alpine:latest AS builder
RUN		[ "apk", "add", "--no-cache", "gcc", "make", "musl-dev" ]
WORKDIR	/build
COPY	./Makefile ./*.c .
RUN		[ "make", "static" ]

# "dock" test runner
FROM	alpine:latest
COPY	--from=builder /build/dock /bin/dock
WORKDIR	tests
COPY	./test-cases .
ENV		PATH="/bin:/usr/bin"
CMD		[ "sh", "test-cases" ]
