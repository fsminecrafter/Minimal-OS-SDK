/* Checks the C library on Minimal-OS (and, as a check of the test itself, on
 * Linux). Prints one line for each part and "LIBC PASS" or "LIBC FAIL". */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <math.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("  FAIL line %d: %s (errno %d %s)\n", __LINE__, #x, errno, strerror(errno)); fflush(stdout); } } while (0)
extern char **environ;

static __thread int tls_value = 7;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static long counter;
static int ready;
static pthread_key_t key;
static int key_dropped;
static void drop_key(void *p) { __atomic_fetch_add(&key_dropped, 1, __ATOMIC_SEQ_CST); free(p); }

static void *worker(void *arg)
{
	CHECK(tls_value == 7);
	tls_value = (int)(long)arg;
	pthread_setspecific(key, malloc(10));
	for (int i = 0; i < 20000; i++) { pthread_mutex_lock(&mutex); counter++; pthread_mutex_unlock(&mutex); }
	char *p[50];
	for (int i = 0; i < 50; i++) { p[i] = malloc(100 * i + 1); memset(p[i], i, 100 * i + 1); }
	for (int i = 0; i < 50; i++) free(p[i]);
	CHECK(tls_value == (int)(long)arg);
	return arg;
}
static void *waiter(void *arg)
{
	pthread_mutex_lock(&mutex);
	while (!ready) pthread_cond_wait(&cond, &mutex);
	pthread_mutex_unlock(&mutex);
	return arg;
}

static void threads(void)
{
	pthread_t t[8], w;
	void *r;
	pthread_key_create(&key, drop_key);
	for (long i = 0; i < 8; i++) CHECK(!pthread_create(&t[i], 0, worker, (void *)(i + 100)));
	for (long i = 0; i < 8; i++) { CHECK(!pthread_join(t[i], &r)); CHECK(r == (void *)(i + 100)); }
	CHECK(counter == 160000);
	CHECK(key_dropped == 8);
	CHECK(tls_value == 7);
	CHECK(!pthread_create(&w, 0, waiter, 0));
	usleep(20000);
	pthread_mutex_lock(&mutex); ready = 1; pthread_cond_broadcast(&cond); pthread_mutex_unlock(&mutex);
	CHECK(!pthread_join(w, 0));
	for (int i = 0; i < 200; i++) { CHECK(!pthread_create(&w, 0, waiter, 0)); CHECK(!pthread_join(w, 0)); }
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_nsec += 30000000; if (ts.tv_nsec >= 1000000000) ts.tv_nsec -= 1000000000, ts.tv_sec++;
	pthread_mutex_lock(&mutex);
	CHECK(pthread_cond_timedwait(&cond, &mutex, &ts) == ETIMEDOUT);
	pthread_mutex_unlock(&mutex);
}

static void files(void)
{
	char b[4200], name[64];
	struct stat s, s2;
	FILE *f;
	mkdir("/tmp", 0777);
	CHECK(!mkdir("/tmp/lt", 0777) || errno == EEXIST);
	CHECK(mkdir("/tmp/lt", 0777) < 0 && errno == EEXIST);
	CHECK((f = fopen("/tmp/lt/a.txt", "w")) != 0);
	for (int i = 0; i < 20000; i++) fprintf(f, "line %d\n", i);
	CHECK(!fclose(f));
	CHECK(!stat("/tmp/lt/a.txt", &s) && S_ISREG(s.st_mode) && s.st_size == 208890);
	CHECK((f = fopen("/tmp/lt/a.txt", "r")) != 0);
	int n = 0, v;
	while (fscanf(f, "line %d\n", &v) == 1) { if (v != n) break; n++; }
	CHECK(n == 20000);
	CHECK(!fseek(f, -6, SEEK_END) && fgets(b, sizeof b, f) && !strcmp(b, "19999\n"));
	CHECK(!fgets(b, sizeof b, f) && feof(f));
	fclose(f);
	CHECK(fopen("/tmp/lt/none", "r") == 0 && errno == ENOENT);
	CHECK((f = fopen("/tmp/lt/a.txt", "a")) != 0); fputs("end", f); fclose(f);
	CHECK(!stat("/tmp/lt/a.txt", &s) && s.st_size == 208893);
	CHECK(!truncate("/tmp/lt/a.txt", 5) && !stat("/tmp/lt/a.txt", &s) && s.st_size == 5);
	CHECK((f = fopen("/tmp/lt/a.txt", "w")) != 0); fputs("x", f); fclose(f);
	CHECK(!stat("/tmp/lt/a.txt", &s) && s.st_size == 1);

	int fd = open("/tmp/lt/b", O_RDWR | O_CREAT | O_TRUNC, 0666), fd2;
	CHECK(fd > 2);
	CHECK(write(fd, "hello world", 11) == 11 && lseek(fd, 6, SEEK_SET) == 6 && read(fd, b, 20) == 5 && !memcmp(b, "world", 5));
	CHECK(pwrite(fd, "HE", 2, 0) == 2 && pread(fd, b, 5, 0) == 5 && !memcmp(b, "HEllo", 5));
	CHECK(lseek(fd, 100, SEEK_SET) == 100 && write(fd, "z", 1) == 1 && !fstat(fd, &s) && s.st_size == 101);
	CHECK(pread(fd, b, 1, 50) == 1 && b[0] == 0);
	CHECK((fd2 = dup(fd)) > fd && lseek(fd2, 0, SEEK_CUR) == 101 && !close(fd) && pread(fd2, b, 2, 0) == 2 && !close(fd2));
	CHECK(close(fd2) < 0 && errno == EBADF);
	CHECK(open("/tmp/lt/b", O_CREAT | O_EXCL | O_RDWR, 0666) < 0 && errno == EEXIST);
	CHECK(!stat("/tmp/lt/b", &s) && !stat("/tmp/lt/../lt/./b", &s2) && s.st_ino == s2.st_ino);
	CHECK(!rename("/tmp/lt/b", "/tmp/lt/c") && access("/tmp/lt/b", F_OK) < 0 && !access("/tmp/lt/c", R_OK));
	CHECK(!rename("/tmp/lt/c", "/tmp/lt/a.txt") && !stat("/tmp/lt/a.txt", &s) && s.st_size == 101);

	for (int i = 0; i < 100; i++) { sprintf(name, "/tmp/lt/n%d", i); f = fopen(name, "w"); CHECK(f); if (f) fclose(f); }
	DIR *d = opendir("/tmp/lt");
	CHECK(d != 0);
	int dirs = 0, seen = 0;
	for (struct dirent *e; d && (e = readdir(d));) { if (e->d_name[0] == '.') dirs++; else seen++; }
	closedir(d);
	CHECK(dirs == 2 && seen == 101);
	CHECK(rmdir("/tmp/lt") < 0);
	for (int i = 0; i < 100; i++) { sprintf(name, "/tmp/lt/n%d", i); CHECK(!unlink(name)); }

	CHECK(!chdir("/tmp/lt") && getcwd(b, sizeof b) && !strcmp(b, "/tmp/lt"));
	CHECK((f = fopen("rel", "w")) != 0); fclose(f);
	CHECK(!access("/tmp/lt/rel", F_OK) && !unlink("rel") && !unlink("../lt/a.txt"));
	CHECK(realpath(".", b) && !strcmp(b, "/tmp/lt"));
	chdir("/");
	CHECK(!rmdir("/tmp/lt"));
	strcpy(name, "/tmp/xXXXXXX");
	CHECK((fd = mkstemp(name)) > 2 && !close(fd) && !unlink(name));
	CHECK((f = tmpfile()) != 0); if (f) fclose(f);
}

static void memory(void)
{
	char *big = malloc(50 << 20);
	CHECK(big); memset(big, 1, 50 << 20);
	CHECK((big = realloc(big, 80 << 20)) && big[(50 << 20) - 1] == 1); free(big);
	char *m = mmap(0, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(m != MAP_FAILED && !m[5]); m[5] = 1; CHECK(!munmap(m, 1 << 20));
	FILE *f = fopen("/tmp/map", "w"); fputs("mapped file", f); fclose(f);
	int fd = open("/tmp/map", O_RDONLY);
	m = mmap(0, 11, PROT_READ, MAP_PRIVATE, fd, 0);
	CHECK(m != MAP_FAILED && !memcmp(m, "mapped file", 11)); munmap(m, 11); close(fd); unlink("/tmp/map");
	void *p[2000];
	for (int r = 0; r < 20; r++) {
		for (int i = 0; i < 2000; i++) { p[i] = malloc((i * 37 + r) % 5000); CHECK(p[i]); }
		for (int i = 0; i < 2000; i++) free(p[(i * 7) % 2000]);
	}
	CHECK(posix_memalign(p, 4096, 100) == 0 && !((long)p[0] & 4095)); free(p[0]);
}

static jmp_buf env;
static volatile int signalled;
static void on_signal(int s) { signalled = s; }
static int by_int(const void *a, const void *b) { return *(int *)a - *(int *)b; }

static void language(void)
{
	char b[100];
	volatile int n = 0;
	snprintf(b, sizeof b, "%5.2f|%-5d|%05x|%s|%lld|%g|%a", 3.14159, 42, 255, "s", 1LL << 40, 1e-10, 1.0);
	CHECK(!strcmp(b, " 3.14|42   |000ff|s|1099511627776|1e-10|0x1p+0"));
	CHECK(strtod("1.25e3", 0) == 1250 && strtol("-0x1F", 0, 0) == -31 && fabs(sin(1.0) - 0.8414709848) < 1e-9 && pow(2, 10) == 1024);
	CHECK(fabsl(sqrtl(2.0L) - 1.41421356237309504880L) < 1e-18L);
	if (!setjmp(env)) { n = 1; longjmp(env, 1); } else n++;
	CHECK(n == 2);
	int a[] = { 5, 3, 9, 1 }; qsort(a, 4, sizeof *a, by_int); CHECK(a[0] == 1 && a[3] == 9);
	signal(SIGUSR1, on_signal); raise(SIGUSR1); CHECK(signalled == SIGUSR1);
	setenv("LT", "yes", 1); CHECK(!strcmp(getenv("LT"), "yes"));
	CHECK(setlocale(LC_ALL, "") != 0);
	time_t t = time(0); struct tm *tm = gmtime(&t); CHECK(tm && tm->tm_year > 120);
	struct timespec x, y; clock_gettime(CLOCK_MONOTONIC, &x); usleep(20000); clock_gettime(CLOCK_MONOTONIC, &y);
	double ms = (y.tv_sec - x.tv_sec) * 1e3 + (y.tv_nsec - x.tv_nsec) / 1e6; CHECK(ms >= 19 && ms < 500);
	CHECK(sysconf(_SC_NPROCESSORS_ONLN) >= 1 && sysconf(_SC_PAGESIZE) == 4096);
}

static void programs(char *self)
{
	char b[200] = "", line[200];
	int st, in[2], out[2];
	pid_t pid;
	posix_spawn_file_actions_t fa;
	char *a1[] = { self, "child", "7", "two words", 0 };
	CHECK(!posix_spawn(&pid, self, 0, 0, a1, environ) && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 7);
	char *none[] = { "nothere", 0 };
	CHECK(posix_spawnp(&pid, "nothere", 0, 0, none, environ) == ENOENT);

	char *a2[] = { self, "echo", 0 };
	CHECK(!pipe(in) && !pipe(out));
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, in[0], 0);
	posix_spawn_file_actions_adddup2(&fa, out[1], 1);
	posix_spawn_file_actions_addclose(&fa, in[1]);
	posix_spawn_file_actions_addclose(&fa, out[0]);
	CHECK(!posix_spawn(&pid, self, &fa, 0, a2, environ));
	close(in[0]); close(out[1]);
	CHECK(write(in[1], "abc\ndef\n", 8) == 8);
	usleep(50000);
	CHECK(write(in[1], "last", 4) == 4);
	close(in[1]);
	FILE *f = fdopen(out[0], "r");
	while (fgets(line, sizeof line, f)) strcat(b, line);
	fclose(f);
	CHECK(waitpid(pid, &st, 0) == pid && WEXITSTATUS(st) == 3);
	CHECK(!strcmp(b, "<abc><def><last>\n"));

	snprintf(line, sizeof line, "%s child 5 'a b' > /tmp/out.txt", self);
	st = system(line);
	CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 5);
	CHECK((f = fopen("/tmp/out.txt", "r")) && fgets(b, sizeof b, f) && !strcmp(b, "child a b\n")); if (f) fclose(f);
	unlink("/tmp/out.txt");
	snprintf(line, sizeof line, "%s child 0 popen", self);
	CHECK((f = popen(line, "r")) && fgets(b, sizeof b, f) && !strcmp(b, "child popen\n") && !pclose(f));
	char *a3[] = { self, "crash", 0 };
	CHECK(!posix_spawn(&pid, self, 0, 0, a3, environ) && waitpid(pid, &st, 0) == pid && WIFSIGNALED(st));
}

int main(int c, char **v)
{
	if (c > 2 && !strcmp(v[1], "child")) { printf("child %s\n", v[c - 1]); return atoi(v[2]); }
	if (c > 1 && !strcmp(v[1], "crash")) { *(volatile int *)8 = 1; }
	if (c > 1 && !strcmp(v[1], "echo")) {
		char b[100]; int n = 0;
		while (fgets(b, sizeof b, stdin)) { b[strcspn(b, "\n")] = 0; printf("<%s>", b); n++; }
		puts("");
		return n;
	}
	setvbuf(stdout, 0, _IOLBF, 0);
	printf("LIBC language\n"); language();
	printf("LIBC memory\n"); memory();
	printf("LIBC files\n"); files();
	printf("LIBC threads\n"); threads();
	printf("LIBC programs (%s)\n", v[0]); programs(v[0]);
	printf(bad ? "LIBC FAIL %d\n" : "LIBC PASS\n", bad);
	return bad != 0;
}
