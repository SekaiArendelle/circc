#include <stdbool.h>
#include <stdint.h>

uint32_t call_internal_forward(uint32_t);
bool call_internal_even(uint32_t);
bool call_internal_odd(uint32_t);

static uint32_t externalCalls;

uint32_t external_step(uint32_t value) {
  ++externalCalls;
  return value + 7u;
}

// These have the same names as the generated TU's static definitions. Their
// distinct results and the two-TU link catch accidental external linkage.
uint32_t internal_step(uint32_t value) { return value + 1000u; }
bool internal_even(uint32_t value) {
  (void)value;
  return false;
}
bool internal_odd(uint32_t value) {
  (void)value;
  return true;
}

int main() {
  if (call_internal_forward(0) != 7u || call_internal_forward(35) != 42u ||
      call_internal_forward(UINT32_MAX) != 6u || externalCalls != 3u)
    return 1;

  for (uint32_t value = 0; value != 32; ++value)
    if (call_internal_even(value) != (value % 2u == 0u) ||
        call_internal_odd(value) != (value % 2u != 0u))
      return 2;

  if (internal_step(42) != 1042u || internal_even(0) || !internal_odd(0))
    return 3;

  return externalCalls == 3u ? 0 : 4;
}
