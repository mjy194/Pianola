#include <stdio.h>
#include "Zydis/Zydis.h"
int main(void) {
    printf("v4 sizeof(ZydisDecoder)              = %zu\n", sizeof(ZydisDecoder));
    printf("v4 sizeof(ZydisDecodedInstruction)   = %zu (operands moved out)\n", sizeof(ZydisDecodedInstruction));
    printf("v4 sizeof(ZydisDecodedOperand)       = %zu x max %d\n", sizeof(ZydisDecodedOperand), ZYDIS_MAX_OPERAND_COUNT);
    return 0;
}
