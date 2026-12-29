#ifdef REFERENCE
#include <postgres_fe.h>
#include <pqexpbuffer.h>
#endif
#include <libpq-fe.h>
#include <limits.h>
#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include <stdio.h>

#define CHECK(expr)                                                                    \
  do {                                                                                 \
    if (!(expr)) {                                                                     \
      puts("failed: " #expr);                                                          \
      return 6;                                                                        \
    }                                                                                  \
  } while (0)

static int try_format(PQExpBuffer buf, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  int done = appendPQExpBufferVA(buf, fmt, args);
  va_end(args);
  return done;
}

int main(void) {
  PQExpBufferData local;
  initPQExpBuffer(&local);
  CHECK(!PQExpBufferDataBroken(local) && local.maxlen == 256 && !local.len &&
        !local.data[0]);
  appendBinaryPQExpBuffer(&local, "empty", 0);
  CHECK(!local.len && !local.data[0]);
  appendPQExpBufferStr(&local, "ab");
  appendPQExpBufferChar(&local, 0);
  appendBinaryPQExpBuffer(&local, "c\0\377", 3);
  appendPQExpBuffer(&local, "%s:%04d", "id", 7);
  CHECK(local.len == 13 && !memcmp(local.data, "ab\0c\0\377id:0007", 14));
  CHECK(enlargePQExpBuffer(&local, 242) && local.maxlen == 256);
  CHECK(enlargePQExpBuffer(&local, 243) && local.maxlen == 512);
  CHECK(!memcmp(local.data, "ab\0c\0\377id:0007", 14));
  resetPQExpBuffer(&local);
  CHECK(local.maxlen == 512 && !local.len && !local.data[0]);
  char text[701];
  memset(text, 'x', 700);
  text[700] = 0;
  CHECK(!try_format(&local, "%s:%d", text, 42));
  CHECK(local.len == 0 && local.maxlen == 1024);
  CHECK(try_format(&local, "%s:%d", text, 42));
  CHECK(local.len == 703 && !memcmp(local.data, text, 700) &&
        !strcmp(local.data + 700, ":42"));
  CHECK(!enlargePQExpBuffer(&local, (size_t)INT_MAX - local.len));
  CHECK(PQExpBufferDataBroken(local) && !local.len && !local.data[0]);
  appendPQExpBufferStr(&local, "ignored");
  appendPQExpBuffer(&local, "%d", 9);
  CHECK(try_format(&local, "%d", 3) && PQExpBufferDataBroken(local));
  printfPQExpBuffer(&local, "%s/%d", text, -2);
  CHECK(local.maxlen == 1024 && local.len == 703 && !strcmp(local.data + 700, "/-2"));
  printfPQExpBuffer(&local, "%s%%", "ok");
  CHECK(local.len == 3 && !strcmp(local.data, "ok%"));
  errno = ENOSPC;
  printfPQExpBuffer(&local, "%s: %%m: %m", "write");
  CHECK(!strncmp(local.data, "write: %m: ", 11) &&
        !strcmp(local.data + 11, strerror(ENOSPC)));
  int untouched = 9;
  const char *bad_format = "refuse%n";
  appendPQExpBuffer(&local, bad_format, &untouched);
  CHECK(untouched == 9 && PQExpBufferDataBroken(local) && !local.data[0]);
  termPQExpBuffer(&local);
  CHECK(PQExpBufferDataBroken(local) && !local.data[0]);
  resetPQExpBuffer(&local);
  CHECK(local.maxlen == INITIAL_EXPBUFFER_SIZE && !local.len);
  termPQExpBuffer(&local);
  termPQExpBuffer(&local);
  PQExpBuffer heap = createPQExpBuffer();
  CHECK(!PQExpBufferBroken(heap));
  appendBinaryPQExpBuffer(heap, text, 240);
  CHECK(!try_format(heap, "%c", '!') && heap->len == 240 && heap->maxlen == 512);
  CHECK(try_format(heap, "%c", '!') && heap->len == 241 &&
        !strcmp(heap->data + 240, "!"));
  appendPQExpBuffer(heap, "%s:%d", text, 99);
  CHECK(heap->len == 944 && !strcmp(heap->data + 941, ":99"));
  appendBinaryPQExpBuffer(heap, text, (size_t)-1);
  CHECK(PQExpBufferBroken(heap) && !heap->len && !heap->data[0]);
  destroyPQExpBuffer(heap);
  destroyPQExpBuffer(NULL);
  resetPQExpBuffer(NULL);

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
