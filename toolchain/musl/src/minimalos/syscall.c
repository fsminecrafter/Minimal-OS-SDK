/* musl on Minimal-OS: does what the Linux system call `n` would do.
 *
 * What there is: files and folders, memory, clocks, threads, futexes,
 * programs (spawn.c), pipes to them. What there is not: fork, links, owners
 * and modes, sockets, and signals from outside - a program can raise a signal
 * for itself (abort, raise), and its handler runs. Anything unknown returns
 * ENOSYS, which programs check for. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <sys/utsname.h>
#include <sys/resource.h>
#include <sys/sysinfo.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <time.h>
#include <unistd.h>
#include "kstat.h"
#include "ksigaction.h"
#include "atomic.h"
#include "mos.h"

#define FDS 256

/* What descriptors point to; dup() and dup2() share one. */
struct file {
	int kind, refs, flags;
	long handle;            /* the kernel's */
	uint64_t pos, kpos;     /* ours, and where the kernel's handle stands */
	uint64_t size;
	int written;
	char path[PATH];
	struct mos_dirent *list; int listed, next;      /* a folder being read */
	long child;             /* FD_PIPE_R: who writes into it; FD_PIPE_W: who reads */
	unsigned char *pipe; size_t used, room; int writers;    /* a pipe inside this program */
	struct file *other;
};

static struct file std[3] = { { FD_IN, 1 }, { FD_OUT, 1 }, { FD_ERR, 1 } };
static struct file *fds[FDS] = { &std[0], &std[1], &std[2] };
static unsigned char cloexec[FDS];
static volatile int lock_word;

static void lock(void) { while (a_swap(&lock_word, 1)) mos4(MOS_FUTEX, 1, (long)&lock_word, 1, 1000000); }
static void unlock(void) { a_store(&lock_word, 0); mos3(MOS_FUTEX, 2, &lock_word, 1); }

long __mos_errno(long e)
{
	if (e >= 0) return e;
	switch (e) {
	case MOS_NOTFOUND: return -ENOENT;
	case MOS_INVAL: return -EINVAL;
	case MOS_PERM: return -EPERM;
	case MOS_BUSY: return -EBUSY;
	case MOS_AGAIN: return -EAGAIN;
	case MOS_NOMEM: return -ENOMEM;
	case MOS_TIMEDOUT: return -ETIMEDOUT;
	case -2: return -EBADF;
	default: return -EIO;
	}
}

/* ---- paths ---- */

static int drive_length(const char *s)          /* "12:" -> 3 */
{
	int n = 0;
	while (s[n] >= '0' && s[n] <= '9') n++;
	return n && n < 3 && s[n] == ':' ? n + 1 : 0;
}

long __mos_path(const char *in, char out[PATH])
{
	char *o = out, *end = out + PATH - 1, *root;
	int d;
	if (!in) return -EFAULT;
	if (!*in) return -ENOENT;
	if (*in == '/' && (d = drive_length(in + 1)) && (in[1+d] == '/' || !in[1+d])) in++;
	if ((d = drive_length(in))) {
		memcpy(out, in, d); o += d; in += d;
	} else if (*in == '/') {
		*o++ = '0'; *o++ = ':';
	} else {
		if (mos2(MOS_GETCWD, out, PATH - 2) < 0 || !drive_length(out)) strcpy(out, "0:/");
		o = out + drive_length(out);
		root = o;
		o += strlen(o);
		while (o > root && o[-1] == '/') o--;
		goto walk;
	}
	root = o;
walk:
	while (*in) {
		size_t n;
		while (*in == '/') in++;
		for (n = 0; in[n] && in[n] != '/'; n++);
		if (!n || (n == 1 && in[0] == '.')) { in += n; continue; }
		if (n == 2 && in[0] == '.' && in[1] == '.') {
			while (o > root && *--o != '/');
			in += 2;
			continue;
		}
		if (n + 1 >= (size_t)(end - o)) return -ENAMETOOLONG;
		*o++ = '/';
		memcpy(o, in, n);
		o += n; in += n;
	}
	if (o == root) *o++ = '/';
	*o = 0;
	/* /tmp is there as soon as somebody asks for it. */
	if (!strncmp(out, "0:/tmp", 6) && (!out[6] || out[6] == '/')) {
		static int made;
		if (!made) { made = 1; mos1(MOS_MKDIR, "0:/tmp"); }
	}
	return 0;
}

static uint64_t path_id(const char *s)          /* stands in for an inode number */
{
	uint64_t h = 0xcbf29ce484222325;
	for (; *s; s++) h = (h ^ (unsigned char)*s) * 0x100000001b3;
	return h ? h : 1;
}

/* ---- descriptors ---- */

static struct file *get(int fd) { return fd >= 0 && fd < FDS ? fds[fd] : 0; }

static int put(struct file *f, int from)
{
	for (int i = from; i < FDS; i++) if (!fds[i]) { fds[i] = f; cloexec[i] = 0; return i; }
	return -EMFILE;
}

static struct file *new_file(int kind)
{
	struct file *f = calloc(1, sizeof *f);
	if (f) f->kind = kind, f->refs = 1;
	return f;
}

static long drop(struct file *f)
{
	long r = 0;
	if (--f->refs) return 0;
	if (f->kind == FD_FILE && mos1(MOS_CLOSE, f->handle) < 0) r = -EIO;
	if (f->kind == FD_PIPE_W && f->child) mos2(MOS_STDIN, 3, f->child);
	if (f->kind == FD_PIPE_W && f->other) f->other->writers = 0, f->other->other = 0;
	if (f->kind == FD_PIPE_R && f->other) f->other->other = 0;
	free(f->list);
	free(f->pipe);
	if (f != &std[0] && f != &std[1] && f != &std[2]) free(f);
	return r;
}

static long do_close(int fd)
{
	struct file *f = get(fd);
	if (!f) return -EBADF;
	fds[fd] = 0;
	return drop(f);
}

const char *__mos_fd_path(int fd) { struct file *f = get(fd); return f && f->kind == FD_FILE ? f->path : 0; }
int __mos_fd_kind(int fd) { struct file *f = get(fd); return f ? f->kind : FD_FREE; }

/* A child writes into the pipe whose write end is `fd`. */
void __mos_fd_pipe_from(int fd, long pid)
{
	struct file *f = get(fd);
	if (f && f->kind == FD_PIPE_W && f->other) f->other->child = pid;
}

/* Gives the child `pid` something to read; waits while it has enough. */
static long feed(long pid, const char *s, size_t n)
{
	size_t done = 0;
	while (done < n) {
		long r = mos4(MOS_STDIN, 2, pid, (long)(s + done), n - done);
		if (r == MOS_AGAIN) { mos1(MOS_SLEEP, 2); continue; }
		if (r <= 0) return done ? done : -EPIPE;
		done += r;
	}
	return done;
}

/* A child reads from the pipe (or the empty file) whose read end is `fd`. */
void __mos_fd_feeds(int fd, long pid)
{
	struct file *f = get(fd);
	if (f && f->kind == FD_PIPE_R) {
		feed(pid, (char *)f->pipe, f->used);
		f->used = 0;
		if (f->other) { f->other->child = pid; return; }
	}
	mos2(MOS_STDIN, 3, pid);
}

/* The kernel stores what was written when a file is closed: close and open
 * again, so that a child (or stat) sees it. */
static void settle(struct file *f)
{
	if (f->kind != FD_FILE || !f->written) return;
	mos1(MOS_CLOSE, f->handle);
	f->handle = mos2(MOS_OPEN, f->path, 1);
	f->kpos = 0;
	f->written = 0;
	if (f->handle < 0 && f->handle > -100) f->kind = FD_NULL;
}
void __mos_flush_fd(int fd) { struct file *f = get(fd); if (f) settle(f); }

static void settle_path(const char *p)
{
	for (int i = 0; i < FDS; i++) if (fds[i] && fds[i]->written && !strcmp(fds[i]->path, p)) settle(fds[i]);
}

static long do_stat(const char *p, struct kstat *k)
{
	struct mos_stat s;
	settle_path(p);
	long r = mos2(MOS_STAT, p, &s);
	if (r < 0) return __mos_errno(r);
	memset(k, 0, sizeof *k);
	k->st_dev = 1 + atoi(p);
	k->st_ino = path_id(p);
	k->st_nlink = 1;
	k->st_mode = s.type == 2 ? S_IFDIR | 0777 : S_IFREG | 0777;
	k->st_size = s.size;
	k->st_blksize = 4096;
	k->st_blocks = (s.size + 511) / 512;
	k->st_mtime_sec = s.modified;
	k->st_ctime_sec = k->st_atime_sec = s.modified;
	return 0;
}

static long do_open(const char *in, int flags)
{
	char p[PATH];
	struct mos_stat s;
	struct file *f;
	int kind = 0;
	long r;
	if (!strcmp(in, "/dev/null")) kind = FD_NULL;
	else if (!strcmp(in, "/dev/urandom") || !strcmp(in, "/dev/random")) kind = FD_RANDOM;
	else if (!strcmp(in, "/dev/tty")) kind = FD_OUT;
	if (kind) {
		if (!(f = new_file(kind))) return -ENOMEM;
		if ((r = put(f, 0)) < 0) drop(f);
		return r;
	}
	if ((r = __mos_path(in, p))) return r;
	int writes = (flags & O_ACCMODE) != O_RDONLY;
	settle_path(p);
	r = mos2(MOS_STAT, p, &s);
	int there = r >= 0;
	if (there && (flags & O_CREAT) && (flags & O_EXCL)) return -EEXIST;
	if (!there && !(flags & O_CREAT)) return -ENOENT;
	if (there && s.type == 2) {
		if (writes) return -EISDIR;
		if (!(f = new_file(FD_DIR))) return -ENOMEM;
		strcpy(f->path, p);
		if ((r = put(f, 0)) < 0) drop(f); else cloexec[r] = !!(flags & O_CLOEXEC);
		return r;
	}
	if (flags & O_DIRECTORY) return -ENOTDIR;
	if (!there && mos3(MOS_CREATE, p, "binary", "bin") < 0) {
		char dir[PATH];
		strcpy(dir, p);
		*strrchr(dir, '/') = 0;
		if (!strchr(dir, '/')) return -EIO;
		return mos2(MOS_STAT, dir, &s) < 0 ? -ENOENT : -ENOSPC;
	}
	if (!(f = new_file(FD_FILE))) return -ENOMEM;
	strcpy(f->path, p);
	f->flags = flags;
	f->handle = mos2(MOS_OPEN, p, writes);
	if (f->handle < 0 && f->handle > -100) { r = f->handle; free(f); return __mos_errno(r); }
	if (writes && (flags & O_TRUNC)) { mos2(MOS_FTRUNCATE, f->handle, 0); f->written = 1; }
	f->size = mos1(MOS_SIZE, f->handle);
	if ((r = put(f, 0)) < 0) { drop(f); return r; }
	cloexec[r] = !!(flags & O_CLOEXEC);
	return r;
}

/* ---- reading and writing ---- */

static void seek_to(struct file *f, uint64_t pos)
{
	if (f->kpos != pos) { mos2(MOS_SEEK, f->handle, pos); f->kpos = pos; }
}

static long read_file(struct file *f, void *buf, size_t n, uint64_t pos)
{
	size_t done = 0;
	f->size = mos1(MOS_SIZE, f->handle);
	if (pos >= f->size) return 0;
	if (n > f->size - pos) n = f->size - pos;
	while (done < n) {
		size_t part = n - done > 1<<20 ? 1<<20 : n - done;
		seek_to(f, pos + done);
		long r = mos3(MOS_READ, f->handle, (char *)buf + done, part);
		if (r <= 0) { f->kpos = ~0ull; if (!done && r < 0) return __mos_errno(r); break; }
		f->kpos += r;
		done += r;
	}
	return done;
}

static long write_file(struct file *f, const void *buf, size_t n, uint64_t pos)
{
	size_t done = 0;
	if ((f->flags & O_ACCMODE) == O_RDONLY) return -EBADF;
	if (pos + n > 0xf0000000u) return -EFBIG;
	f->size = mos1(MOS_SIZE, f->handle);
	if (pos > f->size && mos2(MOS_FTRUNCATE, f->handle, pos) < 0) return -ENOSPC;   /* the gap reads as zeros */
	while (done < n) {
		size_t part = n - done > 1<<20 ? 1<<20 : n - done;
		seek_to(f, pos + done);
		long r = mos3(MOS_FWRITE, f->handle, (const char *)buf + done, part);
		if (r <= 0) { f->kpos = ~0ull; if (!done) return -ENOSPC; break; }
		f->kpos += r;
		done += r;
		f->written = 1;
	}
	return done;
}

static long read_pipe(struct file *f, unsigned char *buf, size_t n)
{
	if (f->used) {
		if (n > f->used) n = f->used;
		memcpy(buf, f->pipe, n);
		memmove(f->pipe, f->pipe + n, f->used -= n);
		return n;
	}
	while (f->child) {
		long r = mos3(MOS_SPAWN_READ, f->child, buf, n);
		if (r > 0) return r;
		if (r != MOS_AGAIN) return 0;
		unlock(); mos1(MOS_SLEEP, 2); lock();
	}
	return 0;               /* nothing in it, and only this program could write */
}

static long do_read(struct file *f, void *buf, size_t n)
{
	long r;
	if (!n) return 0;
	switch (f->kind) {
	case FD_IN:
		unlock();
		r = mos3(MOS_STDIN, 1, buf, n);
		lock();
		return r < 0 ? 0 : r;           /* an older kernel: nothing to read */
	case FD_FILE:
		r = read_file(f, buf, n, f->pos);
		if (r > 0) f->pos += r;
		return r;
	case FD_DIR: return -EISDIR;
	case FD_NULL: return 0;
	case FD_RANDOM: r = mos2(MOS_RANDOM, buf, n); return r < 0 ? -EIO : r;
	case FD_PIPE_R: return read_pipe(f, buf, n);
	default: return -EBADF;
	}
}

static long do_write(struct file *f, const void *buf, size_t n)
{
	long r;
	if (!n) return 0;
	switch (f->kind) {
	case FD_OUT: case FD_ERR:
		unlock();
		r = mos3(MOS_WRITE, f->kind == FD_OUT ? 1 : 2, buf, n);
		lock();
		return __mos_errno(r);
	case FD_FILE:
		if (f->flags & O_APPEND) f->pos = mos1(MOS_SIZE, f->handle);
		r = write_file(f, buf, n, f->pos);
		if (r > 0) f->pos += r;
		return r;
	case FD_NULL: return n;
	case FD_PIPE_W: {
		struct file *to = f->other;
		if (f->child) {
			long pid = f->child;
			unlock();
			r = feed(pid, buf, n);
			lock();
			return r;
		}
		if (!to) return -EPIPE;
		if (to->used + n > to->room) {
			size_t room = (to->used + n) * 2;
			unsigned char *p = realloc(to->pipe, room);
			if (!p) return -ENOMEM;
			to->pipe = p; to->room = room;
		}
		memcpy(to->pipe + to->used, buf, n);
		to->used += n;
		return n;
	}
	default: return -EBADF;
	}
}

static long do_vector(struct file *f, const struct iovec *v, long count, int writing)
{
	long total = 0;
	for (long i = 0; i < count; i++) {
		if (!v[i].iov_len) continue;
		long r = writing ? do_write(f, v[i].iov_base, v[i].iov_len) : do_read(f, v[i].iov_base, v[i].iov_len);
		if (r < 0) return total ? total : r;
		total += r;
		if ((size_t)r < v[i].iov_len) break;
	}
	return total;
}

static long do_seek(struct file *f, long off, int whence)
{
	if (f->kind == FD_DIR) { if (!off && !whence) f->next = 0, f->listed = 0; return 0; }
	if (f->kind == FD_NULL) return 0;
	if (f->kind != FD_FILE) return -ESPIPE;
	long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (long)f->pos : (long)mos1(MOS_SIZE, f->handle);
	if (whence > 2 || base + off < 0) return -EINVAL;
	return f->pos = base + off;
}

static long do_getdents(struct file *f, char *buf, size_t n)
{
	size_t used = 0;
	if (f->kind != FD_DIR) return -ENOTDIR;
	if (!f->listed) {
		enum { MOST = 1024 };
		if (!f->list && !(f->list = malloc((MOST + 2) * sizeof *f->list))) return -ENOMEM;
		long r = mos3(MOS_LISTDIR, f->path, f->list + 2, MOST);
		if (r < 0) return __mos_errno(r);
		strcpy(f->list[0].name, "."); strcpy(f->list[1].name, "..");
		f->list[0].type = f->list[1].type = 1;
		f->listed = r + 2;
		f->next = 0;
	}
	while (f->next < f->listed) {
		struct mos_dirent *e = &f->list[f->next];
		size_t len = strnlen(e->name, sizeof e->name), need = (offsetof(struct dirent, d_name) + len + 1 + 7) & ~7ul;
		if (used + need > n) return used ? (long)used : -EINVAL;
		struct dirent *d = (void *)(buf + used);
		d->d_ino = path_id(e->name);
		d->d_off = ++f->next;
		d->d_reclen = need;
		d->d_type = e->type == 1 ? DT_DIR : DT_REG;
		memcpy(d->d_name, e->name, len);
		d->d_name[len] = 0;
		used += need;
	}
	return used;
}

/* ---- memory ---- */

static int prot_of(int p) { return (p & PROT_READ ? 1 : 0) | (p & PROT_WRITE ? 3 : 0) | (p & PROT_EXEC ? 5 : 0); }

static long do_mmap(void *hint, size_t len, int prot, int flags, int fd, off_t off)
{
	struct mos_vm_map m = { sizeof m, 0, (len + 4095) & ~4095ul, prot_of(prot), 0 };
	struct file *f = 0;
	if (!len) return -EINVAL;
	if (!(flags & MAP_ANON)) {
		if (!(f = get(fd)) || f->kind != FD_FILE) return -EACCES;
		if ((flags & MAP_SHARED) && (prot & PROT_WRITE)) return -ENODEV;
		m.prot = 3;
	}
	if (flags & (MAP_FIXED | MAP_FIXED_NOREPLACE)) {
		m.address = (uint64_t)hint;
		m.flags = 1;
		if (flags & MAP_FIXED) mos3(MOS_VM, 2, hint, m.length);
	}
	long r = mos2(MOS_VM, 1, &m);
	if (r < 0 && r > -4096) return __mos_errno(r);
	if (f) {
		read_file(f, (void *)r, len, off);
		mos4(MOS_VM, 3, r, m.length, prot_of(prot));
	}
	return r;
}

/* ---- signals: only those a program sends itself ---- */

static struct k_sigaction actions[_NSIG];

static long do_sigaction(int sig, const struct k_sigaction *sa, struct k_sigaction *old)
{
	if (sig < 1 || sig >= _NSIG) return -EINVAL;
	if (old) *old = actions[sig];
	if (sa) actions[sig] = *sa;
	return 0;
}

static _Noreturn void end_program(int code)
{
	for (int i = 0; i < FDS; i++) if (fds[i] && fds[i]->kind == FD_FILE) do_close(i);
	mos2(MOS_THREAD, 12, code & 255);       /* the whole program, whichever thread asks */
	for (;;) mos1(MOS_EXIT, code & 255);
}

static long do_raise(int sig)
{
	if (sig < 0 || sig >= _NSIG) return -EINVAL;
	if (!sig) return 0;
	struct k_sigaction a = actions[sig];
	if (a.handler == (void (*)(int))SIG_IGN) return 0;
	if (a.handler == (void (*)(int))SIG_DFL) {
		if (sig == SIGCHLD || sig == SIGURG || sig == SIGWINCH || sig == SIGCONT) return 0;
		if (sig != SIGPIPE && sig != SIGTERM && sig != SIGINT) {
			const char *s = strsignal(sig);
			mos3(MOS_WRITE, 2, s, strlen(s));
			mos3(MOS_WRITE, 2, "\n", 1);
		}
		end_program(128 + sig);
	}
	if (a.flags & SA_RESETHAND) actions[sig].handler = (void *)SIG_DFL;
	if (a.flags & SA_SIGINFO) {
		siginfo_t si = { .si_signo = sig, .si_code = SI_TKILL };
		static ucontext_t none;
		((void (*)(int, siginfo_t *, void *))a.handler)(sig, &si, &none);
	} else a.handler(sig);
	return 0;
}

/* ---- time ---- */

static long do_clock(int id, struct timespec *t)
{
	long ns = mos1(MOS_CLOCK, id == CLOCK_REALTIME || id == CLOCK_REALTIME_COARSE ? 2 : 1);
	if (ns < 0) return -EINVAL;
	t->tv_sec = ns / 1000000000;
	t->tv_nsec = ns % 1000000000;
	return 0;
}

static long do_sleep(int id, int absolute, const struct timespec *t)
{
	long ns = t->tv_sec * 1000000000 + t->tv_nsec;
	if (t->tv_nsec < 0 || t->tv_nsec >= 1000000000 || t->tv_sec < 0) return -EINVAL;
	if (absolute) {
		struct timespec now;
		do_clock(id, &now);
		ns -= now.tv_sec * 1000000000 + now.tv_nsec;
	}
	if (ns > 0) mos1(MOS_SLEEP, (ns + 999999) / 1000000);
	return 0;
}

static long do_futex(volatile int *w, int op, int val, const struct timespec *t, long val2)
{
	(void)val2;
	switch (op & 127) {
	case 0: {                                               /* FUTEX_WAIT */
		long ns = 0;
		if (t) {
			ns = t->tv_sec * 1000000000 + t->tv_nsec;
			if (ns <= 0) return *w == val ? -ETIMEDOUT : -EAGAIN;
		}
		return __mos_errno(mos4(MOS_FUTEX, 1, (long)w, val, ns));
	}
	case 1: return __mos_errno(mos3(MOS_FUTEX, 2, w, val)); /* FUTEX_WAKE */
	case 3: {                                               /* REQUEUE: wake them instead of moving them */
		long n = (long)val + (long)t;
		return __mos_errno(mos3(MOS_FUTEX, 2, w, n > 0x7fffffff ? 0x7fffffff : n));
	}
	default: return -ENOSYS;
	}
}

static struct rlimit limits[RLIM_NLIMITS];
unsigned long __mos_child_stack;

static long do_rlimit(int what, const struct rlimit *set, struct rlimit *old)
{
	static int ready;
	if (!ready) {
		for (int i = 0; i < RLIM_NLIMITS; i++) limits[i].rlim_cur = limits[i].rlim_max = RLIM_INFINITY;
		limits[RLIMIT_STACK].rlim_cur = 8 << 20;
		limits[RLIMIT_NOFILE].rlim_cur = limits[RLIMIT_NOFILE].rlim_max = FDS;
		limits[RLIMIT_CORE].rlim_cur = 0;
		ready = 1;
	}
	if (what < 0 || what >= RLIM_NLIMITS) return -EINVAL;
	if (old) *old = limits[what];
	if (set) {
		limits[what] = *set;
		/* For the programs this one starts. */
		if (what == RLIMIT_STACK) __mos_child_stack = set->rlim_cur > 1ul << 30 ? 1ul << 30 : set->rlim_cur;
	}
	return 0;
}

static long rename_path(const char *a, const char *b)
{
	char p[PATH], q[PATH];
	long r;
	if ((r = __mos_path(a, p)) || (r = __mos_path(b, q))) return r;
	settle_path(p);
	return __mos_errno(mos2(MOS_RENAME, p, q));
}

static long remove_path(const char *a, int dir)
{
	char p[PATH];
	struct mos_stat s;
	long r;
	if ((r = __mos_path(a, p))) return r;
	if ((r = mos2(MOS_STAT, p, &s)) < 0) return __mos_errno(r);
	if (dir) {
		if (s.type != 2) return -ENOTDIR;
		return mos1(MOS_RMDIR, p) < 0 ? -ENOTEMPTY : 0;
	}
	if (s.type == 2) return -EISDIR;
	return mos1(MOS_DELETE, p) < 0 ? -EIO : 0;
}

/* Relative paths of the *at() calls: only "the working folder" and full paths,
 * or relative to an open folder. */
static const char *at_path(int dir, const char *p, char out[PATH])
{
	struct file *f;
	if (dir == AT_FDCWD || !p || *p == '/' || drive_length(p) || !(f = get(dir)) || f->kind != FD_DIR) return p;
	size_t n = strlen(f->path);
	if (n + strlen(p) + 2 > PATH) return p;
	memcpy(out, f->path, n);
	out[n] = '/';
	strcpy(out + n + 1, p);
	return out;
}

static long with_files(long n, long a, long b, long c, long d, long e, long f_)
{
	struct file *f;
	char p[PATH], q[PATH];
	long r;
	(void)e; (void)f_;
	switch (n) {
	case SYS_open: return do_open((char *)a, b);
	case SYS_creat: return do_open((char *)a, O_CREAT | O_WRONLY | O_TRUNC);
	case SYS_openat: return do_open(at_path(a, (char *)b, p), c);
	case SYS_close: return do_close(a);
	case SYS_stat: case SYS_lstat: return (r = __mos_path((char *)a, p)) ? r : do_stat(p, (void *)b);
	case SYS_newfstatat:
		if ((d & AT_EMPTY_PATH) && b && !*(char *)b) return with_files(SYS_fstat, a, c, 0, 0, 0, 0);
		return (r = __mos_path(at_path(a, (char *)b, q), p)) ? r : do_stat(p, (void *)c);
	case SYS_access: return (r = __mos_path((char *)a, p)) ? r : do_stat(p, &(struct kstat){0});
	case SYS_faccessat: case SYS_faccessat2:
		return (r = __mos_path(at_path(a, (char *)b, q), p)) ? r : do_stat(p, &(struct kstat){0});
	case SYS_mkdir: case SYS_mkdirat:
		if ((r = __mos_path(n == SYS_mkdir ? (char *)a : at_path(a, (char *)b, q), p))) return r;
		if (!do_stat(p, &(struct kstat){0})) return -EEXIST;
		return mos1(MOS_MKDIR, p) < 0 ? -ENOENT : 0;
	case SYS_rmdir: return remove_path((char *)a, 1);
	case SYS_unlink: return remove_path((char *)a, 0);
	case SYS_unlinkat: return remove_path(at_path(a, (char *)b, q), !!(c & AT_REMOVEDIR));
	case SYS_rename: return rename_path((char *)a, (char *)b);
	case SYS_renameat: case SYS_renameat2: return rename_path(at_path(a, (char *)b, p), at_path(c, (char *)d, q));
	case SYS_truncate:
		if ((r = do_open((char *)a, O_WRONLY)) < 0) return r;
		d = with_files(SYS_ftruncate, r, b, 0, 0, 0, 0);
		do_close(r);
		return d;
	case SYS_chdir: return (r = __mos_path((char *)a, p)) ? r : __mos_errno(mos1(MOS_CHDIR, p));
	case SYS_readlink: case SYS_readlinkat:
		return (r = __mos_path(n == SYS_readlink ? (char *)a : at_path(a, (char *)b, q), p)) ? r
			: (r = do_stat(p, &(struct kstat){0})) ? r : -EINVAL;
	case SYS_chmod: case SYS_chown: case SYS_lchown:
		return (r = __mos_path((char *)a, p)) ? r : do_stat(p, &(struct kstat){0});
	case SYS_fchmodat: case SYS_fchownat: case SYS_utimensat: return 0;
	case SYS_pipe: case SYS_pipe2: {
		struct file *in = new_file(FD_PIPE_R), *out = new_file(FD_PIPE_W);
		int *two = (int *)a;
		if (!in || !out) { free(in); free(out); return -ENOMEM; }
		in->other = out; out->other = in; in->writers = 1;
		if ((two[0] = put(in, 0)) < 0) { free(in); free(out); return -EMFILE; }
		if ((two[1] = put(out, 0)) < 0) { do_close(two[0]); free(out); return -EMFILE; }
		return 0;
	}
	}
	if (!(f = get(a))) return -EBADF;
	switch (n) {
	case SYS_read: return do_read(f, (void *)b, c);
	case SYS_write: return do_write(f, (void *)b, c);
	case SYS_readv: return do_vector(f, (void *)b, c, 0);
	case SYS_writev: return do_vector(f, (void *)b, c, 1);
	case SYS_pread64: return f->kind == FD_FILE ? read_file(f, (void *)b, c, d) : -ESPIPE;
	case SYS_pwrite64: return f->kind == FD_FILE ? write_file(f, (void *)b, c, d) : -ESPIPE;
	case SYS_lseek: return do_seek(f, b, c);
	case SYS_getdents64: return do_getdents(f, (void *)b, c);
	case SYS_fsync: case SYS_fdatasync: settle(f); return 0;
	case SYS_ftruncate:
		if (f->kind != FD_FILE || (f->flags & O_ACCMODE) == O_RDONLY || b < 0) return -EINVAL;
		f->written = 1;
		f->kpos = ~0ull;
		return mos2(MOS_FTRUNCATE, f->handle, b) < 0 ? -EFBIG : 0;
	case SYS_fchdir: return f->kind == FD_DIR ? __mos_errno(mos1(MOS_CHDIR, f->path)) : -ENOTDIR;
	case SYS_fchmod: case SYS_fchown: case SYS_flock: return 0;
	case SYS_fstat: {
		struct kstat *k = (void *)b;
		if (f->kind == FD_DIR) return do_stat(f->path, k);
		memset(k, 0, sizeof *k);
		k->st_nlink = 1;
		k->st_blksize = 4096;
		if (f->kind == FD_FILE) {
			if (!f->written) return do_stat(f->path, k);
			k->st_dev = 1 + atoi(f->path);
			k->st_ino = path_id(f->path);
			k->st_mode = S_IFREG | 0777;
			k->st_size = mos1(MOS_SIZE, f->handle);
		} else k->st_mode = (f->kind >= FD_PIPE_R ? S_IFIFO : S_IFCHR) | 0666;
		return 0;
	}
	case SYS_ioctl:
		if (f->kind < FD_IN || f->kind > FD_ERR) return -ENOTTY;
		if (b == TIOCGWINSZ) { *(struct winsize *)c = (struct winsize){ 25, 80, 0, 0 }; return 0; }
		return -EINVAL;
	case SYS_dup: f->refs++; if ((r = put(f, 0)) < 0) f->refs--; return r;
	case SYS_dup2: case SYS_dup3:
		if (b < 0 || b >= FDS) return -EBADF;
		if (a == b) return n == SYS_dup2 ? b : -EINVAL;
		f->refs++;
		if (fds[b]) do_close(b);
		fds[b] = f;
		cloexec[b] = n == SYS_dup3 && (c & O_CLOEXEC);
		return b;
	case SYS_fcntl:
		switch (b) {
		case F_DUPFD: case F_DUPFD_CLOEXEC:
			f->refs++;
			if ((r = put(f, c)) < 0) f->refs--; else cloexec[r] = b == F_DUPFD_CLOEXEC;
			return r;
		case F_GETFD: return cloexec[a];
		case F_SETFD: cloexec[a] = c & 1; return 0;
		case F_GETFL: return f->kind == FD_FILE ? f->flags & ~(O_CREAT | O_EXCL | O_TRUNC) : O_RDWR;
		case F_SETFL: f->flags = (f->flags & O_ACCMODE) | (c & ~O_ACCMODE); return 0;
		case F_SETLK: case F_SETLKW: return 0;
		default: return -EINVAL;
		}
	}
	return -ENOSYS;
}

long __mos_linux(long n, long a, long b, long c, long d, long e, long f)
{
	long r;
	switch (n) {
	/* memory */
	case SYS_mmap:
		if (d & MAP_ANON) return do_mmap((void *)a, b, c, d, -1, 0);
		lock(); r = do_mmap((void *)a, b, c, d, e, f); unlock();
		return r;
	case SYS_munmap: return __mos_errno(mos3(MOS_VM, 2, a, b));
	case SYS_mprotect: return __mos_errno(mos4(MOS_VM, 3, a, b, prot_of(c)));
	case SYS_madvise:
		if ((c == MADV_DONTNEED || c == MADV_FREE) && !(a & 4095)) mos3(MOS_VM, 4, a, b & ~4095ul);
		return 0;
	case SYS_brk: return 0;
	case SYS_mremap: return -ENOMEM;

	/* time */
	case SYS_clock_gettime: return do_clock(a, (void *)b);
	case SYS_clock_getres: if (b) *(struct timespec *)b = (struct timespec){ 0, 1000000 }; return 0;
	case SYS_gettimeofday: {
		struct timespec t;
		do_clock(CLOCK_REALTIME, &t);
		*(struct timeval *)a = (struct timeval){ t.tv_sec, t.tv_nsec / 1000 };
		return 0;
	}
	case SYS_nanosleep: return do_sleep(CLOCK_MONOTONIC, 0, (void *)a);
	case SYS_clock_nanosleep: return do_sleep(a, b & TIMER_ABSTIME, (void *)c);
	case SYS_sched_yield: mos1(MOS_SLEEP, 0); return 0;
	case SYS_getrusage: memset((void *)b, 0, sizeof(struct rusage)); goto cpu_time;
	cpu_time: {
		struct timespec t;
		do_clock(CLOCK_MONOTONIC, &t);
		((struct rusage *)b)->ru_utime = (struct timeval){ t.tv_sec, t.tv_nsec / 1000 };
		return 0;
	}
	case SYS_times: {
		struct timespec t;
		do_clock(CLOCK_MONOTONIC, &t);
		if (a) memset((void *)a, 0, 4 * sizeof(long));
		return t.tv_sec * 100 + t.tv_nsec / 10000000;
	}

	/* threads */
	case SYS_futex: return do_futex((void *)a, b, c, (void *)d, e);
	case SYS_set_tid_address: case SYS_gettid: return mos1(MOS_GETPID, 0);
	case SYS_exit: mos1(MOS_EXIT, a); __builtin_trap();
	case SYS_exit_group: end_program(a);
	case SYS_set_robust_list: return 0;
	case SYS_sched_getaffinity: {
		long cores = mos1(MOS_SYSINFO, 7);
		if (cores < 1) cores = 1;
		if (cores > 64) cores = 64;
		if (b < 8) return -EINVAL;
		*(uint64_t *)c = cores == 64 ? ~0ull : (1ull << cores) - 1;
		return 8;
	}

	/* the program */
	case SYS_getpid: { static long pid; if (!pid) pid = mos1(MOS_GETPID, 0); return pid; }
	case SYS_getppid: return 1;
	case SYS_getpgid: case SYS_getsid: case SYS_setpgid: case SYS_setsid: return 0;
	case SYS_getuid: case SYS_geteuid: case SYS_getgid: case SYS_getegid: return 0;
	case SYS_umask: return 022;
	case SYS_getcwd: {
		char p[PATH];
		if (mos2(MOS_GETCWD, p, PATH) < 0 || !drive_length(p)) strcpy(p, "0:/");
		char *s = p;
		if (p[0] == '0' && p[1] == ':') s = p + 2;
		size_t len = strlen(s) + 1, slash = s == p;
		if (len + slash > (size_t)b) return -ERANGE;
		if (slash) *(char *)a = '/';
		memcpy((char *)a + slash, s, len);
		if (len > 2 && ((char *)a)[len + slash - 2] == '/') ((char *)a)[--len + slash - 1] = 0;
		return len + slash;
	}
	case SYS_wait4: return __mos_wait4(a, (int *)b, c);
	case SYS_uname: {
		struct utsname *u = (void *)a;
		memset(u, 0, sizeof *u);
		strcpy(u->sysname, "Minimal-OS"); strcpy(u->nodename, "minimal-os");
		strcpy(u->release, "1"); strcpy(u->version, "Minimal-OS"); strcpy(u->machine, "x86_64");
		return 0;
	}
	case SYS_getrlimit: return do_rlimit(a, 0, (void *)b);
	case SYS_setrlimit: return do_rlimit(a, (void *)b, 0);
	case SYS_prlimit64: return do_rlimit(b, (void *)c, (void *)d);
	case SYS_sysinfo: {
		struct sysinfo *s = (void *)a;
		memset(s, 0, sizeof *s);
		s->uptime = mos1(MOS_SYSINFO, 5) / 1000;
		s->totalram = mos1(MOS_SYSINFO, 2);
		s->freeram = mos1(MOS_SYSINFO, 4);
		s->procs = mos1(MOS_SYSINFO, 6);
		s->mem_unit = 1;
		return 0;
	}
	case SYS_getrandom: r = mos2(MOS_RANDOM, a, b); return r < 0 ? -EIO : r;

	/* signals */
	case SYS_rt_sigaction: return do_sigaction(a, (void *)b, (void *)c);
	case SYS_rt_sigprocmask: if (c) memset((void *)c, 0, _NSIG / 8); return 0;
	case SYS_rt_sigpending: memset((void *)a, 0, _NSIG / 8); return 0;
	case SYS_sigaltstack: return 0;
	case SYS_tkill: return do_raise(b);
	case SYS_tgkill: return do_raise(c);
	case SYS_kill: return a == mos1(MOS_GETPID, 0) ? do_raise(b) : -EPERM;
	case SYS_membarrier: a_barrier(); return 0;

	case SYS_open: case SYS_creat: case SYS_openat: case SYS_close: case SYS_stat: case SYS_lstat: case SYS_newfstatat:
	case SYS_access: case SYS_faccessat: case SYS_faccessat2: case SYS_mkdir: case SYS_mkdirat: case SYS_rmdir:
	case SYS_unlink: case SYS_unlinkat: case SYS_rename: case SYS_renameat: case SYS_renameat2: case SYS_truncate:
	case SYS_chdir: case SYS_readlink: case SYS_readlinkat: case SYS_chmod: case SYS_chown: case SYS_lchown:
	case SYS_fchmodat: case SYS_fchownat: case SYS_utimensat: case SYS_pipe: case SYS_pipe2: case SYS_read:
	case SYS_write: case SYS_readv: case SYS_writev: case SYS_pread64: case SYS_pwrite64: case SYS_lseek:
	case SYS_getdents64: case SYS_fsync: case SYS_fdatasync: case SYS_ftruncate: case SYS_fchdir: case SYS_fchmod:
	case SYS_fchown: case SYS_flock: case SYS_fstat: case SYS_ioctl: case SYS_dup: case SYS_dup2: case SYS_dup3:
	case SYS_fcntl:
		lock(); r = with_files(n, a, b, c, d, e, f); unlock();
		return r;
	}
	return -ENOSYS;
}
