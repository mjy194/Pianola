#include <stdio.h>
#include <stdint.h>
#include <string.h>
#define main real_main
#include "minilift.c"
#undef main
int main(void){ return 0; }
