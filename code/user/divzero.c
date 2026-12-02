#include <stdio.h>
#include <ulib.h>

int zero;

__attribute__((optimize("O0")))
int main(void) {
    cprintf("value is %d.\n", 1 / zero);
    panic("FAIL: T.T\n");
}

