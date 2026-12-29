#include <libpq-fe.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr)                                                                    \
  do {                                                                                 \
    if (!(expr)) {                                                                     \
      printf("failed line %d\n", __LINE__);                                            \
      return 1;                                                                        \
    }                                                                                  \
  } while (0)
#include <stdlib.h>
#ifdef REFERENCE
/* Exported by libpq 17.4 but declared separately in mb/pg_wchar.h. */
extern int(pg_valid_server_encoding)(const char *name);
#endif
int main(void) {
#ifdef REFERENCE
  CHECK(PQlibVersion() == 170004);
#endif
  for (int i = -1; i <= 42; ++i) {
    const char *name = pg_encoding_to_char(i);
    CHECK(name && pg_char_to_encoding(name) == (i == 42 ? -1 : i));
    CHECK(pg_valid_server_encoding_id(i) == (i >= 0 && i <= 34));
    CHECK(pg_valid_server_encoding(name) == (i <= 34 ? i : -1));
  }
  CHECK(!*pg_encoding_to_char(-1) && !*pg_encoding_to_char(42));
  CHECK(!strcmp(pg_encoding_to_char(41), "SHIFT_JIS_2004"));
  CHECK(pg_char_to_encoding("u.T-f_8") == 6 && pg_char_to_encoding("unicode") == 6);
  CHECK(pg_char_to_encoding("windows-932") == 35 &&
        pg_valid_server_encoding("SJIS") == -1);
  CHECK(pg_char_to_encoding(NULL) == -1 && pg_char_to_encoding("!") == -1);
  CHECK(pg_valid_server_encoding("bogus") == -1);
  char key[65];
  memset(key, '-', 64);
  memcpy(key, "UTF8", 4);
  key[64] = 0;
  CHECK(pg_char_to_encoding(key) == -1);
  key[63] = 0;
  CHECK(pg_char_to_encoding(key) == 6);
  int env = pg_char_to_encoding(getenv("PGCLIENTENCODING"));
  CHECK(PQenv2encoding() == (env < 0 ? 0 : env));
  CHECK(PQdsplen("", 6) == 0 && PQdsplen("\t", 6) == -1 && PQdsplen("A", 6) == 1);
  CHECK(PQdsplen("\xcc\x81", 6) == 0 && PQdsplen("界", 6) == 2 &&
        PQdsplen("😀", 6) == 2);
  CHECK(PQdsplen("\xe3\x82\x99", 6) == 0 && PQdsplen("\xc2\x80", 6) == -1);
  CHECK(PQdsplen("\xff", 6) == -1 && PQdsplen("\xf4\x90\x80\x80", 6) == -1);
  CHECK(PQdsplen("\xc0\x80", 6) == 0 && PQdsplen("\xff", 42) == 1);
  CHECK(PQdsplen("\x8e", 1) == 1 && PQdsplen("\x8e", 4) == 2 &&
        PQdsplen("\xa1", 35) == 1);
  CHECK(PQdsplen("", 7) == 1 && PQdsplen("\x9c", 7) == 2);
  char out[16];
  memset(out, '!', sizeof out);
  CHECK(PQescapeString(out, "'\\x", 2) == 4 && !strcmp(out, "''\\\\") && out[5] == '!');
  CHECK(PQescapeString(out, "a\0'b", 4) == 1 && !strcmp(out, "a"));
  CHECK(PQescapeString(out, "\xff'", 2) == 3 && !memcmp(out, "\xff''", 4));
  CHECK(PQescapeString(out, "a", 0) == 0 && !out[0]);
  puts("libpq encoding PASS");
  return 0;
}
