/* ministr8.c — 公平对比 cold-code: 与 qemu-x86_64 ./straight 处理完全相同的 200 万条指令
 * 用法: ./ministr8 straight.bin   (objcopy -O binary --only-section=.text straight straight.bin)
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { I_ADD, I_OR, I_EXIT };
#define NOREG 0xFF
typedef struct { uint8_t op, dst, s1, s2; int64_t imm; int32_t tgt; } IROp;

static double now_ns(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec*1e9 + ts.tv_nsec;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n); fread(buf, 1, n, f); fclose(f);

    /* decode + lift: 只认 48 83 /0(add) /1(or) imm8, 4 字节一条; 遇其他字节停 */
    IROp *ir = malloc(sizeof(IROp) * (n/4 + 1));
    long insns = 0;
    double t0 = now_ns();
    long off = 0;
    while (off + 4 <= n) {
        uint8_t rex = buf[off], opc = buf[off+1], modrm = buf[off+2];
        if (rex != 0x48 || opc != 0x83 || (modrm >> 6) != 3 || (modrm>>3&7) > 1) break;
        uint8_t reg = modrm & 7;
        int64_t imm = (int8_t)buf[off+3];
        ir[insns++] = (IROp){ (modrm>>3&7)==0 ? I_ADD : I_OR, reg, reg, NOREG, imm, 0 };
        off += 4;
    }
    double t1 = now_ns();
    ir[insns] = (IROp){I_EXIT, NOREG, NOREG, NOREG, 0, 0};

    /* 解释执行一遍 (E=1, 与 qemu 执行一次翻译产物对等) */
    uint64_t v[16] = {0};
    double t2 = now_ns();
    for (long i = 0; i < insns; i++) {
        IROp *o = &ir[i];
        if (o->op == I_ADD) v[o->dst] += o->imm;
        else                v[o->dst] |= o->imm;
    }
    double t3 = now_ns();

    printf("decoded %ld insns (%ld bytes)\n", insns, off);
    printf("decode+lift: %6.1f ms   interpret: %6.1f ms   合计: %6.1f ms\n",
           (t1-t0)/1e6, (t3-t2)/1e6, (t3-t0)/1e6);
    printf("rax=%lu rbx=%lu rcx=%lu\n", v[0], v[3-3+0], v[1+0]); /* 0,3,1 寄存器 */
    printf("rax=%lu rbx=%lu rcx=%lu\n", v[0], v[3], v[1]);
    return 0;
}
