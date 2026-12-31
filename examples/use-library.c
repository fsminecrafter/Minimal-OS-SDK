/* Uses the library in examples/example-slib (see math.slib.c there). */
#include "example-slib/math.slib.h"
#include "stdio.h"

int main(void) {
    if (!MOS_SLIB_READY(example-slib)) {
        printf("%s\n", mos_slib_error());
        return 1;
    }
    printf("2 + 3 = %lu\n", (unsigned long)math_slib_add(2, 3));
    math_slib_increment_counter();
    printf("the counter is %lu\n", (unsigned long)math_slib_increment_counter());
    return 0;
}
