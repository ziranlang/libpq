#include <assert.h>
#include <stdio.h>
#include <libpq-fe.h>

/* Emit the same binary transcript from each implementation. */
static void emit(unsigned char *p, size_t n) {
  assert(p);
  fwrite(&n, sizeof n, 1, stdout);
  fwrite(p, 1, n, stdout);
  PQfreemem(p);
}

int main(void) {
#ifdef REFERENCE
  assert(PQlibVersion() == 170004);
#endif
  unsigned char bytes[256];
  size_t n = 0;
  for (int i = 0; i <= 256; ++i) {
    if (i) {
      bytes[i - 1] = i - 1;
    }
    unsigned char *p = PQescapeBytea(bytes, i, &n);
    emit(p, n);
  }
  const char *cases[] = {"",
                         "\\x",
                         "\\x00ff 41aBzF",
                         "\\x0g1 23",
                         "a\\000b\\377\\\\",
                         "\\400\\7\\12\\q\\",
                         "\\x012"};
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
    unsigned char *p = PQunescapeBytea((const unsigned char *)cases[i], &n);
    emit(p, n);
  }
  assert(!PQunescapeBytea(NULL, &n));
  PQfreemem(NULL);
  for (int enc = -1; enc <= 42; ++enc) {
    for (int c = 0; c < 256; ++c) {
      for (int second = 0; second < 256; ++second) {
        char s[5] = {(char)c, (char)second, 'a', 'b', 0};
        putchar(PQmblen(s, enc));
        putchar(PQmblenBounded(s, enc));
      }
    }
  }
  return ferror(stdout);
}
