/* Starting programs. Minimal-OS has no fork: posix_spawn is the real thing
 * here, and exec "becomes" the new program by waiting for it and ending with
 * its exit code. The standard output and error of a child can go to the
 * terminal, a file, or a pipe of this program. */
#define _GNU_SOURCE
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "../process/fdop.h"
#include "syscall.h"
#include "mos.h"

extern char **__environ;

/* ---- finding a program ---- */

static int is_file(const char *p)
{
	struct mos_stat s;
	return mos2(MOS_STAT, p, &s) >= 0 && s.type == 1;
}

/* As the terminal does: the name, then with ".run" behind it. */
static int try(const char *p, char out[PATH])
{
	if (__mos_path(p, out)) return 0;
	if (is_file(out)) return 1;
	if (strlen(out) + 5 > PATH) return 0;
	strcat(out, ".run");
	return is_file(out);
}

static int find(const char *name, int search, char out[PATH])
{
	if (!search || strchr(name, '/')) return try(name, out) ? 0 : ENOENT;
	const char *path = getenv("PATH"), *end;
	if (!path || !*path) path = "/gcc/bin:/programs";
	for (;; path = end + 1) {
		char p[PATH];
		end = strchrnul(path, ':');
		size_t n = end - path;
		if (n + strlen(name) + 2 < PATH) {
			memcpy(p, path, n);
			strcpy(p + n, n ? "/" : "");
			strcat(p, name);
			if (try(p, out)) return 0;
		}
		if (!*end) break;
	}
	return ENOENT;
}

/* ---- "sh -c", for system() and popen(): one command, quotes, > and 2> ---- */

struct shell { char *text, *argv[256]; int argc; char *out, *err; int append; };

static int parse_shell(const char *cmd, struct shell *s)
{
	memset(s, 0, sizeof *s);
	char *o = s->text = malloc(strlen(cmd) + 2);
	if (!o) return ENOMEM;
	char **target = 0;
	for (;;) {
		while (*cmd == ' ' || *cmd == '\t' || *cmd == '\n') cmd++;
		if (!*cmd) break;
		if (*cmd == '>' || (cmd[0] == '2' && cmd[1] == '>')) {
			target = *cmd == '>' ? &s->out : &s->err;
			cmd += *cmd == '>' ? 1 : 2;
			if (!strncmp(cmd, "&1", 2)) { s->err = s->out ? s->out : "&1"; cmd += 2; target = 0; }
			else if (*cmd == '>') return EINVAL;    /* appending: not supported */
			continue;
		}
		if (strchr("|&;<()`$", *cmd)) return EINVAL;
		char quote = 0, *word = o;
		for (; *cmd && (quote || !strchr(" \t\n>|&;<", *cmd)); cmd++) {
			if (quote ? *cmd == quote : *cmd == '"' || *cmd == '\'') quote = quote ? 0 : *cmd;
			else if (*cmd == '\\' && quote != '\'' && cmd[1]) *o++ = *++cmd;
			else *o++ = *cmd;
		}
		*o++ = 0;
		if (target) { *target = word; target = 0; }
		else if (s->argc < 255) s->argv[s->argc++] = word;
	}
	return s->argc ? 0 : ENOENT;
}

/* ---- posix_spawn ---- */

static int start(pid_t *pid, const char *name, int search, const posix_spawn_file_actions_t *fa,
	char *const argv[], char *const envp[])
{
	char path[PATH], cwd[PATH], out[PATH], err[PATH];
	int fd_of[3] = { 0, 1, 2 };             /* where the child's 0, 1, 2 lead in this program */
	int opened[16], n_opened = 0;
	struct shell sh = { 0 };
	struct mos_spawn s = { sizeof s };
	int e = 0, pipe_fd = -1, argc = 0;
	long r;

	if (!strcmp(name, "/bin/sh") || !strcmp(name, "sh")) {
		if (!argv[0] || !argv[1] || strcmp(argv[1], "-c") || !argv[2]) return ENOENT;
		if ((e = parse_shell(argv[2], &sh))) goto done;
		argv = sh.argv;
		name = argv[0];
		search = 1;
	}
	if (fa && fa->__actions) {
		struct fdop *op;
		for (op = fa->__actions; op->next; op = op->next);
		for (; op; op = op->prev) switch (op->cmd) {
		case FDOP_CLOSE:
			if (op->fd >= 0 && op->fd < 3) fd_of[op->fd] = -1;
			break;
		case FDOP_DUP2:
			if (op->fd >= 0 && op->fd < 3) fd_of[op->fd] = op->srcfd < 3 && op->srcfd >= 0 ? fd_of[op->srcfd] : op->srcfd;
			break;
		case FDOP_OPEN: {
			int fd = __syscall(SYS_open, op->path, op->oflag, op->mode);
			if (fd < 0) { e = -fd; goto done; }
			if (n_opened < 16) opened[n_opened++] = fd;
			if (op->fd >= 0 && op->fd < 3) fd_of[op->fd] = fd;
			break;
		}
		case FDOP_CHDIR:
			if (__mos_path(op->path, cwd)) { e = ENOENT; goto done; }
			s.cwd = cwd;
			break;
		default: e = ENOSYS; goto done;
		}
	}
	if ((e = find(name, search, path))) goto done;
	/* Its input: ours, nothing, or a pipe that this program writes to. */
	int in = fd_of[0] < 0 ? FD_FREE : __mos_fd_kind(fd_of[0]);
	if (in == FD_FREE || in == FD_NULL || in == FD_PIPE_R) s.flags |= 2;
	else if (in != FD_IN) { e = ENOTSUP; goto done; }
	for (int i = 1; i < 3; i++) {
		int kind = fd_of[i] < 0 ? FD_NULL : __mos_fd_kind(fd_of[i]);
		const char *to = 0;
		if (kind == FD_FILE) { __mos_flush_fd(fd_of[i]); to = __mos_fd_path(fd_of[i]); }
		else if (kind == FD_PIPE_W) { s.flags |= 1; pipe_fd = fd_of[i]; }
		if (i == 1) s.stdout_path = to; else s.stderr_path = to;
	}
	if (sh.out) { if (__mos_path(sh.out, out)) { e = ENOENT; goto done; } s.stdout_path = out; }
	if (sh.err && !strcmp(sh.err, "&1")) s.stderr_path = s.stdout_path;
	else if (sh.err) { if (__mos_path(sh.err, err)) { e = ENOENT; goto done; } s.stderr_path = err; }
	/* Its files have to be there for the child. */
	for (int i = 3; i < 256; i++) if (__mos_fd_kind(i) == FD_FILE) __mos_flush_fd(i);

	while (argv[argc]) argc++;
	s.path = path;
	s.argv = (const char *const *)argv;
	s.argc = argc;
	s.envp = (const char *const *)(envp ? envp : __environ);
	s.stack_size = __mos_child_stack;
	r = mos1(MOS_SPAWN, &s);
	if (r <= 0 && r > -100) { e = r == MOS_NOTFOUND ? ENOENT : r == MOS_NOMEM ? ENOMEM : ENOEXEC; goto done; }
	if (pipe_fd >= 0) __mos_fd_pipe_from(pipe_fd, r);
	if (s.flags & 2) __mos_fd_feeds(fd_of[0], r);
	if (pid) *pid = r;
done:
	while (n_opened) __syscall(SYS_close, opened[--n_opened]);
	free(sh.text);
	return e;
}

int posix_spawn(pid_t *restrict pid, const char *restrict path, const posix_spawn_file_actions_t *fa,
	const posix_spawnattr_t *restrict attr, char *const argv[restrict], char *const envp[restrict])
{
	return start(pid, path, 0, fa, argv, envp);
}

int posix_spawnp(pid_t *restrict pid, const char *restrict file, const posix_spawn_file_actions_t *fa,
	const posix_spawnattr_t *restrict attr, char *const argv[restrict], char *const envp[restrict])
{
	return start(pid, file, 1, fa, argv, envp);
}

/* ---- wait ---- */

long __mos_wait4(long pid, int *status, long options)
{
	struct mos_wait w = { 0 };
	long r = mos3(MOS_WAIT, pid > 0 ? pid : 0, options & WNOHANG ? 1 : 0, &w);
	if (r == MOS_AGAIN) return 0;
	if (r < 0) return -ECHILD;
	if (status) *status = w.flags & 1 ? 11 /* SIGSEGV */ : w.flags & 2 ? 9 /* SIGKILL */ : (w.exit_code & 255) << 8;
	return r;
}

/* ---- exec ---- */

static int become(const char *name, int search, char *const argv[], char *const envp[])
{
	pid_t pid;
	int status = 0, e = start(&pid, name, search, 0, argv, envp);
	if (e) { errno = e; return -1; }
	__mos_wait4(pid, &status, 0);
	_exit(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
}

int execve(const char *path, char *const argv[], char *const envp[]) { return become(path, 0, argv, envp); }
int __execvpe(const char *file, char *const argv[], char *const envp[]) { return become(file, 1, argv, envp); }
int execvp(const char *file, char *const argv[]) { return become(file, 1, argv, __environ); }
weak_alias(__execvpe, execvpe);

pid_t _Fork(void) { errno = ENOSYS; return -1; }
pid_t fork(void) { errno = ENOSYS; return -1; }
pid_t vfork(void) { errno = ENOSYS; return -1; }
