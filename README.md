## `dock`: A minimal `pid 1` process for Docker containers.

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0#license-text)

`dock` spawns a single child process, then waits for it and its descendants to complete, while
reaping zombie processes and forwarding Unix signals.

### Purpose
In a Docker container an `init` process is **not** needed when there is only one process
running, or that process can handle its child processes itself. Examples of scenarios where
`init` **is** required are:
* There are multiple processes in the container, all started as traditional Unix daemons
  via a starter script. Here the container runtime only sees the starter script exiting quickly,
  so it considers the container finished and tears down the remaining processes (via `kill -9`).
  To keep the daemons running there must be a `pid 1` process that waits for all of them to terminate.
  In a Docker container `pid 1` also has to forward signals to the daemons.
* There is a forking Web server that starts a process on each connection, and then leaves those
  children running unattended. Here again, SIGTERM from the container runtime kills only the main
  process, while others are subsequently wiped out via `kill -9`. To make sure existing
  connections are all served to completion there must be an `init` process that waits for those
  children after the main server process has died.

### Details
The main child process is spawned as a child of `dock` in a new session (`setsid(2)`); `dock`
itself remains `pid 1` and waits. `dock` exits with the exit code of the main command. By default
`dock` does not produce any log unless a fatal error occurs, but there is an option to make
the log output more verbose.

The program forwards the following Unix signals:
* SIGINT
* SIGTERM
* SIGQUIT
* SIGHUP
* SIGPWR

By default, signals are forwarded only to the main command; use `--broadcast` to forward them
to all descendant processes. Also, there are options to send SIGHUP to all descendants
when the main command terminates.

`dock` can redirect or rotate STDERR. By default `dock` writes its own log to STDERR and
passes that handle to the child process as-is. Options `--append-log`, `--replace-log`, and
`--rotate-log` redirect STDERR to a file instead; the child inherits the redirected handle. All
STDERR manipulation happens before the main command is started.

Overall, `dock` is intentionally minimal: it does not supervise, restart, or manage services.
In other words, it is not a `systemd` or `s6` replacement.

### Invocation
```
▶ ./dock --help
Usage:
  dock [OPTS...] CMD [ARGS...]

Start command CMD, and wait for it and all its descendants to complete,
while forwarding signals and reaping zombies.

Options:
  -b,--broadcast
      Forward signals to all processes, not just CMD.
  -n,--notify
      Send SIGHUP to all remaining processes when CMD terminates.
  -e,--error-notify
      Send SIGHUP to all remaining processes when CMD terminates with
      non-zero exit code.
  --append-log FILE
      Redirect STDERR and append to the given FILE.
  --replace-log FILE
      Redirect STDERR to the given FILE.
  --rotate-log FILE
      Redirect STDERR to the given FILE. Rename previous log file if one exists.
      Old log name is constructed as the current UTC timestamp formatted like
      "YYYY-MM-DD_hh-mm-ss-nnnnnnnnn.log".
  -v,--verbose
      More verbose output; may be given more than once.
  --version
      Show version and exit.
  -h,--help
      Show this help and exit.
```

### Building
* `make` to build the `dock` executable.
* `make static` for a statically linked version (useful for containers).

A dockerfile for `dock` usually looks like this (local build):
```dockerfile
# "dock" builder
FROM    alpine:latest AS builder
RUN     [ "apk", "add", "--no-cache", "gcc", "make", "musl-dev", "git" ]
WORKDIR /build
COPY    . .
RUN     [ "make", "clean", "static" ]

# target container
FROM    <whatever>
COPY    --from=builder /build/dock /bin/dock
<...>
ENTRYPOINT [ "/bin/dock" ]    # maybe
```

### License
This software is licensed under the GNU General Public License v3.0. It is designed to execute
and manage independent third-party programs. Those programs are separate works and are not
subject to this software's license merely because they are executed, managed or distributed
alongside it. Each third-party program remains subject to its own license.
