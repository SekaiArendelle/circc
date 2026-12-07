// Exported functions mirror switch.cir; flat CFG coverage is CIR-only.
extern "C" int switch_select_once(int *count, int selector);
extern "C" void switch_accumulate(int *result, int delta);

extern "C" int switch_no_default(int selector) {
  int result = 10;
  switch (selector) {
  case -3:
    result = 13;
    break;
  case 1:
  case 2:
    result = 20;
    break;
  case 4:
    switch_accumulate(&result, 4);
  }
  return result;
}

extern "C" int switch_default_first(int selector) {
  int result = 0;
  switch (selector) {
  default:
    switch_accumulate(&result, 3);
    [[fallthrough]];
  case 1:
    switch_accumulate(&result, 7);
    break;
  case 2:
    return 22;
  }
  return result;
}

extern "C" int switch_default_middle(int selector, int stop) {
  int result = 1;
  switch (selector) {
  case 0:
    switch_accumulate(&result, 2);
    if (stop)
      break;
    [[fallthrough]];
  default:
    switch_accumulate(&result, 4);
    [[fallthrough]];
  case 2:
    switch_accumulate(&result, 8);
    break;
  case 3:
    return 33;
  }
  return result;
}

extern "C" int switch_once(int *count, int selector) {
  switch (switch_select_once(count, selector)) {
  case -1:
    return 31;
  case 5:
    return 35;
  default:
    return 39;
  }
}

extern "C" int switch_empty_default(int *count, int selector) {
  switch (switch_select_once(count, selector)) {}
  int result = 4;
  switch (switch_select_once(count, selector)) {
  default:
    switch_accumulate(&result, 6);
    break;
  }
  return result;
}

extern "C" int switch_u32(unsigned int selector) {
  switch (selector) {
  case 0U:
    return 40;
  case 0x80000000U:
    return 41;
  case 0xffffffffU:
    return 42;
  default:
    return 43;
  }
}

extern "C" int switch_i64(long long selector) {
  switch (selector) {
  case (-9223372036854775807LL - 1LL):
    return 51;
  case -1LL:
    return 52;
  default:
    return 53;
  }
}

extern "C" int switch_u64(unsigned long long selector) {
  switch (selector) {
  case 9223372036854775808ULL:
    return 61;
  case 18446744073709551615ULL:
    return 62;
  default:
    return 63;
  }
}

extern "C" int switch_nesting(int outer, int inner) {
  int result = 1;
  switch (outer) {
  case 0: {
    switch (inner) {
    case 1:
      switch_accumulate(&result, 2);
      break;
    default:
      switch_accumulate(&result, 4);
      break;
    }
    int index = 0;
    while (index < 4) {
      ++index;
      if (index == 2)
        break;
      switch_accumulate(&result, 8);
    }
    switch_accumulate(&result, 16);
    break;
  }
  case 1:
    switch_accumulate(&result, 32);
    break;
  default:
    switch_accumulate(&result, 64);
    break;
  }
  switch_accumulate(&result, 128);
  return result;
}

// Continue in case 1 crosses two switches; case 2 crosses one switch.
extern "C" int switch_for(int mode, int limit) {
  int result = 0;
  int index = 0;
  for (; index < limit; ++index) {
    switch (index) {
    case 0:
      switch_accumulate(&result, 1);
      break;
    case 1: {
      switch (mode) {
      case 7:
        continue;
      default:
        break;
      }
      switch_accumulate(&result, 2);
      break;
    }
    case 2:
      continue;
    case 3:
    case 4:
      switch_accumulate(&result, 4);
      break;
    default:
      switch_accumulate(&result, 64);
      break;
    }
    switch_accumulate(&result, 8);
  }
  return result * 10 + index;
}

// Continue in case 1 crosses two switches; case 2 crosses one switch.
extern "C" int switch_while(int mode, int limit) {
  int result = 0;
  int index = 0;
  while (index < limit) {
    int value = index;
    ++index;
    switch (value) {
    case 0:
      switch_accumulate(&result, 1);
      break;
    case 1: {
      switch (mode) {
      case 7:
        continue;
      default:
        break;
      }
      switch_accumulate(&result, 2);
      break;
    }
    case 2:
      continue;
    case 3:
    case 4:
      switch_accumulate(&result, 4);
      break;
    default:
      switch_accumulate(&result, 64);
      break;
    }
    switch_accumulate(&result, 8);
  }
  return result * 10 + index;
}

// Continue in case 1 crosses two switches; case 2 crosses one switch.
extern "C" int switch_do(int mode, int limit) {
  int result = 0;
  int index = 0;
  do {
    int value = index;
    ++index;
    switch (value) {
    case 0:
      switch_accumulate(&result, 1);
      break;
    case 1: {
      switch (mode) {
      case 7:
        continue;
      default:
        break;
      }
      switch_accumulate(&result, 2);
      break;
    }
    case 2:
      continue;
    case 3:
    case 4:
      switch_accumulate(&result, 4);
      break;
    default:
      switch_accumulate(&result, 64);
      break;
    }
    switch_accumulate(&result, 8);
  } while (index < limit);
  return result * 10 + index;
}
