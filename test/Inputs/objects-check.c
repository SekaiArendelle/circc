#include <assert.h>

int object23(int seed, int step);

int main(void) {
  for (int seed = -12; seed <= 12; ++seed) {
    for (int step = -8; step <= 8; ++step) {
      int expected = 3 * seed + 2 * seed * step + step;
      assert(object23(seed, step) == expected);
    }
  }
  return 0;
}
