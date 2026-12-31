#include "../archive/archive.c"
#include "check.h"

static int packs(const uint8_t* d, size_t n) {
    df_out o; df_in s;
    memset(&o, 0, sizeof o); memset(&s, 0, sizeof s);
    df_pack(&o, d, n);
    s.in = o.out; s.size = o.len; s.max = n;
    int ok = !o.bad && df_unpack(&s) && s.len == n && (!n || !memcmp(s.out, d, n)) && s.pos == o.len && o.len <= n + n / 1000 + 16;
    free(o.out); free(s.out);
    return ok;
}
static int stop_at_2(void* d, int done, int total, const char* name) { (void)total; (void)name; *(int*)d = done; return done < 2; }

int main(int c, char** v) {
    const char* e = NULL;
    size_t n;
    static uint8_t buf[400000];
    /* Our packer against our unpacker, with all sorts of data. */
    for (int k = 0; k < 60; k++) {
        unsigned size = k < 20 ? (unsigned)k : 1 + rnd(sizeof buf - 1), kind = rnd(4);
        for (unsigned i = 0; i < size; i++) buf[i] = (uint8_t)(kind == 0 ? rnd(256) : kind == 1 ? 7 : kind == 2 ? (uint8_t)"the quick brown fox "[rnd(20)] : i % 1000 < 900 && i > 5000 ? buf[i - 4999] : rnd(256));
        CHECK(packs(buf, size));
    }
    /* Symbols whose code would need more than 15 bits. */
    { unsigned at = 0, a = 1, b = 1; for (int s = 0; s < 25; s++) { for (unsigned i = 0; i < a && at < sizeof buf; i++) buf[at++] = (uint8_t)s; unsigned t = a + b; a = b; b = t; }
      for (unsigned i = at; i > 1; i--) { unsigned j = rnd(i); uint8_t t = buf[i - 1]; buf[i - 1] = buf[j]; buf[j] = t; } CHECK(packs(buf, at)); }

    CHECK(system("mkdir -p in/sub/empty && cd in && printf hello > a.txt && python3 -c \"\nopen('big.txt','w').write(''.join('line %d\\n'%i for i in range(50000)))\nimport random;random.seed(2);open('sub/noise.bin','wb').write(random.randbytes(70000))\" && : > sub/zero"
                 " && touch -d '2024-05-06 07:08:10 UTC' a.txt && python3 - <<'P'\n"
                 "import zipfile,tarfile,gzip,io,shutil\nshutil.make_archive('../t','zip','.');shutil.make_archive('../t','tar','.');shutil.make_archive('../t','gztar','.')\n"
                 "gzip.open('../big.txt.gz','wb').write(open('big.txt','rb').read())\n"
                 "z=zipfile.ZipFile('../bad.zip','w');z.writestr('../../up.txt','x');z.writestr('/abs/0:/c.txt','y');z.writestr('..\\\\\\\\w.txt','z');z.comment=b'c'*5000;z.close()\n"
                 "t=tarfile.open('../long.tar','w',format=tarfile.GNU_FORMAT);i=tarfile.TarInfo('d'*90+'/'+'e'*90+'/f.txt');i.size=2;t.addfile(i,io.BytesIO(b'ok'));t.close()\n"
                 "t=tarfile.open('../pax.tar','w',format=tarfile.PAX_FORMAT);i=tarfile.TarInfo('d'*90+'/'+'g'*150+'.txt');i.size=2;t.addfile(i,io.BytesIO(b'ok'));t.close()\nP") == 0);
    static const char* const kinds[][2] = {{"t.zip", "zip"}, {"t.tar", "tar"}, {"t.tar.gz", "tar"}};
    for (int k = 0; k < 3; k++) {
        archive_t* a = archive_open(kinds[k][0], &e);
        CHECK(a && !strcmp(archive_kind(a), kinds[k][1]));
        if (!a) { printf("%s\n", e); continue; }
        int i = archive_find(a, "a.txt");
        char* t = archive_read(a, i, &n, &e);
        CHECK(t && n == 5 && !strcmp(t, "hello") && archive_entry(a, i)->size == 5);
        if (k) CHECK(archive_entry(a, i)->modified == 1714979290);
        archive_free_data(t);
        char cmd[200];
        sprintf(cmd, "out%d", k);
        CHECK(archive_extract_all(a, cmd, NULL, NULL, &e));
        sprintf(cmd, "diff -r in out%d", k);
        CHECK(system(cmd) == 0);
        int done = 0;
        CHECK(!archive_extract_all(a, "outx", stop_at_2, &done, &e) && done == 2);
        CHECK(!archive_read(a, archive_find(a, "sub"), &n, &e) && !archive_read(a, 999, &n, &e) && !archive_entry(a, -1));
        archive_close(a);
    }
    archive_t* a = archive_open("big.txt.gz", &e);
    CHECK(a && archive_count(a) == 1 && !strcmp(archive_entry(a, 0)->name, "big.txt") && archive_extract(a, 0, "x/y/big.txt", &e));
    CHECK(system("cmp in/big.txt x/y/big.txt") == 0);
    archive_close(a);
    a = archive_open("bad.zip", &e);
    CHECK(a && !strcmp(archive_entry(a, 0)->name, "up.txt") && !strcmp(archive_entry(a, 1)->name, "abs/0_/c.txt") && !strcmp(archive_entry(a, 2)->name, "w.txt"));
    archive_close(a);
    a = archive_open("long.tar", &e); CHECK(a && archive_count(a) == 1 && strlen(archive_entry(a, 0)->name) == 187); archive_close(a);
    a = archive_open("pax.tar", &e); CHECK(a && archive_count(a) == 1 && strlen(archive_entry(a, 0)->name) == 245); archive_close(a);

    /* Making one, read by us and by Python and unzip's rules. */
    archive_writer_t* w = archive_create("new.zip", &e);
    CHECK(w && archive_add(w, "in", "in", &e) && archive_add_data(w, "note.txt", "hi", 2, &e));
    CHECK(access("new.zip", F_OK) && archive_finish(w, &e) && access("new.zip.part", F_OK));
    CHECK(system("python3 -c \"\nimport zipfile;z=zipfile.ZipFile('new.zip');assert z.testzip() is None;z.extractall('py');assert z.read('note.txt')==b'hi'\nassert z.getinfo('in/a.txt').date_time==(2024,5,6,7,8,10),z.getinfo('in/a.txt').date_time\nimport os;assert os.path.getsize('new.zip')<os.path.getsize('t.zip')*1.15\" && diff -r in py/in") == 0);
    a = archive_open("new.zip", &e); CHECK(a && archive_extract_all(a, "back/", NULL, NULL, &e) && system("diff -r in back/in") == 0); archive_close(a);
    w = archive_create("gone.zip", &e); archive_cancel(w); CHECK(access("gone.zip", F_OK) && access("gone.zip.part", F_OK));
    w = archive_create("empty.zip", &e); CHECK(archive_finish(w, &e)); a = archive_open("empty.zip", &e); CHECK(a && !archive_count(a)); archive_close(a);
    w = archive_create("m.zip", &e); CHECK(!archive_add(w, "missing", "m", &e) && !strcmp(e, NO_FILE)); archive_cancel(w);
    { int d = 0; w = archive_create("w.zip", &e); archive_watch(w, stop_at_2, &d); CHECK(!archive_add(w, "in", "in", &e) && d == 2 && !strcmp(e, STOPPED) && !archive_finish(w, &e) && access("w.zip.part", F_OK) && access("w.zip", F_OK)); }
    CHECK(!archive_create("no/dir/a.zip", &e));
    size_t p; uint8_t* z = archive_gzip("some text some text", 19, &p, &e), *back;
    FILE* f = fopen("s.gz", "wb"); fwrite(z, 1, p, f); fclose(f);
    CHECK(system("[ \"$(gzip -dc s.gz)\" = 'some text some text' ]") == 0);
    back = archive_gunzip(z, p, &n, &e); CHECK(back && n == 19 && !strcmp((char*)back, "some text some text")); free(back);
    z[p - 6] ^= 1; CHECK(!archive_gunzip(z, p, &n, &e) && !strcmp(e, DAMAGED)); free(z);
    CHECK(!archive_open("in/a.txt", &e) && !strcmp(e, NOT_KNOWN)); CHECK(!archive_open("none", &e) && !strcmp(e, NO_FILE)); CHECK(!archive_open("in", &e));
    if (c > 1) {
        static const char* const seeds[] = {"s.zip", "s.tar", "long.tar", "pax.tar", "s.gz", "s.tgz", "bad.zip"};
        CHECK(system("rm -r in/big.txt in/sub/noise.bin; cd in && python3 -c \"import shutil;[shutil.make_archive('../s',k,'.') for k in ('zip','tar','gztar')]\" && mv ../s.tar.gz ../s.tgz") == 0);
        time_t end = time(NULL) + 12;
        unsigned long rounds = 0;
        for (rnd_state = (unsigned)end; time(NULL) < end; rounds++) {
            size_t size, m;
            uint8_t* d = os_load(seeds[rounds % 7], 1 << 20, &size, &e), *x = damage(d, size, &m);
            f = fopen("fz", "wb"); fwrite(x, 1, m, f); fclose(f);
            a = archive_open("fz", &e);
            for (int i = 0; i < archive_count(a); i++) free(archive_read(a, i, &n, &e));
            archive_close(a);
            free(archive_gunzip(x, m, &n, &e));
            free(x); free(d);
        }
        printf("archive: %lu damaged files\n", rounds);
    }
    (void)v;
    return done("archive");
}
