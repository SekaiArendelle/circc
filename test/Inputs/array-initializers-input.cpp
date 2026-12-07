// Header-free ordinary C++23 array initializer coverage. Every helper receives
// a live scalar-element pointer. Source pointer arithmetic stays within live
// arrays and their one-past endpoints. The extern C linkage yields plain CIR
// symbols; the separate harness uses the selected generated-output linkage.
extern "C" {
void ainit_probe_i32(int *base, int count, int alignment);
void ainit_check_bool16(bool *base);
void ainit_check_f32(float *base);
void ainit_check_f64(double *base);
void ainit_check_dynamic(int *base, int firstTag, int explicitCount, int seed);
int ainit_next(int tag, int seed);

int ainit_global_mut[4] = {1, 2, 3, 4};
extern const int ainit_global_const[4] = {9, -8};
int ainit_global_natural[2] = {-3, 6};
int ainit_global_empty[4] = {};
bool ainit_global_bool[16] = {true, false, true, true};
float ainit_global_f32[4] = {-0.0f, 1.5f};
double ainit_global_f64[2] = {-0.0};
extern const long long ainit_global_i64[2] = {(-9223372036854775807LL - 1LL),
                                              17};
unsigned long long ainit_global_u64[2] = {9223372036854775808ULL,
                                          18446744073709551615ULL};
signed char ainit_global_i8[3] = {-128, 0, 127};
unsigned char ainit_global_u8[3] = {0, 128, 255};
short ainit_global_i16[3] = {-32768, 0, 32767};
unsigned short ainit_global_u16[3] = {0, 32768, 65535};
unsigned int ainit_global_u32[3] = {0, 2147483648U, 4294967295U};
int ainit_global_i32_limits[3] = {(-2147483647 - 1), 0, 2147483647};
float ainit_global_f32_precision[4] = {0.1f, 0.10000001f, -0.1f};
double ainit_global_f64_precision[4] = {0.1, 0.10000000000000002, -0.1};
}

// Keep this function straight-line. ainit_unrelated below independently forces
// declarations-at-top for the entire emitted module. Alignment must survive it.
extern "C" int ainit_full(int delta) {
  int cells[4] = {1, 2, 3, 4};
  ainit_probe_i32(cells, 4, 16);
  cells[1] += delta;
  return cells[0] + 10 * cells[1] + 100 * cells[2] + 1000 * cells[3];
}

extern "C" int ainit_partial(int delta) {
  int cells[4] = {1, 2};
  ainit_probe_i32(cells, 4, 16);
  cells[2] += delta;
  return cells[0] + 10 * cells[1] + 100 * cells[2] + 1000 * cells[3];
}

extern "C" int ainit_empty(int delta) {
  int cells[4] = {};
  ainit_probe_i32(cells, 4, 16);
  cells[3] = delta;
  return cells[0] + 10 * cells[1] + 100 * cells[2] + 1000 * cells[3];
}

extern "C" int ainit_natural(int delta) {
  int cells[2] = {7, 9};
  ainit_probe_i32(cells, 2, 4);
  cells[0] += delta;
  return cells[0] + 10 * cells[1];
}

extern "C" int ainit_stride5(int delta) {
  int cells[5] = {5, 4, 3, 2, 1};
  ainit_probe_i32(cells, 5, 16);
  cells[4] += delta;
  // sizeof the native array is 20 even if a storage wrapper occupies 32 bytes.
  return int(sizeof(cells)) + cells[0] + 10 * cells[1] + 100 * cells[2] +
         1000 * cells[3] + 10000 * cells[4];
}

extern "C" int ainit_bool16() {
  bool cells[16] = {true, false, true, true};
  ainit_check_bool16(cells);
  cells[1] = true;
  cells[15] = true;
  return int(cells[0]) + 2 * int(cells[1]) + 4 * int(cells[2]) +
         8 * int(cells[3]) + 16 * int(cells[4]) + 32 * int(cells[14]) +
         64 * int(cells[15]);
}

extern "C" int ainit_float4() {
  float cells[4] = {-0.0f, 1.5f};
  ainit_check_f32(cells);
  cells[2] = 2.0f;
  return int(cells[1] * 2.0f) + int(cells[2]) + int(cells[3]);
}

extern "C" int ainit_double2() {
  double cells[2] = {-0.0};
  ainit_check_f64(cells);
  cells[1] = 2.5;
  return int(cells[1] * 2.0);
}

extern "C" int ainit_tokens() {
  long long signedCells[2] = {(-9223372036854775807LL - 1LL), 17};
  unsigned long long unsignedCells[2] = {9223372036854775808ULL,
                                         18446744073709551615ULL};
  return int(signedCells[0] == (-9223372036854775807LL - 1LL)) +
         int(signedCells[1] == 17) +
         int(unsignedCells[0] == 9223372036854775808ULL) +
         int(unsignedCells[1] == 18446744073709551615ULL);
}

extern "C" int ainit_globals(int delta) {
  const int *readOnly = ainit_global_const;
  ainit_global_mut[1] += delta;
  return ainit_global_mut[0] + ainit_global_mut[1] + ainit_global_mut[2] +
         ainit_global_mut[3] + readOnly[0] + readOnly[1] + readOnly[2] +
         readOnly[3] + ainit_global_natural[0] + ainit_global_natural[1];
}

extern "C" int ainit_long_suffix() {
  // 256 implicit zeros, not 256 explicit source or output entries.
  int cells[257] = {7};
  ainit_probe_i32(cells, 257, 16);
  int total = 0;
  for (int index = 0; index < 257; ++index)
    total += cells[index];
  cells[256] = 9;
  return total * 10 + cells[128] + cells[256];
}

extern "C" int ainit_dynamic(int seed) {
  int fullBrace[4] = {ainit_next(1, seed), ainit_next(2, seed),
                      ainit_next(3, seed), ainit_next(4, seed)};
  int partialBrace[4] = {ainit_next(5, seed), ainit_next(6, seed)};
  int fullParen[4](ainit_next(7, seed), ainit_next(8, seed),
                   ainit_next(9, seed), ainit_next(10, seed));
  int partialParen[4](ainit_next(11, seed), ainit_next(12, seed));
  ainit_check_dynamic(fullBrace, 1, 4, seed);
  ainit_check_dynamic(partialBrace, 5, 2, seed);
  ainit_check_dynamic(fullParen, 7, 4, seed);
  ainit_check_dynamic(partialParen, 11, 2, seed);
  return fullBrace[0] + fullBrace[1] + fullBrace[2] + fullBrace[3] +
         partialBrace[0] + partialBrace[1] + partialBrace[2] + partialBrace[3] +
         fullParen[0] + fullParen[1] + fullParen[2] + fullParen[3] +
         partialParen[0] + partialParen[1] + partialParen[2] + partialParen[3];
}

extern "C" int ainit_repeat(int count) {
  int total = 0;
  for (int round = 0; round < count; ++round) {
    int cells[4] = {1, 2};
    ainit_probe_i32(cells, 4, 16);
    total += cells[0] + cells[1] + cells[2] + cells[3];
    cells[0] = 99;
    cells[2] = 77;
  }
  return total;
}

// This unrelated branch creates multiple blocks after CIR preparation; its
// presence must not detach any alignment prefix in ainit_full.
extern "C" int ainit_unrelated(int selector) {
  if (selector > 0)
    return 11;
  return 22;
}
