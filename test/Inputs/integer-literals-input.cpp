extern "C" {
long long literal_signed_min_global = (-9223372036854775807LL - 1LL);
unsigned long long literal_unsigned_high_global = 1ULL << 63;
unsigned long long literal_unsigned_max_global = ~0ULL;
long long literal_signed_near_min_global = -9223372036854775807LL;
unsigned long long literal_unsigned_below_high_global = (1ULL << 63) - 1ULL;
}

extern "C" long long literal_signed_min(void) {
  constexpr long long value = (-9223372036854775807LL - 1LL);
  return value;
}

extern "C" unsigned long long literal_unsigned_high(void) {
  constexpr unsigned long long value = 1ULL << 63;
  return value;
}

extern "C" unsigned long long literal_unsigned_max(void) {
  constexpr unsigned long long value = ~0ULL;
  return value;
}

extern "C" long long literal_signed_near_min(void) {
  constexpr long long value = -9223372036854775807LL;
  return value;
}

extern "C" unsigned long long literal_unsigned_below_high(void) {
  constexpr unsigned long long value = (1ULL << 63) - 1ULL;
  return value;
}
