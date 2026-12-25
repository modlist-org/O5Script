// Breaks sources at random and compiles and runs them: whatever comes out,
// the library may not crash, and may not blame itself.
//     mutate <first seed> <count> files...
#include "o5script.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t state;
static unsigned roll(unsigned n) {
    state ^= state << 13; state ^= state >> 7; state ^= state << 17;
    return (unsigned)((state * 0x2545F4914F6CDD1Dull >> 32) % n);
}
static char *files[256];
static size_t sizes[256];
static int file_n;
static const char *bits[] = {"{", "}", "(", ")", "[", "]", "|", ";", ",", ".", ":", "?", "!", "\"", "=>", "..", "..=", "0", "1", "-1", "1.5", "9223372036854775807",
    "slf", "mem {", "jmp ", "lop ", "ret ", "let ", "sta ", "con ", "ext ", "fun ", "stu ", "enm ", "nul", "tru", "out", "skp", "[]int", "{str: int}", "?str", "@(\"std.mat\")", "//", "\\", "\xff", "'a'", "+%", "~/", "==", "&&", "??"};

int main(int argc, char **argv) {
    uint64_t seed = strtoull(argv[1], 0, 10), count = strtoull(argv[2], 0, 10);
    for (int i = 3; i < argc && file_n < 256; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) continue;
        files[file_n] = malloc(1 << 20);
        sizes[file_n] = fread(files[file_n], 1, 1 << 20, f);
        file_n++;
        fclose(f);
    }
    char *text = malloc(4 << 20);
    long ran = 0, compiled = 0;
    for (uint64_t s = seed; s < seed + count; s++) {
        state = s * 0x9E3779B97F4A7C15ull + 1;
        FILE *now = fopen(argv[0][0] ? "mutate.seed" : "", "w");
        if (now) { fprintf(now, "%llu", (unsigned long long)s); fclose(now); }
        int k = roll(file_n);
        // A piece of the file, from one line start to another.
        size_t from = roll((unsigned)sizes[k]), len = roll(6000) + 20;
        while (from && files[k][from - 1] != '\n') from--;
        if (roll(3) == 0) { from = 0; len = sizes[k]; }
        if (from + len > sizes[k]) len = sizes[k] - from;
        memcpy(text, files[k] + from, len);
        for (unsigned n = roll(6); n--;) {
            size_t at = len ? roll((unsigned)len) : 0, cut = 0;
            const char *put = "";
            switch (roll(5)) {
                case 0: cut = roll(12); break;
                case 1: put = bits[roll(sizeof bits / sizeof *bits)]; break;
                case 2: cut = 1 + roll(4); put = bits[roll(sizeof bits / sizeof *bits)]; break;
                case 3: { // The same again somewhere else.
                    size_t a = len ? roll((unsigned)len) : 0, m = roll(200);
                    if (a + m > len) m = len - a;
                    char *copy = malloc(m + 1);
                    memcpy(copy, text + a, m);
                    memmove(text + at + m, text + at, len - at);
                    memcpy(text + at, copy, m);
                    len += m;
                    free(copy);
                    continue;
                }
                default: if (len) text[at] = (char)roll(256); continue;
            }
            if (at + cut > len) cut = len - at;
            size_t m = strlen(put);
            memmove(text + at + m, text + at + cut, len - at - cut);
            memcpy(text + at, put, m);
            len += m - cut;
        }
        o5s_program *p = o5s_compile(text, len, "m.o5s");
        for (int i = 0; i < o5s_notes(p); i++) {
            const char *what = o5s_note(p, i, 0, 0, 0);
            if (strstr(what, "compiler bug") || strstr(what, "runtime error")) {
                printf("seed %llu: %s\n", (unsigned long long)s, what);
                char name[64];
                sprintf(name, "mutate-%llu.o5s", (unsigned long long)s);
                FILE *f = fopen(name, "wb");
                if (f) { fwrite(text, 1, len, f); fclose(f); }
                break;
            }
        }
        compiled += !o5s_errors(p);
        o5s_limit(p, 200000);
        for (int i = 0; i < o5s_functions(p); i++) {
            int params;
            o5s_function(p, i, 0, &params);
            o5s_value args[32] = {0};
            ran += o5s_call(p, i, args, params, 0) == O5S_OK;
        }
        o5s_free(p);
    }
    printf("%llu sources, %ld of them compiled, %ld functions ran\n", (unsigned long long)count, compiled, ran);
    free(text);
    return 0;
}
