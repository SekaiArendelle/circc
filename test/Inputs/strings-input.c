/* Ordinary C17 exact-size frontend input for the byte-string fixture.
 * Intended destination: test/Inputs/strings-input.c.
 * Ordinary C17 is needed: C++23 rejects the omitted implicit terminator.
 * Bounded probes read exactly 3 bytes. No strlen or other unbounded scan.
 */
void strings_probe_s8(const char *base, unsigned long count, int id,
                      int alignment);
void strings_probe_u8(const unsigned char *base, unsigned long count, int id,
                      int alignment);
char strings_exact_global[3] = "abc";
unsigned char strings_exact_unsigned[3] = "\x80\xff\x7f";

int strings_exact(void) {
  char local[3] = "abc";
  unsigned char unsignedLocal[3] = "\x80\xff\x7f";
  strings_probe_s8(local, 3, 13, 1);
  strings_probe_u8(unsignedLocal, 3, 14, 1);
  return (int)sizeof(local) + (int)sizeof(unsignedLocal) + (int)local[2] +
         (int)unsignedLocal[0];
}
