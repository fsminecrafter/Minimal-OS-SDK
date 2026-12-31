#include "../image/image.c"
#include "check.h"

static unsigned char* slurp(const char* p, size_t* n) { FILE* f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f); unsigned char* d = malloc(*n + 1); if (fread(d, 1, *n, f) != *n) *n = 0; fclose(f); return d; }

static int same(const image_t* a, const image_t* b, int most) {
    if (!a || !b || a->width != b->width || a->height != b->height) return 0;
    for (int i = 0; i < a->width * a->height; i++)
        for (int s = 0; s < 32; s += 8) if (abs((int)(a->pixels[i] >> s & 255) - (int)(b->pixels[i] >> s & 255)) > most) return 0;
    return 1;
}

int main(int c, char** v) {
    const char* e = NULL;
    CHECK(system("python3 - <<'P'\nfrom PIL import Image\nimport random\nrandom.seed(1)\n"
        "im=Image.new('RGBA',(97,61))\n"
        "im.putdata([((x*5)&255,(y*4)&255,(x*y)&255,255 if x<60 else (x*3)&255) for y in range(61) for x in range(97)])\n"
        "rgb=Image.merge('RGB',im.split()[:3]);im.save('a.png');rgb.save('b.png');rgb.quantize(200).save('p.png');rgb.quantize(13).save('p4.png');rgb.convert('L').save('l.png')\n"
        "rgb.save('b.bmp');rgb.quantize(200).save('p.bmp');rgb.convert('1').save('1.bmp');rgb.quantize(64).save('g.gif')\n"
        "rgb.convert('1').save('1.png');rgb.quantize(13).convert('RGB').save('p4rgb.png');rgb.quantize(200).convert('RGB').save('prgb.png');rgb.quantize(64).convert('RGB').save('grgb.png');rgb.convert('1').convert('RGB').save('1rgb.png')\n"
        "s=Image.new('RGB',(96,64));s.putdata([(x*2,y*3,128) for y in range(64) for x in range(96)]);s.save('s.png')\n"
        "s.save('s.jpg',quality=95);s.save('sp.jpg',quality=95,progressive=True)\n"
        "T=Image.Transpose\nfor o,t in {2:T.FLIP_LEFT_RIGHT,3:T.ROTATE_180,4:T.FLIP_TOP_BOTTOM,5:T.TRANSPOSE,6:T.ROTATE_90,7:T.TRANSVERSE,8:T.ROTATE_270}.items():\n"
        " x=Image.Exif();x[0x112]=o;s.transpose(t).save(f'o{o}.jpg',quality=95,exif=x)\n"
        "n=Image.new('RGB',(300,200));n.putdata([tuple(random.randrange(256) for _ in range(3)) for _ in range(60000)]);n.save('n.png')\nP") == 0);
    image_t* a = image_load("a.png", &e), *b = image_load("b.png", &e), *s = image_load("s.png", &e), *t;
    CHECK(a && a->width == 97 && a->height == 61 && a->has_alpha && a->pixels[97 * 2 + 3] == 0xFF0F0806u);
    CHECK(b && !b->has_alpha);
    static const char* const pairs[][2] = {{"b.bmp", "b.png"}, {"p.png", "prgb.png"}, {"p4.png", "p4rgb.png"}, {"p.bmp", "prgb.png"}, {"1.bmp", "1rgb.png"}, {"1.png", "1rgb.png"}, {"g.gif", "grgb.png"}};
    for (size_t i = 0; i < sizeof pairs / sizeof *pairs; i++) {
        image_t* x = image_load(pairs[i][0], &e), *y = image_load(pairs[i][1], &e);
        if (!same(x, y, 0)) printf("%s: ", pairs[i][0]);
        CHECK(same(x, y, 0));
        image_free(x); image_free(y);
    }
    t = image_load("s.jpg", &e); CHECK(same(t, s, 6)); image_free(t);
    t = image_load("sp.jpg", &e); CHECK(same(t, s, 6)); image_free(t);
    for (int o = 2; o < 9; o++) {
        char name[32];
        sprintf(name, "o%d.jpg", o);
        t = image_load(name, &e);
        if (!same(t, s, 8)) printf("orientation %d: ", o);
        CHECK(same(t, s, 8));
        image_free(t);
    }
    /* Saving, read back by us and by Pillow. */
    image_t* n = image_load("n.png", &e);
    static const char* const kinds[] = {"png", "bmp", "img"};
    image_t* all[] = {a, b, n};
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < 3; i++) {
            char name[32];
            sprintf(name, "out%d.%s", i, kinds[k]);
            CHECK(image_save(all[i], name, &e));
            t = image_load(name, &e);
            CHECK(same(t, all[i], 0) && t->has_alpha == all[i]->has_alpha);
            image_free(t);
        }
    CHECK(system("python3 -c \"\nfrom PIL import Image\nfor i,f in enumerate(['a','b','n']):\n for k in ['png','bmp']:\n  x=Image.open(f'out{i}.{k}');x.load();y=Image.open(f+'.png');assert x.mode==y.mode and x.tobytes()==y.tobytes(),(f,k,x.mode)\n\"") == 0);
    size_t ours = 0, theirs = 0;
    free(slurp("out1.png", &ours)); free(slurp("b.png", &theirs));
    CHECK(ours < theirs * 13 / 10);
    /* Size. */
    t = image_resize(s, 96, 64); CHECK(same(t, s, 0)); image_free(t);
    t = image_resize(s, 48, 32); CHECK(t && t->pixels[0] >> 24 == 255 && abs((int)(t->pixels[48 * 16 + 24] >> 16 & 255) - 97) < 3);
    image_t* u = image_resize(t, 96, 64); CHECK(same(u, s, 4)); image_free(u); image_free(t);
    t = image_resize(a, 1, 1); CHECK(t != NULL); image_free(t);
    t = image_resize(a, 1000, 3); CHECK(t && t->width == 1000 && t->height == 3); image_free(t);
    CHECK(!image_resize(a, 0, 5) && !image_new(-1, 4) && !image_new(100000, 100000));
    /* What can't work says why. */
    CHECK(!image_load("missing.png", &e) && !strcmp(e, NO_FILE));
    CHECK(!image_decode("hello", 5, &e) && !strcmp(e, NOT_KNOWN));
    CHECK(!image_save(a, "x.jpg", &e) && strstr(e, ".png"));
    CHECK(!image_save(a, "no/such/x.png", &e) && !strcmp(e, NOT_WRITTEN));
    CHECK(!image_load("missing.png", NULL));
    CHECK(image_known_name("0:/a/B.JPeG") && image_known_name("x.img") && !image_known_name("png") && !image_known_name("a.txt"));
    if (c > 1) {
        static const char* const seeds[] = {"a.png", "p4.png", "l.png", "1.png", "b.bmp", "p.bmp", "1.bmp", "out0.bmp", "g.gif", "s.jpg", "sp.jpg", "o6.jpg", "out0.img"};
        time_t end = time(NULL) + 12;
        unsigned long rounds = 0;
        for (rnd_state = (unsigned)end; time(NULL) < end; rounds++) {
            size_t size, m;
            unsigned char* d = slurp(seeds[rounds % (sizeof seeds / sizeof *seeds)], &size), *x = damage(d, size, &m);
            image_free(image_decode(x, m, &e));
            free(x); free(d);
        }
        printf("image: %lu damaged files\n", rounds);
    }
    image_free(a); image_free(b); image_free(s); image_free(n);
    (void)v;
    return done("image");
}
