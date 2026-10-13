#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "Zydis/Zydis.h"

static double now_ns(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + ts.tv_nsec;
}

/* one decode step: full (with operands) or minimal (instruction only) */
static ZyanStatus step(const ZydisDecoder *dec, int minimal, const unsigned char *p, size_t len,
                       ZydisDecodedInstruction *ins, ZydisDecodedOperand *ops) {
    if (minimal) return ZydisDecoderDecodeInstruction(dec, NULL, p, len, ins);
    return ZydisDecoderDecodeFull(dec, p, len, ins, ops);
}

static void run(const char *label, int minimal, const unsigned char *buf, size_t n) {
    ZydisDecoder dec;
    if (ZydisDecoderInit(&dec, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64) != ZYAN_STATUS_SUCCESS) { printf("init fail\n"); return; }
    if (minimal) ZydisDecoderEnableMode(&dec, ZYDIS_DECODER_MODE_MINIMAL, ZYAN_TRUE);

    ZydisDecodedInstruction ins;
    ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];

    /* warmup */
    for (long i = 0; i < 100000 && i < n; ) {
        if (step(&dec, minimal, buf + i, n - i > 256 ? 256 : n - i, &ins, ops) != ZYAN_STATUS_SUCCESS) break;
        i += ins.length;
    }

    double t0 = now_ns();
    long count = 0, off = 0;
    while (off < n - 16) {
        if (step(&dec, minimal, buf + off, n - off, &ins, ops) != ZYAN_STATUS_SUCCESS) break;
        off += ins.length;
        count++;
    }
    double t1 = now_ns();

    printf("%-28s %10ld insn  %8.1f Minsn/s  %7.2f ns/insn\n", label, count,
           (double)count / ((t1 - t0) / 1e9) / 1e6, (t1 - t0) / count);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "text.bin";
    FILE *f = fopen(path, "rb"); if (!f) { perror(path); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc(n); fread(buf, 1, n, f); fclose(f);

    run("Zydis full decode", 0, buf, n);
    run("Zydis MINIMAL (no operands)", 1, buf, n);

    /* synthetic tight stream of short instructions */
    static const unsigned char pat[] = {0x48,0x8b,0xc0, 0x01,0xc0, 0xff,0xc1, 0x90, 0x48,0x29,0xfb};
    size_t sn = 64 * 1024 * 1024; /* ~29M instructions */
    unsigned char *sbuf = malloc(sn);
    for (size_t i = 0; i < sn; i++) sbuf[i] = pat[i % sizeof(pat)];
    run("Zydis synth short-insn", 0, sbuf, sn);

    free(buf); free(sbuf);
    return 0;
}
