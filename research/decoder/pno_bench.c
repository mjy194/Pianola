/*
 * pno_bench: component-level decode throughput for libpianola.
 *
 * Method matches research/decoder/zybench.c (single sweep, full decode with
 * operands) so numbers are comparable with the iced baseline in
 * RESEARCH-NOTES.md §2. Two modes:
 *
 *   stream:  one pno_dec_init, the decoder cursor walks the whole buffer
 *            (the intended usage; directly comparable with iced's stream)
 *   resync:  pno_dec_init per instruction against the remaining bytes and
 *            byte-wise resync on failure (what pno_cover does, so decode
 *            failures do not desync the sweep)
 *
 * Reports the best of N iterations to suppress scheduler noise.
 *
 * usage: pno_bench <raw-text-blob> [iterations]
 */
#include <pno/dec.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ns(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static long sweep_stream(const uint8_t *buf, size_t n) {
    pno_dec_t dec;
    const uint8_t *p = buf;
    long count = 0;

    if (!pno_dec_init(&dec, buf, n, 0, PNO_DEC_MODE_64))
        return 0;
    for (;;) {
        pno_ins_t ins;
        int rc = pno_dec_decode(&dec, &ins);

        if (rc > 0) {
            count++;
            if (dec.p >= dec.end)
                break;
            continue;
        }
        /* Unsupported byte: skip one and re-anchor the cursor (no desync). */
        p = dec.p + 1;
        if (p >= dec.end)
            break;
        if (!pno_dec_init(&dec, p, (size_t)(dec.end - p), dec.ip + 1, PNO_DEC_MODE_64))
            break;
    }
    return count;
}

static long sweep_resync(const uint8_t *buf, size_t n) {
    long count = 0;
    size_t off = 0;

    while (off + 16 < n) {
        pno_dec_t dec;
        pno_ins_t ins;
        int rc;

        if (!pno_dec_init(&dec, buf + off, n - off, (uint64_t)off, PNO_DEC_MODE_64))
            break;
        rc = pno_dec_decode(&dec, &ins);
        if (rc > 0) {
            off += (size_t)rc;
            count++;
        } else {
            off += 1;
        }
    }
    return count;
}

int main(int argc, char **argv) {
    const char *path;
    FILE *f;
    long n;
    uint8_t *buf;
    int iters = argc > 2 ? atoi(argv[2]) : 7;
    double best_ns;
    long count;

    if (argc < 2) {
        fprintf(stderr, "usage: %s <raw-text-blob> [iterations]\n", argv[0]);
        return 2;
    }
    path = argv[1];
    f = fopen(path, "rb");
    if (!f) {
        perror("open");
        return 2;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fprintf(stderr, "read failed\n");
        return 2;
    }
    fclose(f);

    /* warmup */
    (void)sweep_resync(buf, (size_t)n);
    (void)sweep_stream(buf, (size_t)n);

    count = sweep_stream(buf, (size_t)n);
    best_ns = 1e18;
    for (int i = 0; i < iters; i++) {
        double t0 = now_ns();
        long c = sweep_stream(buf, (size_t)n);
        double t1 = now_ns();

        if (c != count)
            count = c;
        if ((t1 - t0) < best_ns)
            best_ns = t1 - t0;
    }
    printf("pno stream (cursor)       %10ld insn  %8.1f Minsn/s  %7.2f ns/insn\n",
        count, (double)count / (best_ns / 1e9) / 1e6, best_ns / (double)count);

    count = sweep_resync(buf, (size_t)n);
    best_ns = 1e18;
    for (int i = 0; i < iters; i++) {
        double t0 = now_ns();
        long c = sweep_resync(buf, (size_t)n);
        double t1 = now_ns();

        if (c != count)
            count = c;
        if ((t1 - t0) < best_ns)
            best_ns = t1 - t0;
    }
    printf("pno resync (per-insn init) %9ld insn  %8.1f Minsn/s  %7.2f ns/insn\n",
        count, (double)count / (best_ns / 1e9) / 1e6, best_ns / (double)count);
    printf("buffer = %.1f MB, best of %d iterations\n", (double)n / 1048576.0, iters);
    free(buf);
    return 0;
}
