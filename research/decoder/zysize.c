#include <stdio.h>
#include "Zydis/Zydis.h"
int main(void) {
    printf("sizeof(ZydisDecodedInstruction) = %zu bytes\n", sizeof(ZydisDecodedInstruction));
    printf("sizeof(ZydisDecodedOperand)     = %zu bytes\n", sizeof(ZydisDecodedOperand));
    printf("full output (ins + %d operands) = %zu bytes\n",
           ZYDIS_MAX_OPERAND_COUNT,
           sizeof(ZydisDecodedInstruction) + ZYDIS_MAX_OPERAND_COUNT * sizeof(ZydisDecodedOperand));
    return 0;
}
