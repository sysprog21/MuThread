/* muprint formatting: flags, field width and length modifiers. Each line
 * must match what printf produces for the same format.
 */

#include "common.h"

int main(void)
{
    muprint("[%d] [%5d] [%-5d|] [%05d] [%03lu] [%ld]\n", -42, 42, 42, -42,
            (unsigned long) 7, -1234567890123L);
    muprint("[%x] [%08x] [%llu] [%s] [%6s] [%-6s|] [%c] [%%]\n", 255u, 255u,
            18446744073709551615ULL, "abc", "abc", "abc", 'z');
    return 0;
}
