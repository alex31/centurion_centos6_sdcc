#include <stdint.h>
#include <stdio.h>

int main(void)
{
    const uint48_t largest_unsigned = (uint48_t)281474976710655ULL;
    const int48_t smallest_signed = (int48_t)(-140737488355327LL - 1);
    const int48_t largest_signed = (int48_t)140737488355327LL;
    int count = printf("48 LIMITS %u %w48u %w48d %lu %s\n",
                       7U, largest_unsigned, smallest_signed, 4294967295UL, "END");
    if (count != sizeof("48 LIMITS 7 281474976710655 -140737488355328 4294967295 END\n") - 1)
        return 1;
    count = printf("48 VALUES %w48u %w48d %w48d %w48d %%\n",
                   (uint48_t)0, (int48_t)0, (int48_t)-1, largest_signed);
    if (count != sizeof("48 VALUES 0 0 -1 140737488355327 %\n") - 1)
        return 2;
    count = printf("48 LITERAL %w48x %w4 %w48");
    if (count != sizeof("48 LITERAL %w48x %w4 %w48") - 1)
        return 3;
    puts("\nPASS printf48");
    return 0;
}
