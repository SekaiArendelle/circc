#include <stdint.h>

int32_t metadata_identity(int32_t);
int32_t metadata_call(int32_t);
int32_t aligned_update(int32_t *, int32_t);

int32_t metadata_callee(int32_t value) { return value; }

int main() {
  alignas(16) int32_t value = 17;
  return metadata_identity(-9) == -9 && metadata_call(42) == 42 &&
                 aligned_update(&value, -25) == 17 && value == -25
             ? 0
             : 1;
}
