#include <stdint.h>
#include <stdio.h>

static const char *volatile values_format = "64 VALUES %llu %w64d %w64d %lld %%\n";

int main(void)
{
    const uint64_t largest_unsigned = 18446744073709551615ULL;
    const int64_t smallest_signed = -9223372036854775807LL - 1LL;
    const int64_t largest_signed = 9223372036854775807LL;
    int count = printf("64 LIMITS %u %w64u %lld %lu %s\n",
                       7U, largest_unsigned, smallest_signed, 4294967295UL, "END");
    if (count != sizeof("64 LIMITS 7 18446744073709551615 -9223372036854775808 4294967295 END\n") - 1)
        return 1;
    count = printf(values_format, (uint64_t)0, (int64_t)0, (int64_t)-1, largest_signed);
    if (count != sizeof("64 VALUES 0 0 -1 9223372036854775807 %\n") - 1)
        return 2;
#ifdef CPU6_NATIVE_INT48
    count = printf("64+48 %w48u %w64d %w48d %llu\n",
                   (uint48_t)281474976710655ULL, (int64_t)-9223372036854775807LL,
                   (int48_t)-140737488355327LL, largest_unsigned);
    if (count != sizeof("64+48 281474976710655 -9223372036854775807 -140737488355327 18446744073709551615\n") - 1)
        return 3;
#endif
    count = printf("64 LITERAL %w64x %w6 %w64");
    if (count != sizeof("64 LITERAL %w64x %w6 %w64") - 1)
        return 4;
    puts("\nPASS printf64");
    return 0;
}
