#include <libpq-fe.h>
#include <assert.h>
#include <stdio.h>

static void formats(PGresult *r) {
  char *names[] = {"x", "", "Label", NULL};
  for (int k = 0; k < 64; k++) {
    PQprintOpt o = {0};
    o.header = k & 1;
    o.align = (k >> 1) & 1;
    o.standard = (k >> 2) & 1;
    o.html3 = (k >> 3) & 1;
    o.expanded = (k >> 4) & 1;
    o.fieldSep = k & 32 ? "::" : "|";
    if (k & 32) {
      o.fieldName = names;
      o.caption = "A & B";
      o.tableOpt = "border=1";
    }
    printf("\nPQprint %d\n", k);
    PQprint(stdout, r, &o);
  }
  for (int k = 0; k < 16; k++) {
    PQdisplayTuples(r, stdout, k & 1, k & 2 ? "::" : NULL, k & 4, k & 8);
    PQprintTuples(r, stdout, k & 1, k & 2, k & 4 ? 5 : 0);
  }
}

int main(void) {
#ifdef REFERENCE
  assert(PQlibVersion() == 170004);
#endif
  PGresAttDesc attrs[3] = {{0}};
  attrs[0].name = "identifier";
  attrs[1].name = "name";
  attrs[2].name = "n";
  PGresult *r = PQmakeEmptyPGresult(NULL, PGRES_TUPLES_OK);
  assert(r);
  formats(r);
  assert(PQsetResultAttrs(r, 3, attrs));
  formats(r);
  assert(PQsetvalue(r, 0, 0, "1", 1));
  assert(PQsetvalue(r, 0, 1, "é<&>", 5));
  formats(r);
  assert(PQsetvalue(r, 1, 0, "-2.1E-4", 7));
  assert(PQsetvalue(r, 1, 1, "", 0));
  assert(PQsetvalue(r, 1, 2, "3", 1));
  assert(PQsetvalue(r, 2, 0, "E1", 2));
  assert(PQsetvalue(r, 2, 1, "a\0bcdef", 7));
  assert(PQsetvalue(r, 2, 2, "-1.0", 4));
  formats(r);
  PQclear(r);
  return ferror(stdout);
}
