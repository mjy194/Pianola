/*
 * Differential coverage probe.
 *
 * Inputs:
 *   argv[1] binary file
 *   argv[2] iced dump file: "<offset> <len> <mnemonic>" lines
 *
 * For every iced instruction boundary, ask pianola to decode the same bytes
 * in 64-bit mode and compare the length. Counts:
 *   match        pianola decoded and agreed on length
 *   unsupported  pianola declined (PNO_DEC_UNSUPPORTED)
 *   invalid      pianola rejected as invalid
 *   mismatch     pianola decoded but disagreed on length (stream desync!)
 */
#include <pno/dec.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    FILE *f, *d;
    uint8_t *buf;
    long sz;
    unsigned long total = 0, match = 0, unsupported = 0, invalid = 0, other = 0, mismatch = 0;
    unsigned long bytes_total = 0, bytes_match = 0;
    unsigned long off, ilen, base = 0;
    char mnem[64];
    int dump_unsupported = 0;

    if (argc != 3 && argc != 4 && argc != 5) {
        fprintf(stderr, "usage: %s <binary> <iced-dump> [base-offset] [--unsupported]\n", argv[0]);
        return 2;
    }
    if (argc >= 4)
        base = strtoul(argv[3], NULL, 0);
    if (argc == 5 && strcmp(argv[4], "--unsupported") == 0)
        dump_unsupported = 1;

    f = fopen(argv[1], "rb");
    if (!f) {
        perror("open binary");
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

    d = fopen(argv[2], "r");
    if (!d) {
        perror("open dump");
        return 2;
    }

    while (fscanf(d, "%lu %lu %63s", &off, &ilen, mnem) == 3) {
        pno_dec_t dec;
        pno_ins_t ins;
        int rc;

        if ((long)(base + off) + (long)ilen > sz)
            break;

        total++;
        bytes_total += ilen;

        if (!pno_dec_init(&dec, buf + base + off, (size_t)(sz - (long)(base + off)), base + off, PNO_DEC_MODE_64)) {
            other++;
            continue;
        }
        rc = pno_dec_decode(&dec, &ins);
        if (rc > 0) {
            if ((unsigned long)rc == ilen) {
                match++;
                bytes_match += ilen;
            } else {
                mismatch++;
            }
        } else if (rc == PNO_DEC_UNSUPPORTED) {
            unsupported++;
            if (dump_unsupported)
                printf("U %s\n", mnem);
        } else if (rc == PNO_DEC_INVALID) {
            invalid++;
        } else {
            other++;
        }
    }
    fclose(d);
    free(buf);

    printf("instructions      : %lu\n", total);
    printf("  match           : %lu (%.2f%%)\n", match, 100.0 * (double)match / (double)total);
    printf("  unsupported     : %lu (%.2f%%)\n", unsupported, 100.0 * (double)unsupported / (double)total);
    printf("  invalid         : %lu (%.2f%%)\n", invalid, 100.0 * (double)invalid / (double)total);
    printf("  other error     : %lu\n", other);
    printf("  LENGTH MISMATCH : %lu\n", mismatch);
    printf("byte coverage     : %lu/%lu (%.2f%%)\n",
        bytes_match, bytes_total, 100.0 * (double)bytes_match / (double)bytes_total);
    return mismatch != 0 ? 1 : 0;
}
