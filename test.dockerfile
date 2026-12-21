# "dock" builder
FROM	alpine:latest AS builder
RUN		[ "apk", "add", "--no-cache", "gcc", "make", "musl-dev", "git" ]
WORKDIR	/build
COPY	. .
RUN		[ "make", "clean", "static" ]

# "dock" test runner
FROM	alpine:latest
COPY	--from=builder /build/dock /bin/dock
ENV		USER=somebody GROUP=testers
RUN		addgroup --gid 1000 "$GROUP" \
		&&	adduser --disabled-password --gecos "" --ingroup "$GROUP" --no-create-home --uid 1000 "$USER"
USER	somebody
WORKDIR	tests
COPY	./test-cases .
CMD		[ "/bin/sh", "test-cases" ]
