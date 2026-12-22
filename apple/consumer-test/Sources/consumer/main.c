#include <smoke.h>

#include <stdio.h>

int main(void) {
    int failed = yaxiConsumerSmoke();
    if (failed != 0) {
        fprintf(stderr, "smoke check %d failed\n", failed);
    }
    return failed;
}
