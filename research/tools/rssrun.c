#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/resource.h>

int main(int argc, char **argv) {
    (void)argc;
    pid_t p = fork();
    if (p == 0) { execv(argv[1], &argv[1]); _exit(127); }
    int st; struct rusage ru;
    wait4(p, &st, 0, &ru);
    fprintf(stderr, "%s: peak RSS %ld KB\n", argv[1], ru.ru_maxrss);
    return 0;
}
