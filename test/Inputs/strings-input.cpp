// Ordinary C++23 frontend input for the byte-string fixture.
// Intended destination: test/Inputs/strings-input.cpp.
// Ordinary C++23 -O0, explicitly x86_64-unknown-linux-gnu even on Windows.
// The two helpers are source signatures. The independent generated-code harness
// deliberately declares int8_t*/uint8_t*, uint64_t, int32_t and C++ linkage.
extern "C" {
void strings_probe_s8(const char *base, unsigned long count, int id,
                      int alignment);
void strings_probe_u8(const unsigned char *base, unsigned long count, int id,
                      int alignment);

int circc_string_0 = 37;
char strings_global_s8[5] = "\x80\xff\xc3\xa9";
unsigned char strings_global_u8[5] = "\x80\xff\xc3\xa9";
char strings_global_mut[8] = "A\0B\0\0";
extern const char strings_global_empty[1] = "";
char strings_global_allnul[4] = "\0\0\0";
char strings_global_16[16] = "abcdefghijklmno";
char strings_global_17[17] = "abcdefghijklmnop";
extern char strings_external_s8[5];
extern unsigned char strings_external_u8[5];
}

extern "C" int strings_locals(int delta) {
  char empty[1] = "";
  char allnul[4] = "\0\0\0";
  char embedded[8] = "A\0B\0\0";
  char high[5] = "\x80\xff\xc3\xa9";
  unsigned char unsignedHigh[5] = "\x80\xff\xc3\xa9";
  char escaped[5] = "\"\\\n\t";
  strings_probe_s8(empty, 1, 1, 1);
  strings_probe_s8(allnul, 4, 2, 1);
  strings_probe_s8(embedded, 8, 3, 1);
  strings_probe_s8(high, 5, 4, 1);
  strings_probe_u8(unsignedHigh, 5, 4, 1);
  strings_probe_s8(escaped, 5, 5, 1);
  high[0] = 7;
  embedded[7] = char(delta);
  return int(high[0]) + int(high[1]) + int(high[2]) + int(high[3]) +
         int(unsignedHigh[0]) + int(embedded[0]) + int(embedded[2]) +
         int(embedded[7]);
}

extern "C" int strings_bounds() {
  char natural[15] = "abcdefghijklmn";
  char aligned[16] = "abcdefghijklmno";
  char nonmultiple[17] = "abcdefghijklmnop";
  char suffix[257] = "Z";
  strings_probe_s8(natural, 15, 6, 1);
  strings_probe_s8(aligned, 16, 7, 16);
  strings_probe_s8(nonmultiple, 17, 8, 16);
  strings_probe_s8(suffix, 257, 9, 16);
  suffix[256] = 9;
  // Source sizeof is evaluated on native byte arrays, never wrapper tail
  // padding.
  return int(sizeof(natural) + sizeof(aligned) + sizeof(nonmultiple)) +
         int(suffix[0]) + int(suffix[256]);
}

extern "C" int strings_globals(int delta) {
  strings_probe_s8(strings_external_s8, 5, 10, 1);
  strings_probe_u8(strings_external_u8, 5, 10, 1);
  strings_global_mut[7] = char(int(strings_global_mut[7]) + delta);
  return int(strings_global_mut[7]) + int(strings_external_s8[2]) +
         int(strings_external_u8[3]) + circc_string_0;
}

extern "C" int strings_loop(int rounds) {
  int total = 0;
  for (int round = 0; round < rounds; ++round) {
    char cells[8] = "A\0B";
    strings_probe_s8(cells, 8, 3, 1);
    total += int(cells[0]) + int(cells[2]) + int(cells[7]);
    cells[0] = 99;
    cells[7] = 77;
  }
  return total;
}

// Runtime expressions only: no literal-initialized constant local pointer.
// Each return must capture an actual GetGlobal + checked scalar-element decay.
extern "C" const char *strings_literal_a() { return "Q\0R\0"; }
extern "C" const char *strings_literal_b() { return "Q\0R\0"; }
extern "C" const char *strings_literal_other() { return "Q\0R\0"; }

extern "C" int strings_literals() {
  strings_probe_s8("", 1, 1, 1);
  strings_probe_s8("\0\0\0", 4, 2, 1);
  strings_probe_s8("A\0B", 4, 11, 1);
  strings_probe_s8("\x80\xff\xc3\xa9", 5, 4, 1);
  strings_probe_s8("\"\\\n\t", 5, 5, 1);
  // A long literal's alignment is captured independently of VarDecl align16.
  strings_probe_s8("abcdefghijklmnop", 17, 8, 1);
  strings_probe_s8("Q\0R\0", 5, 12, 1);
  return 1;
}

extern "C" int strings_evaluated() {
  constexpr int byte = static_cast<unsigned char>("\xC3\xA9"[0]);
  if constexpr (sizeof("A\0B") == 4)
    return byte + 4;
  else
    return -999;
}
