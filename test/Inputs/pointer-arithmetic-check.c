#include <stddef.h>
#include <stdint.h>

int32_t *pointer_stride_i32(int32_t *, int64_t);
uint16_t *pointer_stride_u16(uint16_t *, int64_t);
int32_t **pointer_stride_pointer(int32_t **, int64_t);
int64_t pointer_difference_i32(int32_t *, int32_t *);
int64_t pointer_difference_u16(uint16_t *, uint16_t *);
int64_t pointer_difference_pointer(int32_t **, int32_t **);
int32_t pointer_unused_stride(int32_t *, int64_t, int32_t);
int64_t pointer_unused_difference(int32_t *, int32_t *, int64_t);
int32_t *pointer_round_trip(int32_t *, uint64_t, uint64_t);
int32_t *pointer_stride_block(int32_t *, int64_t);
int32_t *pointer_null(void);

int main(void) {
  int32_t values[4] = {10, 20, 30, 40};
  uint16_t shorts[3] = {1, 2, 3};
  int32_t *pointers[3] = {&values[0], &values[1], &values[2]};
  uintptr_t base = (uintptr_t)&values[0];
  uintptr_t shortBase = (uintptr_t)&shorts[0];
  uintptr_t pointerBase = (uintptr_t)&pointers[0];

  // Compare flat addresses as integers; never dereference an arithmetic result.
  if ((uintptr_t)pointer_stride_i32(&values[1], -1) != base ||
      (uintptr_t)pointer_stride_i32(&values[0], 4) != base + sizeof(values) ||
      (uintptr_t)pointer_stride_u16(&shorts[0], 2) !=
          shortBase + 2 * sizeof(uint16_t) ||
      (uintptr_t)pointer_stride_pointer(&pointers[0], 1) !=
          pointerBase + sizeof(int32_t *))
    return 1;

  // The pointer difference result is signed, including when lhs is lower.
  if (pointer_difference_i32(&values[3], &values[1]) != 2 ||
      pointer_difference_i32(&values[0], &values[3]) != -3 ||
      pointer_difference_u16(&shorts[2], &shorts[0]) != 2 ||
      pointer_difference_pointer(&pointers[2], &pointers[0]) != 2)
    return 2;

  // These computations intentionally form out-of-bounds or inexact addresses.
  // Their results are discarded and must not trigger C/C++ pointer arithmetic
  // UB.
  if (pointer_unused_stride(&values[0], INT64_MAX, 73) != 73 ||
      pointer_unused_difference((int32_t *)(base + 1), &values[0], 91) != 91)
    return 3;

  // Make the first stride wrap the integer address to zero, then restore it.
  // The intermediate pointer is never compared, dereferenced, or otherwise
  // used.
  uint64_t wrapCount = (UINT64_C(0) - (uint64_t)base) / sizeof(int32_t);
  uint64_t restoreCount = (uint64_t)base / sizeof(int32_t);
  if ((uintptr_t)pointer_round_trip(&values[0], wrapCount, restoreCount) !=
          base ||
      (uintptr_t)pointer_stride_block(&values[2], -2) != base ||
      pointer_null() != NULL)
    return 4;

  return 0;
}
