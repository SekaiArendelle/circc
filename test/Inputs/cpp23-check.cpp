#include <initializer_list>
#include <stdint.h>

uint32_t mix23(uint32_t, uint32_t);
double scale23(int32_t, float);
int32_t sum23(int32_t);
int32_t runtime23(int32_t);
int32_t folded23(int32_t);

static int32_t referenceSum(int32_t n) {
  int32_t sum = 0;
  for (int32_t i = 0; i < n; ++i) {
    if (i == 2)
      continue;
    sum += i;
    if (sum > 20)
      break;
  }
  return sum;
}

int main() {
  for (uint32_t x : {0U, 5U, UINT32_MAX})
    for (uint32_t y : {0U, 7U, UINT32_MAX})
      if (mix23(x, y) != (((x + 3U) * y) ^ (x >> 1)))
        return 1;
  if (scale23(-7, 1.5f) != -10.5)
    return 2;
  for (int32_t n = -1; n != 12; ++n)
    if (sum23(n) != referenceSum(n) || runtime23(n) != n + 1 ||
        folded23(n) != n + 45)
      return 3;
  return 0;
}
