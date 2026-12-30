/* Threads: what clone.s, __unmapself.s, __set_thread_area.s and syscall_cp.s
 * do on Linux. */
#define _GNU_SOURCE
#include <errno.h>
#include <sched.h>
#include <stdarg.h>
#include "pthread_impl.h"
#include "mos.h"

hidden int __set_thread_area(void *p)
{
	return mos2(MOS_THREAD, 3, p) < 0 ? -ENOSYS : 0;
}

struct start { int (*func)(void *); void *arg; int *tid; };

static void begin(struct start *s)
{
	struct start c = *s;
	/* pthread_create writes it too, but maybe after this thread needs it. */
	if (c.tid) *c.tid = mos1(MOS_GETPID, 0);
	c.func(c.arg);
	for (;;) mos1(MOS_EXIT, 0);
}

int __clone(int (*func)(void *), void *stack, int flags, void *arg, ...)
{
	va_list ap;
	va_start(ap, arg);
	int *tid = va_arg(ap, int *);
	void *tls = va_arg(ap, void *);
	int *done = va_arg(ap, int *);
	va_end(ap);
	if (!(flags & CLONE_THREAD)) return -ENOSYS;
	struct start *s = (void *)(((uintptr_t)stack - sizeof *s) & -16ul);
	*s = (struct start){ func, arg, tid };
	struct mos_thread t = { (uintptr_t)begin, (uintptr_t)s - 8, (uintptr_t)s, (uintptr_t)tls, (uintptr_t)done };
	long r = mos2(MOS_THREAD, 5, &t);
	return r <= 0 && r > -100 ? -EAGAIN : (int)r;
}

/* Frees the stack this runs on, and ends the thread without touching it. */
hidden _Noreturn void __unmapself(void *base, size_t size)
{
	__asm__ __volatile__ ("int $0x80\n mov %0,%%eax\n xor %%edi,%%edi\n int $0x80\n hlt"
		:: "i"(MOS_EXIT), "a"((long)MOS_VM), "D"(2L), "S"(base), "d"(size));
	for (;;);
}

/* pthread_cancel() works at the calls that are cancellation points, before
 * they start; nothing interrupts one that is already waiting. */
hidden const char __cp_begin[1], __cp_end[1], __cp_cancel[1];
hidden long __cancel(void);

hidden long __syscall_cp_asm(volatile void *cancel, long n, long a, long b, long c, long d, long e, long f)
{
	if (*(volatile int *)cancel) return __cancel();
	return __mos_linux(n, a, b, c, d, e, f);
}
