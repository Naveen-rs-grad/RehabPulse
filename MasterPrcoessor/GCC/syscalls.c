/* GCC-only runtime hooks. IAR uses its existing DLIB runtime instead. */
#include <stddef.h>
#include <errno.h>
extern char __HeapBase, __HeapLimit;
void *_sbrk(ptrdiff_t increment) {
    static char *current;
    if (!current) current=&__HeapBase;
    if (increment<0 || increment>(&__HeapLimit-current)) {
        errno=ENOMEM; return (void *)-1;
    }
    char *previous=current; current+=increment; return previous;
}
void _init(void) {}
void _fini(void) {}
