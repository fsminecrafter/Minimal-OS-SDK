/* Minimal-OS's system calls, as this library uses them. The numbers are those
 * of the SDK's include/syscall.h, which can't be included here: both sides
 * call their numbers SYS_*. */
#ifndef MOS_H
#define MOS_H
#include <stdint.h>
#include <stddef.h>

enum {
	MOS_WRITE = 1, MOS_EXIT = 2, MOS_GETPID = 3, MOS_SLEEP = 5, MOS_OPEN = 6, MOS_READ = 7,
	MOS_CLOSE = 8, MOS_SEEK = 12, MOS_SIZE = 13, MOS_MKDIR = 14, MOS_FWRITE = 18, MOS_LISTDIR = 19,
	MOS_DELETE = 20, MOS_RMDIR = 21, MOS_SYSINFO = 26, MOS_RANDOM = 32, MOS_CREATE = 34, MOS_GETCWD = 35,
	MOS_THREAD = 47, MOS_FUTEX = 48, MOS_CLOCK = 49, MOS_STAT = 50, MOS_RENAME = 51, MOS_CHDIR = 52,
	MOS_SPAWN = 53, MOS_WAIT = 54, MOS_VM = 55, MOS_SPAWN_READ = 57, MOS_FTRUNCATE = 60, MOS_STDIN = 61,
};
enum { MOS_NOTFOUND = -3, MOS_INVAL = -4, MOS_PERM = -5, MOS_BUSY = -6, MOS_AGAIN = -7, MOS_NOMEM = -8, MOS_TIMEDOUT = -9 };

struct mos_stat { uint64_t size; uint32_t type, flags; int64_t created, modified; };
struct mos_dirent { char name[64]; uint8_t type, is_hidden; };
struct mos_vm_map { uint64_t size, address, length; uint32_t prot, flags; };
struct mos_thread { uint64_t entry, stack_top, arg, fs_base, exit_futex; };
struct mos_wait { uint32_t exit_code, flags, crash_vector, reserved; };
struct mos_spawn {
	uint64_t size; const char *path; const char *const *argv; uint64_t argc; const char *const *envp;
	const char *cwd, *stdout_path, *stderr_path; uint64_t flags, stack_size;
};

static inline long mos4(long n, long a, long b, long c, long d)
{
	long r;
	register long r10 __asm__("r10") = d;
	__asm__ __volatile__ ("int $0x80" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10) : "rcx", "r11", "memory");
	return r;
}
#define mos3(n,a,b,c) mos4((n),(long)(a),(long)(b),(long)(c),0)
#define mos2(n,a,b) mos4((n),(long)(a),(long)(b),0,0)
#define mos1(n,a) mos4((n),(long)(a),0,0,0)

#define PATH 1024
/* Unix path <-> Minimal-OS path: "/dir/file" is on drive 0, "/2:/dir/file" on
 * drive 2. "2:/dir/file" is understood as well. Always gives a full path. */
__attribute__((__visibility__("hidden"))) long __mos_path(const char *in, char out[PATH]);
__attribute__((__visibility__("hidden"))) long __mos_errno(long mos_error);
__attribute__((__visibility__("hidden"))) const char *__mos_fd_path(int fd);
__attribute__((__visibility__("hidden"))) int __mos_fd_kind(int fd);
__attribute__((__visibility__("hidden"))) void __mos_fd_pipe_from(int fd, long pid);
__attribute__((__visibility__("hidden"))) void __mos_fd_feeds(int fd, long pid);
__attribute__((__visibility__("hidden"))) void __mos_flush_fd(int fd);
__attribute__((__visibility__("hidden"))) long __mos_wait4(long pid, int *status, long options);
__attribute__((__visibility__("hidden"))) extern unsigned long __mos_child_stack;
enum { FD_FREE, FD_IN, FD_OUT, FD_ERR, FD_FILE, FD_DIR, FD_NULL, FD_RANDOM, FD_PIPE_R, FD_PIPE_W };
#endif
