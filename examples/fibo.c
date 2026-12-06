#include <stdint.h>
#include <stdio.h>

/* Compile with:
   run/cpu6-os6-sdcc --printf-int64 examples/fibo.c -o ./build/out/examples/fibo.exf */

/* recursive impl of fibonacci : tail call optimisation save the stack */
uint64_t fibo(const uint64_t a, const uint64_t b, const uint8_t index)
{
  printf("%llu\n", a);
  return index == 0 ? a : fibo(b, a + b, index - 1);
}

void main(void)
{
  fibo(0, 1, 93);
}
