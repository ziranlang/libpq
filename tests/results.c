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

int main(void) {
#ifdef REFERENCE
  CHECK(PQlibVersion() == 170004);
#endif
  char name[] = "id";
  char bytes[] = {1, 0, 3};
  PGresAttDesc attrs[] = {{name, 42, 3, 0, 23, 4, -1},
                          {"A\"B", 0, 0, 1, 17, -1, 12},
                          {NULL, 0, 0, 1, 25, -1, -1}};
  PGresult *r = PQmakeEmptyPGresult(NULL, PGRES_TUPLES_CHUNK);
  CHECK(r && PQresultStatus(r) == PGRES_TUPLES_CHUNK);
  CHECK(!strcmp(PQresStatus(PQresultStatus(r)), "PGRES_TUPLES_CHUNK"));
  CHECK(!PQnfields(r) && !PQntuples(r) && !PQbinaryTuples(r));
  CHECK(PQsetResultAttrs(r, 0, attrs) && PQsetResultAttrs(r, 1, NULL));
  CHECK(PQsetResultAttrs(r, 3, attrs) && !PQsetResultAttrs(r, 3, attrs));
  name[0] = 'x';
  attrs[0].tableid = 99;
  CHECK(PQnfields(r) == 3 && !PQbinaryTuples(r));
  CHECK(!strcmp(PQfname(r, 0), "id") && !strcmp(PQfname(r, 2), ""));
  CHECK(PQfnumber(r, "ID") == 0 && PQfnumber(r, "\"ID\"") == -1);
  CHECK(PQfnumber(r, "\"A\"\"B\"") == 1 && PQfnumber(r, "") == -1);
  CHECK(PQftable(r, 0) == 42 && PQftablecol(r, 0) == 3 && PQfformat(r, 1) == 1);
  CHECK(PQftype(r, 0) == 23 && PQfsize(r, 1) == -1 && PQfmod(r, 1) == 12);
  CHECK(!PQfname(r, -1) && !PQftype(r, 3) && !PQfmod(r, 3));
  CHECK(!PQsetvalue(r, 1, 0, name, 2) && !PQsetvalue(r, 0, 3, name, 2) &&
        !PQntuples(r));
  CHECK(PQsetvalue(r, 0, 1, bytes, 3));
  bytes[0] = 2;
  CHECK(PQgetisnull(r, 0, 0) && !PQgetlength(r, 0, 0) && !*PQgetvalue(r, 0, 0));
  CHECK(PQsetvalue(r, 0, 0, name, 0) && !PQgetisnull(r, 0, 0) && !PQgetlength(r, 0, 0));
  CHECK(PQsetvalue(r, 0, 2, name, -1) && PQgetisnull(r, 0, 2));
  CHECK(PQsetvalue(r, 0, 2, name, -2) && !PQgetisnull(r, 0, 2));
  CHECK(PQsetvalue(r, 0, 2, NULL, 2) && PQgetisnull(r, 0, 2));
  CHECK(!PQgetvalue(r, -1, 1) && PQgetisnull(r, 0, 3) && !PQgetlength(r, 1, 0));
  char *old = PQgetvalue(r, 0, 1);
  CHECK(PQgetlength(r, 0, 1) == 3 && !memcmp(old, "\1\0\3", 4));
  for (int i = 1; i < 40; i++) {
    CHECK(PQsetvalue(r, i, 0, name, 2));
  }
  PGresult *a = PQcopyResult(r, PG_COPYRES_ATTRS);
  CHECK(a && PQnfields(a) == 3 && !PQntuples(a));
  PQclear(a);
  PGresult *copy = PQcopyResult(r, PG_COPYRES_TUPLES);
  CHECK(copy && PQresultStatus(copy) == PGRES_TUPLES_OK);
  CHECK(PQsetvalue(r, 0, 1, name, 2) && old[0] == 1);
  size_t before = PQresultMemorySize(r);
  CHECK(before && PQresultAlloc(r, 0) && PQresultAlloc(r, 8192) &&
        PQresultMemorySize(r) > before);
  PQclear(r);
  CHECK(PQntuples(copy) == 40 && !strcmp(PQgetvalue(copy, 39, 0), "xd"));
  CHECK(!memcmp(PQgetvalue(copy, 0, 1), "\1\0\3", 4) && PQgetisnull(copy, 0, 2) &&
        !PQgetisnull(copy, 0, 0));
  CHECK(!strcmp(PQfname(copy, 0), "id"));
  PQclear(copy);
  r = PQmakeEmptyPGresult(NULL, PGRES_FATAL_ERROR);
  CHECK(PQsetResultAttrs(r, 1, attrs + 1) && PQbinaryTuples(r));
  PQclear(r);
  CHECK(PQresultStatus(NULL) == PGRES_FATAL_ERROR && !PQgetvalue(NULL, 0, 0) &&
        !PQcopyResult(NULL, 0));
  CHECK(!PQsetResultAttrs(NULL, 1, attrs) && !PQsetvalue(NULL, 0, 0, name, 2));
  CHECK(!PQresultAlloc(NULL, 1) && !PQresultMemorySize(NULL));
  CHECK(!PQnfields(NULL) && !PQntuples(NULL) && !PQbinaryTuples(NULL));
  CHECK(PQfnumber(NULL, name) == -1 && PQgetisnull(NULL, 0, 0));
  CHECK(!strcmp(PQresStatus((ExecStatusType)99), "invalid ExecStatusType code"));
  PQclear(NULL);
  puts("libpq results PASS");
  return 0;
}
