#include "../json/json.c"
#include "check.h"

static int fails(const char* text, const char* why) { const char* e = "?"; json_t* j = json_parse(text, &e); int ok = !j && !strcmp(e, why); if (!ok) printf("%s -> %s\n", text, e); json_free(j); return ok; }
static int again(const char* text, const char* want) { json_t* j = json_parse(text, NULL); char* t = json_write(j, 0); int ok = t && !strcmp(t, want); if (!ok) printf("%s -> %s\n", text, t); json_free_text(t); json_free(j); return ok; }

int main(int c, char** v) {
    const char* e = NULL;
    json_t* j = json_parse(" {\"name\": \"Ada \\u00e5\\n\\ud83d\\ude00\", \"scores\": [3, -5.25, 1e3], \"ok\": true, \"n\": null, \"in\": {\"deep\": [[]]}} ", &e);
    CHECK(j && !strcmp(json_string(json_get(j, "name"), ""), "Ada \xC3\xA5\n\xF0\x9F\x98\x80"));
    CHECK(json_int(json_at(json_get(j, "scores"), 0), 0) == 3 && json_number(json_at(json_get(j, "scores"), 1), 0) == -5.25 && json_int(json_at(json_get(j, "scores"), 2), 0) == 1000);
    CHECK(json_bool(json_get(j, "ok"), 0) == 1 && json_type(json_get(j, "n")) == JSON_NULL && json_type(json_get(j, "zz")) == JSON_MISSING);
    CHECK(json_int(json_at(json_get(json_get(j, "nothing"), "here"), 7), 42) == 42 && !strcmp(json_string(json_get(j, "ok"), "no"), "no") && json_count(j) == 5 && !strcmp(json_key(j, 1), "scores") && !json_key(j, 5));
    json_free(j);
    CHECK(again("[1,2.50,\"a\\/b\\\\\\\"\",{\"a\":1,\"a\":2}]", "[1,2.5,\"a/b\\\\\\\"\",{\"a\":2}]"));
    CHECK(again("[0,-0,0.0,1.0,-0.0,1e400,123456789012345678,9223372036854775807,-9223372036854775808,1e-7,0.0001]", "[0,-0.0,0.0,1.0,-0.0,null,123456789012345678,9223372036854775807,-9223372036854775808,1e-7,0.0001]"));
    CHECK(again("\"\\u0001\\u0000\\ud800x\"", "\"\\u0001\xEF\xBF\xBD\xEF\xBF\xBDx\""));
    CHECK(fails("{\n\"a\": 1\n\"b\": 2}", "Line 3: a , or } is missing."));
    CHECK(fails("[1,]", "Line 1: this is not a value.") && fails("", "Line 1: a value is missing.") && fails("[1 2]", "Line 1: a , or ] is missing.") && fails("{a:1}", "Line 1: a name in \" \" is missing."));
    CHECK(fails("\"abc", "Line 1: a \" is missing.") && fails("\"a\nb\"", "Line 1: a \" is missing.") && fails("01", "Line 1: a number can't start with 0.") && fails("1.", "Line 1: a number is not finished.") && fails("[] x", "Line 1: there is more after the end.") && fails("\"\\x\"", "Line 1: a \\ is followed by something unknown.") && fails("{\"a\" 1}", "Line 1: a : is missing."));
    char deep[2000]; memset(deep, '[', 1999); deep[1999] = 0; CHECK(fails(deep, "Line 1: too many [ and { inside each other."));
    /* Numbers: the text must read as the same number, with us and with strtod. */
    int wrong_own = 0, wrong_c = 0, longer = 0;
    for (int i = 0; i < 300000; i++) {
        union { double d; uint64_t u; } x;
        if (i & 1) x.u = (uint64_t)rnd(1 << 24) << 40 ^ (uint64_t)rnd(1 << 24) << 20 ^ rnd(1 << 24);
        else x.d = (double)rnd(1000000) / 1000 * (i & 2 ? 1 : 1e-6);
        if (x.d != x.d || x.d - x.d != 0 || (x.d != 0 && __builtin_fabs(x.d) < 2.3e-308)) continue;
        char t[40], s[40];
        number_text(x.d, t);
        json_t* n = json_parse(t, NULL);
        wrong_own += json_number(n, 0) != x.d;
        wrong_c += strtod(t, NULL) != x.d;
        for (int p = 1; p < 18; p++) { snprintf(s, sizeof s, "%.*g", p, x.d); if (strtod(s, NULL) == x.d) { int a = 0, b = 0; for (char* q = t; *q && *q != 'e'; q++) a += *q >= '1' && *q <= '9'; for (char* q = s; *q && *q != 'e'; q++) b += *q >= '1' && *q <= '9'; longer += a > b + 2; break; } }
        json_free(n);
    }
    printf("json: numbers read back wrong by us %d, by strtod %d, too long %d\n", wrong_own, wrong_c, longer);
    CHECK(!wrong_own && wrong_c < 30 && longer < 30);
    /* Building. */
    json_t* o = json_object(), *a = json_array();
    for (int i = 0; i < 100; i++) CHECK(json_add(a, json_new_int(i)));
    CHECK(json_set(o, "list", a) && json_set(o, "x", json_new_string("one")) && json_set(o, "x", json_new_number(0.1)) && json_set(o, "gone", json_new_null()));
    json_remove(o, 2); json_remove(o, 9); json_remove(a, 0);
    CHECK(json_count(o) == 2 && json_count(a) == 99 && json_int(json_at(a, 0), 0) == 1);
    CHECK(!json_add(o, json_new_int(1)) && !json_set(a, "x", json_new_int(1)) && !json_set(o, "x", NULL));
    CHECK(json_save(o, "o.json", &e) && system("python3 -c \"import json;d=json.load(open('o.json'));assert d=={'list':list(range(1,100)),'x':0.1}\"") == 0);
    j = json_load("o.json", &e); char* t1 = json_write(j, 1), *t2 = json_write(o, 1); CHECK(t1 && t2 && !strcmp(t1, t2));
    json_free_text(t1); json_free_text(t2); json_free(j); json_free(o);
    CHECK(!json_load("none.json", &e) && !json_write(NULL, 0));
    if (c > 1) {
        static const char seed[] = "{\"a\": [1, 2.5e-3, \"x\\u00e5\\ud83d\\ude00\\n\"], \"b\": {\"c\": null, \"d\": [true, false]}, \"e\": -12345678901234567890}";
        time_t end = time(NULL) + 6;
        unsigned long rounds = 0;
        for (rnd_state = (unsigned)end; time(NULL) < end; rounds++) {
            size_t m;
            unsigned char* x = damage((const unsigned char*)seed, sizeof seed - 1, &m);
            j = json_parse_data(x, m, &e);
            if (j) { char* t = json_write(j, 1); json_t* k = json_parse(t, &e); char* u = json_write(k, 1); if (!u || strcmp(t, u)) { CHECK(!"writes something else the second time"); printf("%s\n%s\n", t, u ? u : e); break; } json_free_text(t); json_free_text(u); json_free(k); }
            json_free(j); free(x);
        }
        printf("json: %lu damaged texts\n", rounds);
    }
    (void)v;
    return done("json");
}
