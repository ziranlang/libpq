#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <libpq-fe.h>

/* Emit the same binary transcript from each implementation. */
static void emit(unsigned char *p, size_t n) {
  assert(p);
  fwrite(&n, sizeof n, 1, stdout);
  fwrite(p, 1, n, stdout);
  PQfreemem(p);
}

static void field(const char *s) {
  putchar(s != NULL);
  if (s) {
    fwrite(s, 1, strlen(s) + 1, stdout);
  }
}

static void conninfo(const char *input) {
  char *error = NULL;
  PQconninfoOption *opts = PQconninfoParse(input, &error);
  assert((opts != NULL) != (error != NULL));
  field(error);
  PQfreemem(error);
  if (opts) {
    for (PQconninfoOption *o = opts; o->keyword; ++o) {
      field(o->keyword);
      field(o->envvar);
      field(o->compiled);
      field(o->val);
      field(o->label);
      field(o->dispchar);
      fwrite(&o->dispsize, sizeof o->dispsize, 1, stdout);
    }
    field(NULL);
    PQconninfoFree(opts);
  }
}

int main(void) {
#ifdef REFERENCE
  assert(PQlibVersion() == 170004);
#endif
  const char *inputs[] = {"",
                          " \t\r\n\v\f",
                          "user = ''host=x",
                          "host=one host=two user=",
                          "dbname='a\\'b' options=-c\\ a=b",
                          "user=x\\",
                          "service=unused passfile=unused",
                          "requiressl=1x",
                          "requiressl=0",
                          "ssl=true",
                          "host x",
                          "foo",
                          "=abc",
                          "Host=x",
                          "user=foo host='bad\\",
                          "host='x'bad",
                          "postgres://",
                          "postgresql:///",
                          "postgres://a:b:c@host:5432/db?user=new&ssl=true",
                          "postgresql://:@/db",
                          "postgres://%2Ftmp:123,[::1],x:/a%2fb?application_name=a+b",
                          "postgres://a,b,c",
                          "postgres://:9000",
                          "postgres://,a,,/db",
                          "postgres://h?",
                          "postgres://h?host=&port=1&",
                          "postgres://h?%75ser=%20a%20&requiressl=1",
                          "postgres://h?ssl=false",
                          "postgres://h?unknown=x",
                          "postgres://h?user=x=y",
                          "postgres://h?user",
                          "postgres://h?user=x&&port=1",
                          "postgres://h?=x",
                          "postgres://[]",
                          "postgres://[abc",
                          "postgresql://[::1]x",
                          "postgres://h/%",
                          "postgres://h/%1",
                          "postgres://%xx@h",
                          "postgres://h:%00",
                          "postgres://h?%zz=a",
                          "postgres://h?user=%41%00",
                          "postgres://h?user=a@b",
                          "postgres://h/db?ssl=true&sslmode=x",
                          "postgresql://u:%40@h/abc#fragment",
                          "postgres://x,y%00",
                          "postgres://a:1,b:2/c/d",
                          "postgres://h?options=-c%20x%3Dy",
                          "postgres://h?user=abc&user="};
  for (size_t i = 0; i < sizeof inputs / sizeof inputs[0]; ++i) {
    conninfo(inputs[i]);
  }
  for (int i = 0; i < 256; i++) {
    char uri[64];
    snprintf(uri, sizeof uri, "postgres://h/db?application_name=%%%02x", i);
    conninfo(uri);
  }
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
  /* Compare bounded prefixes of raw SQL_ASCII, including the first NUL. */
  char raw[257], escaped[515];
  for (int i = 0; i < 257; ++i) raw[i] = (char)(i + 1);
  for (size_t i = 0; i <= sizeof raw; ++i) {
    size_t count = PQescapeString(escaped, raw, i);
    fwrite(&count, sizeof count, 1, stdout);
    fwrite(escaped, 1, count + 1, stdout);
  }
  /* Sweep both Unicode interval tables, including every boundary. */
  for (unsigned u = 0; u <= 0x10ffff; ++u) {
    if (u >= 0xd800 && u <= 0xdfff) continue;
    char text[5] = {0};
    unsigned v = u;
    int len = v < 128 ? 1 : v < 2048 ? 2 : v < 65536 ? 3 : 4;
    for (int i = len - 1; i > 0; --i) {
      text[i] = (char)(128 | (v & 63));
      v >>= 6;
    }
    text[0] = (char)(v | (len == 1 ? 0 : len == 2 ? 192 : len == 3 ? 224 : 240));
    putchar(PQdsplen(text, 6) + 1);
  }
  for (int enc = -1; enc <= 42; ++enc) {
    field(pg_encoding_to_char(enc));
    for (int c = 0; c < 256; ++c) {
      for (int second = 0; second < 256; ++second) {
        char s[5] = {(char)c, (char)second, 'a', 'b', 0};
        putchar(PQmblen(s, enc));
        putchar(PQmblenBounded(s, enc));
        putchar(PQdsplen(s, enc) + 1);
      }
    }
  }
  return ferror(stdout);
}
