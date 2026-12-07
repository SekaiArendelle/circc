#include <cmath>
#include <stdint.h>

int32_t folded_nested(bool);
bool folded_boolean();
uint64_t folded_unsigned();
float folded_float();
double folded_negative_zero();
int32_t *folded_null();
void folded_unused();
int32_t folded_blocks();
int32_t unfolded_local();

namespace {

int observations = 0;
bool badObservation = false;

} // namespace

void folded_observe(int32_t value) {
  ++observations;
  if (value != 45)
    badObservation = true;
}

int main() {
  if (folded_nested(true) != 45 || observations != 2 || badObservation)
    return 1;
  if (folded_nested(false) != 45 || observations != 4 || badObservation)
    return 2;
  if (!folded_boolean() || folded_unsigned() != UINT64_C(4294967296) ||
      folded_float() != 2.5f)
    return 3;

  double negativeZero = folded_negative_zero();
  if (negativeZero != 0.0 || !std::signbit(negativeZero))
    return 4;
  if (folded_null() != nullptr || folded_blocks() != -9 ||
      unfolded_local() != 45)
    return 5;
  folded_unused();
  return 0;
}
