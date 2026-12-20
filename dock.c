/*
dock - A minimal `pid 1` process for Docker containers.

Copyright (C) 2026 Maxim Konakov

This program is free software: you can redistribute it
and/or modify it under the terms of the GNU General Public
License as published by the Free Software Foundation,
version 3 only.

This program is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public
License along with this program. If not, see:
https://www.gnu.org/licenses/gpl-3.0.html
*/

#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <err.h>
#include <getopt.h>
#include <time.h>
#include <spawn.h>

// logging
static
unsigned log_level = 0u;

#define log_info(fmt, ...) ({	\
	if(log_level > 1u)	\
		warnx("[info] " fmt __VA_OPT__(,) __VA_ARGS__);	\
})

#define log_info_errno(fmt, ...) ({	\
	if(log_level > 1u)	\
		warn("[info] " fmt __VA_OPT__(,) __VA_ARGS__);	\
})

#define log_warn(fmt, ...) ({	\
	if(log_level > 0u)	\
		warnx("[warn] " fmt __VA_OPT__(,) __VA_ARGS__);	\
})

#define log_warn_errno(fmt, ...) ({	\
	if(log_level > 0u)	\
		warn("[warn] " fmt __VA_OPT__(,) __VA_ARGS__);	\
})

#define log_err(fmt, ...)		 warnx("[error] " fmt __VA_OPT__(,) __VA_ARGS__)
#define log_err_errno(fmt, ...)	 warn("[error] " fmt __VA_OPT__(,) __VA_ARGS__)

// termination
#define die(fmt, ...)		errx(EXIT_FAILURE, "[error] " fmt __VA_OPT__(,) __VA_ARGS__)
#define die_errno(fmt, ...)	err(EXIT_FAILURE, "[error] " fmt __VA_OPT__(,) __VA_ARGS__)

// logger control
enum logger_action {
	LOG_STDERR,
	LOG_APPEND,
	LOG_REPLACE,
	LOG_ROTATE
};

// log rotation
static
void rename_log_file(char* const arg) {
	// open directory
	const char* name = arg;
	const char* dir = ".";
	char* const sep = strrchr(arg, '/');

	if (sep) {
		if (sep[1] == 0)
			die("log file name looks like a directory");

		*sep = 0;
		name = sep + 1;
		dir = arg;
	}

	const int dirfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);	// O_PATH ?

	if (dirfd == -1)
		die_errno("cannot open log directory");

	// check if it's a file
	struct stat info;

	if (fstatat(dirfd, name, &info, AT_SYMLINK_NOFOLLOW) == -1) {
		if (errno == ENOENT)
			goto done;

		die_errno("cannot stat log file");
	}

	if (!S_ISREG(info.st_mode))
		die("log file name does not refer to a regular file");

	// check access
	if (faccessat(dirfd, name, W_OK, AT_EACCESS) == -1)
		die_errno("cannot access log file");

	// don't rename an empty file
	if (info.st_size == 0)
		goto done;

	// get timestamp
	struct timespec ts;
	struct tm tm;

	if (clock_gettime(CLOCK_REALTIME, &ts) == -1 || !gmtime_r(&ts.tv_sec, &tm))
		die_errno("cannot read current time");

	// compose new file name
	char buff[100];

	snprintf(
		buff, sizeof(buff),
		"%04d-%02d-%02d_%02d-%02d-%02d-%09ld.log",
		tm.tm_year + 1900,
		tm.tm_mon + 1,
		tm.tm_mday,
		tm.tm_hour,
		tm.tm_min,
		tm.tm_sec,
		ts.tv_nsec
	);

	// rename
	if (renameat(dirfd, name, dirfd, buff) == -1)
		die_errno("cannot rename log file");

done:
	if (sep)
		*sep = '/';

	close(dirfd);
}

// signal names
static
const char* sig2str(const int sig) {
	switch (sig) {
		case SIGINT:	return "SIGINT";
		case SIGTERM:	return "SIGTERM";
		case SIGQUIT:	return "SIGQUIT";
		case SIGHUP:	return "SIGHUP";
		case SIGPWR:	return "SIGPWR";
		default: 		return "<unexpected signal>";
	}
}

// start process
static
pid_t start_command(char* argv[], sigset_t* const waitmask) {
	// block the signals we want to consume
	sigemptyset(waitmask);

	sigaddset(waitmask, SIGINT);
	sigaddset(waitmask, SIGTERM);
	sigaddset(waitmask, SIGQUIT);
	sigaddset(waitmask, SIGHUP);
	sigaddset(waitmask, SIGPWR);
	sigaddset(waitmask, SIGCHLD);

	sigset_t original_mask;

	sigprocmask(SIG_BLOCK, waitmask, &original_mask);

	// become a subreaper
	if (getpid() != 1 && prctl(PR_SET_CHILD_SUBREAPER, 1L))
		die_errno("cannot become a subreaper");

	// just in case
	fflush(NULL);

	// start command
	pid_t child_pid;
	posix_spawnattr_t attr;

	if (posix_spawnattr_init(&attr)
	|| posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGMASK)
	|| posix_spawnattr_setsigmask(&attr, &original_mask))
		die_errno("cannot set up process");

	if (posix_spawnp(&child_pid, argv[0], NULL, &attr, argv, environ))
		die_errno("cannot start process");

	posix_spawnattr_destroy(&attr);
	log_info("pid %jd: started", (intmax_t)child_pid);

	return child_pid;
}

// signal forwarding
static
void send_signal(const pid_t pid, const int sig) {
	const char* const op = (pid > 0) ? "forward" : "broadcast";

	if (kill(pid, sig))
		log_warn_errno("cannot %s %s", op, sig2str(sig));
	else
		log_info("%s: %s", op, sig2str(sig));
}

// usage string
#define XSTR(x) #x
#define STR(x) XSTR(x)

#ifndef PROG
#error "program name is not defined"
#endif

#ifndef VER
#error "version string is not defined"
#endif

_Static_assert(sizeof(STR(VER)) > 1, "version string is empty");
_Static_assert(sizeof(STR(PROG)) > 1, "program name string is empty");

static
const char usage_string[] =
"Usage:\n"
"  " STR(PROG) " [OPTS...] CMD [ARGS...]\n"
"\n"
"Start command CMD, and wait for it and all its descendants to complete,\n"
"while forwarding signals and reaping zombies.\n"
"\n"
"Options:\n"
"  -b,--broadcast\n"
"      Forward signals to all processes, not just CMD.\n"
"  -n,--notify\n"
"      Send SIGHUP to all remaining processes when CMD terminates.\n"
"  -e,--error-notify\n"
"      Send SIGHUP to all remaining processes when CMD terminates with\n"
"      non-zero exit code.\n"
"  --append-log FILE\n"
"      Redirect STDERR and append to the given FILE.\n"
"  --replace-log FILE\n"
"      Redirect STDERR to the given FILE.\n"
"  --rotate-log FILE\n"
"      Redirect STDERR to the given FILE. Rename previous log file if one exists.\n"
"      Old log name is constructed as the current UTC timestamp formatted like\n"
"      \"YYYY-MM-DD_hh-mm-ss-nnnnnnnnn.log\".\n"
"  -v,--verbose\n"
"      More verbose output; may be given more than once.\n"
"  --version\n"
"      Show version and exit.\n"
"  -h,--help\n"
"      Show this help and exit.\n";

static __attribute__((noreturn))
void usage_exit(void) {
	(void)!write(STDERR_FILENO, usage_string, sizeof(usage_string) - 1);
	exit(EXIT_FAILURE);
}

// the program
int main(int argc, char* argv[]) {
	// display usage string if no parameters given
	if (argc == 1)
		usage_exit();

	// parse options
	static
	const struct option long_options[] = {
		{ "help", no_argument, NULL, 'h' },
		{ "verbose", no_argument, NULL, 'v' },
		{ "broadcast", no_argument, NULL, 'b' },
		{ "append-log", required_argument, NULL, LOG_APPEND },
		{ "replace-log", required_argument, NULL, LOG_REPLACE },
		{ "rotate-log", required_argument, NULL, LOG_ROTATE },
		{ "notify", no_argument, NULL, 'n' },
		{ "error-notify", no_argument, NULL, 'e' },
		{ "version", no_argument, NULL, 'V' },
		{ 0 }
	};

	char* log_name = NULL;
	enum logger_action log_act = LOG_STDERR;
	int c, want_broadcast = 0, want_notify = 0, want_error = 0;

	while ((c = getopt_long(argc, argv, "+:hvbne", long_options, NULL)) != -1) {
		switch(c) {
			case 'b':
				// broadcast signals
				want_broadcast = 1;
				break;

			case 'n':
				// signal main exit
				want_notify = 1;

				if (want_error) {
					log_warn("`-n` option overwrites `-e`");
					want_error = 0;
				}

				break;

			case 'e':
				// signal main failure
				if (want_notify)
					log_warn("`-e` option is meaningless in the presence of `-n`");
				else
					want_error = 1;

				break;

			case LOG_APPEND:
			case LOG_REPLACE:
			case LOG_ROTATE:
				// logger redirect
				if (strlen(optarg) == 0)
					die("empty log file name");

				log_name = optarg;
				log_act = c;
				break;

			case 'v':
				// log level
				++log_level;
				break;

			case 'h':
				// help
				usage_exit();

			case 'V':
				// version
				return write(STDERR_FILENO, STR(VER) "\n", sizeof(STR(VER))) != sizeof(STR(VER));

			case '?':
				die("unrecognised option `%s`", argv[optind - 1]);

			case ':':
				die("missing argument for option `%s`", argv[optind - 1]);

			default:
				die("bug in option parser");
		}
	}

	// check if there is a command
	if (optind >= argc)
		die("missing command");

	// STDERR redirect
	if (log_act != LOG_STDERR) {
		if (log_act == LOG_ROTATE)
			rename_log_file(log_name);

		const int flags = O_WRONLY
						| O_CREAT
						| O_NOCTTY
						| ((log_act == LOG_APPEND) ? O_APPEND : O_TRUNC);

		const int fd = open(log_name, flags, 0600);

		if (fd == -1 || dup2(fd, STDERR_FILENO) == -1)
			die_errno("cannot open log file");

		close(fd);
	}

	// make STDERR line-buffered
	setvbuf(stderr, NULL, _IOLBF, 0);

	// start command
	sigset_t waitmask;
	pid_t child_pid = start_command(&argv[optind], &waitmask);

	// don't need these
	fclose(stdin);
	fclose(stdout);

	// main loop
	const pid_t sig_pid = want_broadcast ? ((getpid() == 1) ? -1 : -child_pid) : child_pid;
	int exit_code = 0;

	for (;;) {
		// wait for signals
		int sig;

		if (sigwait(&waitmask, &sig))
			die("signal wait failed");

		// signal mapping
		switch (sig) {
			case SIGINT:
			case SIGTERM:
			case SIGQUIT:
			case SIGHUP:
			case SIGPWR:
				send_signal(sig_pid, sig);
				continue;

			case SIGCHLD:
				break;

			default:
				log_warn("ignored unexpected signal %d", sig);
				continue;
		}

		// reap zombies
		int status, should_notify = 0;
		pid_t pid;

		while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
			// exit code
			if (WIFEXITED(status))
				status = WEXITSTATUS(status);
			else if (WIFSIGNALED(status))
				status = 128 + WTERMSIG(status);
			else
				continue;

			// main command termination
			if (pid == child_pid) {
				child_pid = 0;
				exit_code = status;
				should_notify = want_notify || (want_error && status);
			}

			log_info("pid %jd: exited with code %d", (intmax_t)pid, status);
		}

		// exit when no more children left
		if (pid == -1) {
			if (errno == ECHILD)
				return exit_code;

			die_errno("process wait failed");
		}

		// notify remaining processes
		if (should_notify) {
			should_notify = 0;
			send_signal((sig_pid > 0) ? -sig_pid : sig_pid, SIGHUP);
		}
	}
}
