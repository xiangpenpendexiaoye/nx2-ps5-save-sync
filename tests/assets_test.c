/* Checks that the embedded PS5 / Switch 2 artwork decodes on the host, so a
 * broken assets_data.c is caught before flashing the console. */
#include <stdio.h>

#include "assets.h"

int main(void)
{
    assets_init();

    const Image *ps5 = assets_ps5();
    const Image *ns2 = assets_ns2();
    printf("ps5 badge: %d x %d\n", ps5 ? ps5->width : 0, ps5 ? ps5->height : 0);
    printf("ns2 badge: %d x %d\n", ns2 ? ns2->width : 0, ns2 ? ns2->height : 0);

    if (!ps5 || !ns2) {
        printf("FAILED: an embedded badge did not decode\n");
        return 1;
    }
    printf("OK\n");
    return 0;
}
