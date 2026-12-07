extern "C" unsigned mix23(unsigned x, unsigned y) {
  return ((x + 3u) * y) ^ (x >> 1);
}
extern "C" double scale23(int n, float factor) {
  return static_cast<double>(n) * static_cast<double>(factor);
}
extern "C" int sum23(int n) {
  int sum = 0;
  for (int i = 0; i < n; ++i) {
    if (i == 2)
      continue;
    sum += i;
    if (sum > 20)
      break;
  }
  return sum;
}
constexpr int foldedBase = 6 * 7;
extern "C" int folded23(int x) {
  constexpr int offset = foldedBase + 3;
  if constexpr (sizeof(int) == 4)
    return x + offset;
  else
    return x - 100;
}

extern "C" int runtime23(int x) {
  if consteval {
    return 100;
  } else {
    return x + 1;
  }
}
