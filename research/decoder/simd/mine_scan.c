/*
 * mine_scan.c - pno decode-failure scanner used by mine.py.
 *
 * Usage:
 *   mine_scan <bin>                  linear scan: decode from offset 0; on
 *                                    failure resync to failure_offset + 1.
 *   mine_scan <bin> <iced-dump>      boundary scan: decode once per iced
 *                                    boundary line "<offset> <len> <mnem>".
 *
 * stdout: one "<offset> <rc>" line per failure, then
 *         "SUMMARY total=<n> ok=<n> fail=<n>".
 * rc follows pno_dec_error_t (0, -2, -3, -4, -5).
 */
#include <pno/dec.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t *load(const char *path, long *sz) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    if (fseek(f, 0, SEEK_END) != 0) exit(1);
    *sz = ftell(f);
    if (*sz < 0) exit(1);
    rewind(f);
    uint8_t *buf = malloc((size_t)*sz + 1);
    if (!buf) exit(1);
    if (fread(buf, 1, (size_t)*sz, f) != (size_t)*sz) exit(1);
    fclose(f);
    return buf;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <bin> [iced-boundary-dump]\n", argv[0]);
        return 2;
    }
    long sz;
    uint8_t *buf = load(argv[1], &sz);
    long total = 0, ok = 0, fail = 0;
    pno_dec_t d;
    pno_ins_t ins;

    if (argc >= 3) {
        FILE *df = fopen(argv[2], "r");
        if (!df) { perror(argv[2]); return 1; }
        unsigned long off, ilen;
        char mnem[128];
        while (fscanf(df, "%lu %lu %127s", &off, &ilen, mnem) == 3) {
            if (ilen == 0 || off + ilen > (unsigned long)sz) continue;
            total++;
            if (!pno_dec_init(&d, buf + off, (size_t)ilen, off, PNO_DEC_MODE_64)) {
                fail++;
                printf("%lu %d\n", off, PNO_DEC_ERROR);
                continue;
            }
            int rc = pno_dec_decode(&d, &ins);
            if (rc > 0) { ok++; continue; }
            fail++;
            printf("%lu %d\n", off, rc);
        }
        fclose(df);
    } else {
        if (!pno_dec_init(&d, buf, (size_t)sz, 0, PNO_DEC_MODE_64)) return 1;
        for (;;) {
            int rc = pno_dec_decode(&d, &ins);
            if (rc > 0) {
                ok++; total++;
                if (d.p >= d.end) break;
                continue;
            }
            if (rc == PNO_DEC_END) break;
            fail++; total++;
            printf("%lu %d\n", (unsigned long)(d.p - buf), rc);
            /* Same resync policy as /tmp/cov.c: restart at d.p + 1. */
            const uint8_t *p = d.p + 1;
            if (p >= d.end) break;
            if (!pno_dec_init(&d, p, (size_t)(d.end - p),
                              (uint64_t)(p - buf), PNO_DEC_MODE_64)) break;
        }
    }
    printf("SUMMARY total=%ld ok=%ld fail=%ld\n", total, ok, fail);
    return 0;
}
