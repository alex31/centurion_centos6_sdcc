#include <stdint.h>
#include <stdio.h>

/* compile this code with
   run/cpu6-os6-sdcc --native-int48 examples/fibo.c -o ./build/out/examples/fibo.exf */

/* uint48_t is a supported type in CPL and is a bit backed by cpu6 ISA
 recursive impl of fibonacci, sdcc knows how to make tail call optimisation :
 recursive call dont use a frame stack when going deeper : don't cost more
 than le loop version
*/
uint48_t fibo(const uint48_t a, const uint48_t b, const uint8_t index)
{
  // terminaison of recursivity
  if (index == 0)
    return b;

  const uint48_t sum = a + b;
  printf("%w48u\n", sum);
  return fibo(b, sum, index - 1);
}

void main(void)
{
    fibo(0, 1, 40);
}
