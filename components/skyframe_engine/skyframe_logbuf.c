#include "skyframe_logbuf.h"
#include <string.h>

void sf_logbuf_init(sf_logbuf_t *b, char *mem, uint32_t cap)
{
    b->mem = mem;
    b->cap = mem ? cap : 0;
    b->head = 0;
}

void sf_logbuf_write(sf_logbuf_t *b, const char *text, size_t n)
{
    if (!b->cap || !n) return;
    if (n > b->cap) {   /* only the end fits */
        b->head += n - b->cap;
        text += n - b->cap;
        n = b->cap;
    }
    uint32_t at = (uint32_t)(b->head % b->cap), first = b->cap - at;
    if (first > n) first = (uint32_t)n;
    memcpy(b->mem + at, text, first);
    memcpy(b->mem, text + first, n - first);
    b->head += n;
}

uint64_t sf_logbuf_oldest(const sf_logbuf_t *b)
{
    return b->head > b->cap ? b->head - b->cap : 0;
}

static char at(const sf_logbuf_t *b, uint64_t pos) { return b->mem[pos % b->cap]; }

size_t sf_logbuf_read(const sf_logbuf_t *b, uint64_t from, char *out, size_t cap, uint64_t *start)
{
    uint64_t oldest = sf_logbuf_oldest(b);
    if (from >= b->head || !b->cap) { *start = b->head; return 0; }
    if (from < oldest) {   /* fallen out: start after the first line break still held (the
                              byte before `oldest` is gone, so its line may be cut) */
        from = oldest;
        while (from < b->head && at(b, from) != '\n') from++;
        if (++from >= b->head) { *start = b->head; return 0; }
    }
    *start = from;
    size_t n = (size_t)(b->head - from);
    if (n > cap) n = cap;
    uint32_t i = (uint32_t)(from % b->cap), first = b->cap - i;
    if (first > n) first = (uint32_t)n;
    memcpy(out, b->mem + i, first);
    memcpy(out + first, b->mem, n - first);
    return n;
}

int sf_log_redact(char *line, size_t cap, const char *const *words, int n)
{
    const size_t rlen = sizeof(SF_LOG_REDACTED) - 1;
    int count = 0;
    if (!line || cap == 0) return 0;
    for (int w = 0; w < n; w++) {
        const char *word = words ? words[w] : NULL;
        size_t wlen = word ? strlen(word) : 0;
        if (wlen < 3 || strstr(SF_LOG_REDACTED, word)) continue;   /* (it would match its own blank) */
        char *p = line;
        while ((p = strstr(p, word)) != NULL) {
            size_t len = strlen(line), tail = len - (size_t)(p - line) - wlen;   /* after the word */
            size_t room = cap - 1 - (size_t)(p - line);                           /* from p to the end */
            size_t put = rlen < room ? rlen : room;
            size_t keep = room - put < tail ? room - put : tail;
            memmove(p + put, p + wlen, keep);
            memcpy(p, SF_LOG_REDACTED, put);
            p[put + keep] = 0;
            p += put;
            count++;
        }
    }
    return count;
}

char sf_log_level(const char *line, size_t n)
{
    size_t i = 0;
    if (n >= 2 && line[0] == '\033' && line[1] == '[') {   /* colour code: ESC [ ... m */
        for (i = 2; i < n && line[i] != 'm'; i++) {}
        i++;
    }
    if (i + 2 >= n || line[i + 1] != ' ' || line[i + 2] != '(') return 0;
    char c = line[i];
    return c == 'E' || c == 'W' || c == 'I' || c == 'D' || c == 'V' ? c : 0;
}
