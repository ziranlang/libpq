#include <libpq-fe.h>
#include <stdio.h>

int main(void) {
  if (PQlibVersion() != 170004) {
    return 4;
  }
  PQconninfoOption *defaults = PQconndefaults();
  if (!defaults) {
    return 5;
  }
  PQconninfoFree(defaults);
  const unsigned char data[] = {0, 39, 92, 255};
  size_t n;
  unsigned char *p = PQescapeBytea(data, 4, &n);
  if (!p || n != 17 || strcmp((char *)p, "\\\\000''\\\\\\\\\\\\377")) {
    return 1;
  }
  PQfreemem(p);
  p = PQunescapeBytea((const unsigned char *)"\\x00275cff", &n);
  if (!p || n != 4 || memcmp(p, data, n)) {
    return 2;
  }
  PQfreemem(p);
  if (PQmblen("\xf0", 6) != 4 || PQmblenBounded("\xf0", 6) != 1) {
    return 3;
  }
  puts("libpq C99 PASS");
  return 0;
}
