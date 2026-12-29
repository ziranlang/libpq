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

static char *value(PQconninfoOption *opts, const char *key) {
  for (int i = 0; opts[i].keyword; i++) {
    if (!strcmp(key, opts[i].keyword)) {
      return opts[i].val;
    }
  }
  return NULL;
}

int main(void) {
  CHECK(PQlibVersion() == 170004);
  PQconninfoOption *defaults = PQconndefaults();
  PQconninfoOption *other = PQconndefaults();
  CHECK(defaults && other && defaults != other);
  char *port = value(defaults, "port");
  char *second = value(other, "port");
  CHECK(port && second && port != second && !strcmp(port, second));
  PQconninfoFree(defaults);
  CHECK(value(other, "sslmode") && value(other, "options"));
  PQconninfoFree(other);
  char input[] = "host=first host='two words' user=a\\ b dbname='a\\'b' service=unused";
  char *error = input;
  PQconninfoOption *a = PQconninfoParse(input, &error);
  CHECK(a && !error);
  memset(input, 0, sizeof(input));
  PQconninfoOption *b = PQconninfoParse(
      "postgresql://a%40b@[::1],db:5000,third/d%2Fb?ssl=true&application_name=x+y",
      NULL);
  CHECK(b && !strcmp(value(b, "host"), "::1,db,third") &&
        !strcmp(value(b, "port"), ",5000,"));
  CHECK(!strcmp(value(b, "user"), "a@b") && !strcmp(value(b, "dbname"), "d/b"));
  CHECK(!strcmp(value(b, "sslmode"), "require") &&
        !strcmp(value(b, "application_name"), "x+y"));
  PQconninfoFree(b);
  CHECK(!strcmp(value(a, "host"), "two words") && !strcmp(value(a, "user"), "a b"));
  CHECK(!strcmp(value(a, "dbname"), "a'b") && !value(a, "port"));
  PQconninfoFree(a);
  PQconninfoFree(NULL);
  CHECK(!PQconninfoParse("postgres://host/%00", &error) && error);
  CHECK(!strcmp(error, "forbidden value %00 in percent-encoded value: \"%00\"\n"));
  PQfreemem(error);
  CHECK(!PQconninfoParse("postgres://[::1]x", &error) && error);
  CHECK(!strcmp(error, "unexpected character \"x\" at position 17 in URI (expected "
                       "\":\" or \"/\"): \"postgres://[::1]x\"\n"));
  PQfreemem(error);
  CHECK(!PQconninfoParse("host='", NULL));
  puts("conninfo OK");
  return 0;
}
