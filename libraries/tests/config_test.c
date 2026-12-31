#define SLIB_POOL           /* and the pool of small pieces with it */
#define CONFIG_FOLDER "settings"
#include "../config/config.c"
#include "check.h"

int main(void) {
    const char* e = NULL;
    config_t* c = config_open("game");
    CHECK(c && config_int(c, "volume", 80) == 80 && !strcmp(config_get(c, "name", "x"), "x") && config_bool(c, "full", 1) == 1);
    CHECK(config_set_int(c, "volume", -60) && config_set(c, "name", " a \\ b\nc ") && config_set_bool(c, "full", 0) && config_set(c, "q", "\"q\"") && config_set(c, "empty", ""));
    CHECK(!config_set(c, "no key", "x") && !config_set(c, "", "x") && !config_set(c, "k", NULL) && config_set_int(c, "least", INT64_MIN + 1));
    CHECK(config_save(c, &e)); config_close(c);
    c = config_open("game");
    CHECK(config_int(c, "volume", 0) == -60 && !strcmp(config_get(c, "name", ""), " a \\ b\nc ") && !config_bool(c, "full", 1) && !strcmp(config_get(c, "q", ""), "\"q\"") && !strcmp(config_get(c, "empty", "x"), "") && config_int(c, "least", 0) == INT64_MIN + 1);
    config_close(c);
    CHECK(system("printf '# mine\\r\\n\\n  size=12  \\nbad line\\nON = Yes\\nsize = 13\\npath = 0:\\\\\\\\dir\\n; end' > settings/hand.conf") == 0);
    c = config_open("hand");
    CHECK(config_int(c, "size", 0) == 13 && config_bool(c, "ON", 0) == 1 && config_int(c, "ON", 5) == 5 && !strcmp(config_get(c, "path", ""), "0:\\dir"));
    config_set(c, "size", "14"); config_remove(c, "ON"); CHECK(config_save(c, &e)); config_close(c);
    CHECK(system("printf '# mine\\n\\nsize = 12\\nbad line\\nsize = 14\\npath = 0:\\\\\\\\dir\\n; end\\n' | cmp - settings/hand.conf") == 0);
    c = config_open("no/such/f.conf"); CHECK(c && !config_save(c, &e) && !strcmp(e, NOT_WRITTEN)); config_close(c);
    /* The pool: pieces don't overlap and are used again. */
    unsigned char* p[500] = {0}; unsigned size[500] = {0}; int bad = 0;
    for (int i = 0; i < 200000; i++) {
        unsigned k = rnd(500);
        for (unsigned b = 0; b < size[k]; b++) bad += p[k][b] != (unsigned char)k;
        if (rnd(2)) { pool_free(p[k]); p[k] = NULL; size[k] = 0; }
        else { unsigned was = size[k]; size[k] = was + rnd(rnd(20) ? 60 : 1500); if (size[k] > 3000) size[k] = was; p[k] = pool_realloc(p[k], size[k]); if (size[k]) memset(p[k], (int)k, size[k]); }
    }
    CHECK(!bad);
    return done("config");
}
