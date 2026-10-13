/*
 * pnocheck: linear-sweep decode a raw code dump with libpianola (proj M2).
 *
 * usage: pnocheck <file>
 * stdout: "<offset> <len>" per successfully decoded instruction
 * stderr: stats
 */
#include <pno/dec.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    FILE *f;
    uint8_t *buf;
    long sz;
    size_t off = 0, ok = 0, okbytes = 0, fail = 0;
    pno_dec_t dec;
    pno_ins_t ins;

    if (argc != 2) {
        fprintf(stderr, "usage: %s <file>\n", argv[0]);
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f) {
        perror("open");
        return 2;
    }
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)sz);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        fprintf(stderr, "read failed\n");
        return 2;
    }
    fclose(f);

    while ((long)off < sz) {
        int rc;

        pno_dec_init(&dec, buf + off, (size_t)sz - off, 0, PNO_DEC_MODE_64);
        rc = pno_dec_decode(&dec, &ins);
        if (rc > 0) {
            printf("%zu %d\n", off, rc);
            ok++;
            okbytes += (size_t)rc;
            off += (size_t)rc;
        } else {
            fail++;
            off += 1; /* byte-wise resync */
        }
    }

    fprintf(stderr,
            "pno: total=%ld ok=%zu ok_bytes=%zu fail_attemps=%zu coverage=%.2f%%\n",
            sz, ok, okbytes, fail, 100.0 * (double)okbytes / (double)sz);
    free(buf);
    return 0;
}
