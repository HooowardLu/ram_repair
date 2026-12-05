#include <stdio.h>
#include <sys/mman.h>

int main() {
    size_t u = 0x1000UL;
    size_t len = 3 * u;
    void *ptr = mmap(NULL, len, 
                    PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS,
                    -1 , 0);
    printf("0x%llx 0x%llx 0x%llx\n", (char*)ptr, (char*)ptr + u, (char*)ptr + 2 * u);
    getchar();
    munmap((char*)ptr + u, u);
    printf("munmap\n");
    while(1) {};

    return 0;
}