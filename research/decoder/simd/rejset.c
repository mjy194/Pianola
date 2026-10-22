/* Print the offset of every boundary pno rejects, one per line. */
#include <pno/dec.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)sz);
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) return 2;
    fclose(f);
    FILE *d = fopen(argv[2], "r");
    unsigned long off, ilen; char mnem[64];
    pno_dec_t dec; pno_ins_t ins;
    while (fscanf(d, "%lu %lu %63s", &off, &ilen, mnem) == 3) {
        if (off + ilen > (unsigned long)sz || ilen == 0) continue;
        if (!pno_dec_init(&dec, buf + off, (size_t)ilen, off, PNO_DEC_MODE_64)) continue;
        if (pno_dec_decode(&dec, &ins) <= 0) printf("%lu\n", off);
    }
    return 0;
}
