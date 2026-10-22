/* Repeat the whole linear scan N times so the run is long enough for the CPU
   frequency to settle; perf then averages over a steady-state window. */
#include <pno/dec.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)sz);
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) return 2;
    fclose(f);
    int reps = argc > 2 ? atoi(argv[2]) : 1;
    long total = 0;
    pno_dec_t d; pno_ins_t ins;
    for (int r = 0; r < reps; r++) {
        if (!pno_dec_init(&d, buf, (size_t)sz, 0, PNO_DEC_MODE_64)) return 3;
        for (;;) {
            int rc = pno_dec_decode(&d, &ins);
            if (rc > 0) { total++; if (d.p >= d.end) break; continue; }
            const uint8_t *p = d.p + 1;
            if (p >= d.end) break;
            if (!pno_dec_init(&d, p, (size_t)(d.end - p), d.ip + 1, PNO_DEC_MODE_64)) break;
        }
    }
    printf("%ld\n", total / reps);
    return 0;
}
