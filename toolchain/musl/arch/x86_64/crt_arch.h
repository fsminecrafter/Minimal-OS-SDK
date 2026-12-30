/* The kernel starts a program with RDI = argc, RSI = argv, RDX = envp and has
 * already relocated it. musl wants them in one block with the ELF "auxiliary
 * vector" behind the environment. */
#include <elf.h>
#include <stdint.h>

__asm__(".text\n.global " START "\n" START ":\n"
        "	xor %ebp,%ebp\n	and $-16,%rsp\n	call __mos_begin\n	hlt\n");

extern const Elf64_Ehdr __ehdr_start __attribute__((__visibility__("hidden")));
void _start_c(long *);

__attribute__((__used__, __visibility__("hidden")))
void __mos_begin(long argc, char **argv, char **envp)
{
	/* Programs started from the kernel's terminal have no environment, but
	 * compilers and scripts expect to find other programs through PATH. */
	static char path[] = "PATH=/gcc/bin:/programs";
	long envc = 0, i, *p, *at, has_path = 0;
	uint64_t seed[2];
	long r;
	for (; envp && envp[envc]; envc++) {
		const char *e = envp[envc];
		if (e[0] == 'P' && e[1] == 'A' && e[2] == 'T' && e[3] == 'H' && e[4] == '=') has_path = 1;
	}
	p = __builtin_alloca((argc + envc + 4 + 2*7) * sizeof *p);
	/* "0:/dir/name" is "/dir/name" to a Unix program. */
	if (argc && argv[0][0] == '0' && argv[0][1] == ':' && argv[0][2] == '/') argv[0] += 2;
	p[0] = argc;
	for (i = 0; i < argc; i++) p[1+i] = (long)argv[i];
	p[1+argc] = 0;
	at = p + argc + 2;
	for (i = 0; i < envc; i++) *at++ = (long)envp[i];
	if (!has_path) *at++ = (long)path;
	*at++ = 0;
	/* SYS_RANDOM */
	__asm__ __volatile__ ("int $0x80" : "=a"(r) : "a"(32L), "D"(seed), "S"(sizeof seed) : "memory");
	*at++ = AT_PHDR;   *at++ = (long)&__ehdr_start + __ehdr_start.e_phoff;
	*at++ = AT_PHNUM;  *at++ = __ehdr_start.e_phnum;
	*at++ = AT_PHENT;  *at++ = sizeof(Elf64_Phdr);
	*at++ = AT_PAGESZ; *at++ = 4096;
	*at++ = AT_RANDOM; *at++ = (long)seed;
	*at++ = AT_EXECFN; *at++ = argc ? (long)argv[0] : (long)"";
	*at++ = 0;         *at++ = 0;
	_start_c(p);
}
