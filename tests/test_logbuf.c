#include "skyframe_logbuf.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put(sf_logbuf_t *b, const char *s) { sf_logbuf_write(b, s, strlen(s)); }
static const char *read_all(const sf_logbuf_t *b, uint64_t from, uint64_t *start) {
    static char out[256];
    size_t n = sf_logbuf_read(b, from, out, sizeof(out) - 1, start);
    out[n] = 0;
    return out;
}

int main(void) {
    /* The ring: in order, then the oldest falls out. */
    {
        char mem[16];
        sf_logbuf_t b;
        uint64_t start;
        sf_logbuf_init(&b, mem, sizeof(mem));
        assert(b.head == 0 && sf_logbuf_oldest(&b) == 0);
        assert(!strcmp(read_all(&b, 0, &start), "") && start == 0);
        put(&b, "one\ntwo\n");
        assert(!strcmp(read_all(&b, 0, &start), "one\ntwo\n") && start == 0);
        assert(!strcmp(read_all(&b, 4, &start), "two\n") && start == 4);
        assert(!strcmp(read_all(&b, 8, &start), "") && start == 8);    /* at the end */
        assert(!strcmp(read_all(&b, 99, &start), "") && start == 8);   /* past it */
        put(&b, "three\nfour\n");                                         /* 19 bytes: 3 fell out */
        assert(b.head == 19 && sf_logbuf_oldest(&b) == 3);
        /* From the start: the cut line "\n" (rest of "one") is skipped to the first whole line. */
        assert(!strcmp(read_all(&b, 0, &start), "two\nthree\nfour\n") && start == 4);
        assert(!strcmp(read_all(&b, 8, &start), "three\nfour\n") && start == 8);
        put(&b, "fivefive\n");                                            /* 28: "two\nthree" partly gone */
        assert(sf_logbuf_oldest(&b) == 12);
        assert(!strcmp(read_all(&b, 0, &start), "four\nfivefive\n") && start == 14);
        /* Limited by the reader's room. */
        char small[5];
        assert(sf_logbuf_read(&b, 14, small, sizeof(small), &start) == 5 && !memcmp(small, "four\n", 5));
        /* Longer than the ring: only its end is kept. */
        put(&b, "0123456789abcdefXYZ\n");
        assert(b.head == 48 && sf_logbuf_oldest(&b) == 32);
        uint64_t s2;
        size_t n = sf_logbuf_read(&b, 32, small, sizeof(small), &s2);
        assert(n == 5 && s2 == 32 && !memcmp(small, "456789abcdefXYZ\n", 5));
        /* A ring with no line breaks left in it: nothing whole to show. */
        assert(!strcmp(read_all(&b, 0, &start), "") && start == 48);
    }
    /* Many wraps: positions keep counting. */
    {
        char mem[64];
        sf_logbuf_t b;
        uint64_t start;
        sf_logbuf_init(&b, mem, sizeof(mem));
        char line[16];
        for (int i = 0; i < 1000; i++) { snprintf(line, sizeof(line), "line %04d\n", i); put(&b, line); }
        assert(b.head == 10000);
        const char *s = read_all(&b, 0, &start);
        assert(!strcmp(s, "line 0994\nline 0995\nline 0996\nline 0997\nline 0998\nline 0999\n") && start == 9940);
        /* A reader that kept up gets only what's new. */
        put(&b, "new\n");
        assert(!strcmp(read_all(&b, 10000, &start), "new\n"));
    }
    /* No memory: nothing kept, nothing breaks. */
    {
        sf_logbuf_t b;
        uint64_t start = 7;
        sf_logbuf_init(&b, NULL, 128);
        put(&b, "x\n");
        assert(!strcmp(read_all(&b, 0, &start), "") && start == 0);
    }
    /* Redaction of the saved Wi-Fi names. */
    {
        const char *words[] = {"HomeNet", "", NULL, "ab", "Fi"};
        char line[96];
        snprintf(line, sizeof(line), "I (5) wifi: trying \"HomeNet\" first, then HomeNet-5G\n");
        assert(sf_log_redact(line, sizeof(line), words, 5) == 2);
        assert(!strcmp(line, "I (5) wifi: trying \"<Wi-Fi>\" first, then <Wi-Fi>-5G\n"));
        snprintf(line, sizeof(line), "ab abc homenet\n");                 /* too short, and case counts */
        assert(sf_log_redact(line, sizeof(line), words, 5) == 0 && !strcmp(line, "ab abc homenet\n"));
        /* A name shorter than the blank, near the end of a full buffer: cut, never past it. */
        const char *shortw[] = {"Net"};
        char tight[12];
        snprintf(tight, sizeof(tight), "xx Net yy\n");                    /* 10 + NUL */
        assert(sf_log_redact(tight, sizeof(tight), shortw, 1) == 1);
        assert(!strcmp(tight, "xx <Wi-Fi> "));                            /* 11 + NUL */
        snprintf(tight, sizeof(tight), "xxxxxxxxNet");
        assert(sf_log_redact(tight, sizeof(tight), shortw, 1) == 1 && !strcmp(tight, "xxxxxxxx<Wi"));
        /* Names that look like the blank itself are left alone (no endless matching). */
        const char *odd[] = {"Wi-Fi"};
        snprintf(line, sizeof(line), "Wi-Fi up\n");
        assert(sf_log_redact(line, sizeof(line), odd, 1) == 0);
        assert(sf_log_redact(line, sizeof(line), NULL, 3) == 0);
    }
    /* Line colours. */
    assert(sf_log_level("E (12) net: failed", 18) == 'E');
    assert(sf_log_level("\033[0;33mW (4) x: y\033[0m", 22) == 'W');
    assert(sf_log_level("\033[0;32mI (4) x", 14) == 'I');
    assert(sf_log_level("Rebooting...", 12) == 0);
    assert(sf_log_level("E", 1) == 0 && sf_log_level("I (", 2) == 0);
    puts("logbuf tests passed");
    return 0;
}
