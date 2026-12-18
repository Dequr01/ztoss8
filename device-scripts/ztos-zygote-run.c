#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

extern char **environ;
static volatile sig_atomic_t g_child_pid = 0;

static void forward_sig(int sig) {
	if (g_child_pid > 0) {
		kill((pid_t)g_child_pid, sig);
	}
}

static int append_str(char **buf, size_t *len, size_t *cap, const char *s) {
	size_t slen = strlen(s) + 1;
	if (*len + slen > *cap) {
		size_t ncap = (*cap ? *cap * 2 : 4096);
		while (ncap < *len + slen) {
			ncap *= 2;
		}
		char *nb = realloc(*buf, ncap);
		if (!nb) {
			return -1;
		}
		*buf = nb;
		*cap = ncap;
	}
	memcpy(*buf + *len, s, slen);
	*len += slen;
	return 0;
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s <script.py> [args...]\n", argv[0]);
		return 2;
	}

	const char *rt = getenv("XDG_RUNTIME_DIR");
	char spath[PATH_MAX];
	if (rt && *rt) {
		snprintf(spath, sizeof(spath), "%s/ztos-zygote", rt);
	} else {
		snprintf(spath, sizeof(spath), "/run/user/%u/ztos-zygote", (unsigned)getuid());
	}

	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		execvp(argv[1], &argv[1]);
		return 127;
	}

	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	if (strlen(spath) >= sizeof(addr.sun_path)) {
		close(fd);
		execvp(argv[1], &argv[1]);
		return 127;
	}
	strcpy(addr.sun_path, spath);
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		close(fd);
		execvp(argv[1], &argv[1]);
		return 127;
	}

	char cwd[PATH_MAX];
	if (!getcwd(cwd, sizeof(cwd))) {
		strcpy(cwd, "/");
	}
	char argc_str[32];
	snprintf(argc_str, sizeof(argc_str), "%d", argc - 2);

	char *payload = NULL;
	size_t plen = 0, pcap = 0;
	if (append_str(&payload, &plen, &pcap, argv[1]) < 0 ||
	    append_str(&payload, &plen, &pcap, cwd) < 0 ||
	    append_str(&payload, &plen, &pcap, argc_str) < 0) {
		free(payload);
		close(fd);
		execvp(argv[1], &argv[1]);
		return 127;
	}
	for (int i = 2; i < argc; i++) {
		if (append_str(&payload, &plen, &pcap, argv[i]) < 0) {
			free(payload);
			close(fd);
			execvp(argv[1], &argv[1]);
			return 127;
		}
	}
	for (char **e = environ; e && *e; e++) {
		if (append_str(&payload, &plen, &pcap, *e) < 0) {
			free(payload);
			close(fd);
			execvp(argv[1], &argv[1]);
			return 127;
		}
	}

	uint8_t hdr[9] = { 'z', 't', 'o', 's', '1',
		(uint8_t)(plen & 0xff),
		(uint8_t)((plen >> 8) & 0xff),
		(uint8_t)((plen >> 16) & 0xff),
		(uint8_t)((plen >> 24) & 0xff) };

	int fds[3] = { STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO };
	char cbuf[CMSG_SPACE(sizeof(fds))];
	struct iovec iov[2] = {
		{ .iov_base = hdr, .iov_len = sizeof(hdr) },
		{ .iov_base = payload, .iov_len = plen },
	};
	struct msghdr msg = {
		.msg_iov = iov,
		.msg_iovlen = 2,
		.msg_control = cbuf,
		.msg_controllen = sizeof(cbuf),
	};
	struct cmsghdr *cm = CMSG_FIRSTHDR(&msg);
	cm->cmsg_level = SOL_SOCKET;
	cm->cmsg_type = SCM_RIGHTS;
	cm->cmsg_len = CMSG_LEN(sizeof(fds));
	memcpy(CMSG_DATA(cm), fds, sizeof(fds));

	ssize_t sent = sendmsg(fd, &msg, 0);
	if (sent < 0) {
		free(payload);
		close(fd);
		execvp(argv[1], &argv[1]);
		return 127;
	}
	size_t total = sizeof(hdr) + plen;
	size_t off = (size_t)sent;
	while (off < total) {
		const char *p = off < sizeof(hdr) ? (const char *)hdr + off : payload + (off - sizeof(hdr));
		size_t rem = off < sizeof(hdr) ? sizeof(hdr) - off : total - off;
		ssize_t w = write(fd, p, rem);
		if (w <= 0) {
			if (w < 0 && errno == EINTR) {
				continue;
			}
			free(payload);
			close(fd);
			return 1;
		}
		off += (size_t)w;
	}
	free(payload);

	struct sigaction sa = { .sa_handler = forward_sig };
	sigemptyset(&sa.sa_mask);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);

	FILE *fp = fdopen(fd, "r");
	if (!fp) {
		close(fd);
		return 1;
	}
	char line[128];
	int exit_code = 0;
	while (fgets(line, sizeof(line), fp)) {
		long val = 0;
		if (sscanf(line, "pid %ld", &val) == 1 && val > 0) {
			g_child_pid = (sig_atomic_t)val;
		} else if (sscanf(line, "exit %ld", &val) == 1) {
			exit_code = (int)val;
			break;
		}
	}
	fclose(fp);
	return exit_code;
}
