#ifdef REFERENCE
#include <postgres_fe.h>
#endif
#include <libpq-fe.h>
#ifdef REFERENCE
#include <libpq-events.h>
#include <libpq-int.h>
#undef printf
#endif
#include <stdio.h>
#include <string.h>

#define CHECK(expr)                                                                    \
  do {                                                                                 \
    if (!(expr)) {                                                                     \
      printf("failed line %d\n", __LINE__);                                            \
      return 1;                                                                        \
    }                                                                                  \
  } while (0)

typedef struct {
  int registered, created, copied, destroyed, finished, errors;
  int reject_register, reject_create, reject_copy;
} EventCounts;

static int observe(PGEventId id, void *info, void *pass) {
  EventCounts *counts = pass;
  if (id == PGEVT_REGISTER) {
    PGEventRegister *ev = info;
    counts->registered++;
    return PQsetInstanceData(ev->conn, observe, counts) && !counts->reject_register;
  }
  if (id == PGEVT_RESULTCREATE) {
    PGEventResultCreate *ev = info;
    counts->created++;
    if (ev->conn && PQinstanceData(ev->conn, observe) != counts) {
      counts->errors++;
    }
    return !counts->reject_create &&
           PQresultSetInstanceData(ev->result, observe, ev->result);
  }
  if (id == PGEVT_RESULTCOPY) {
    PGEventResultCopy *ev = info;
    counts->copied++;
    if (PQresultInstanceData(ev->src, observe) != ev->src ||
        PQresultInstanceData(ev->dest, observe) || PQntuples(ev->dest) != 1) {
      counts->errors++;
    }
    return !counts->reject_copy && PQresultSetInstanceData(ev->dest, observe, ev->dest);
  }
  if (id == PGEVT_RESULTDESTROY) {
    PGEventResultDestroy *ev = info;
    counts->destroyed++;
    if (PQresultInstanceData(ev->result, observe) != ev->result) {
      counts->errors++;
    }
  }
  if (id == PGEVT_CONNDESTROY) {
    PGEventConnDestroy *ev = info;
    counts->finished++;
    if (PQinstanceData(ev->conn, observe) != counts) {
      counts->errors++;
    }
  }
  return 1;
}

static int second(PGEventId id, void *info, void *pass) {
  int *calls = pass;
  (void)info;
  calls[id]++;
  return 1;
}

static int check_events(void) {
#ifdef REFERENCE
  /* Invalid option stops libpq before any network access. */
  PGconn *conn = PQconnectStart("invalid_event_option=1");
  CHECK(conn && PQstatus(conn) == CONNECTION_BAD);
#else
  PGconn *conn = pq_event_context();
  CHECK(conn);
#endif
  EventCounts counts = {0};
  int calls[6] = {0};
  CHECK(!PQfireResultCreateEvents(conn, NULL));
  CHECK(!PQregisterEventProc(conn, observe, "", &counts));
  counts.reject_register = 1;
  CHECK(!PQregisterEventProc(conn, observe, "test", &counts));
  CHECK(!PQinstanceData(conn, observe) && !PQsetInstanceData(conn, observe, NULL));
  counts.reject_register = 0;
  CHECK(PQregisterEventProc(conn, observe, "test", &counts));
  CHECK(!PQregisterEventProc(conn, observe, "duplicate", &counts));
  CHECK(counts.registered == 2 && PQinstanceData(conn, observe) == &counts);
  PGresult *early = PQmakeEmptyPGresult(conn, PGRES_COMMAND_OK);
  CHECK(early && PQregisterEventProc(conn, second, "test", calls));
  CHECK(!PQresultSetInstanceData(early, second, calls));
  PQclear(early);
  PGresult *r = PQmakeEmptyPGresult(conn, PGRES_TUPLES_OK);
  PGresAttDesc attr = {"x", 0, 0, 0, 25, -1, -1};
  CHECK(r && PQsetResultAttrs(r, 1, &attr) && PQsetvalue(r, 0, 0, "x", 1));
  CHECK(!PQresultInstanceData(r, observe) && !counts.created);
  counts.reject_create = 1;
  CHECK(!PQfireResultCreateEvents(conn, r));
  CHECK(calls[PGEVT_RESULTCREATE] == 1 && !PQresultInstanceData(r, observe));
  PGresult *partial = PQcopyResult(r, PG_COPYRES_EVENTS);
  CHECK(partial && !counts.copied && calls[PGEVT_RESULTCOPY] == 1);
  PQclear(partial);
  counts.reject_create = 0;
  CHECK(PQfireResultCreateEvents(NULL, r) && PQfireResultCreateEvents(conn, r));
  CHECK(counts.created == 2 && calls[PGEVT_RESULTCREATE] == 1);
  CHECK(PQresultInstanceData(r, observe) == r);
  PQfinish(conn);
  CHECK(counts.finished == 1 && calls[PGEVT_CONNDESTROY] == 1);
  PGresult *plain = PQcopyResult(r, PG_COPYRES_TUPLES);
  CHECK(plain && !PQresultSetInstanceData(plain, observe, r));
  PQclear(plain);
  counts.reject_copy = 1;
  PGresult *failed = PQcopyResult(r, PG_COPYRES_EVENTS | PG_COPYRES_TUPLES);
  CHECK(failed && !PQresultInstanceData(failed, observe));
  PQclear(failed);
  CHECK(!counts.destroyed);
  counts.reject_copy = 0;
  PGresult *copy = PQcopyResult(r, PG_COPYRES_EVENTS | PG_COPYRES_TUPLES);
  CHECK(copy && PQresultInstanceData(copy, observe) == copy);
  PQclear(r);
  CHECK(PQfireResultCreateEvents(NULL, copy));
  PQclear(copy);
  CHECK(counts.created == 2 && counts.copied == 2 && counts.destroyed == 2);
  CHECK(!counts.errors && calls[PGEVT_RESULTDESTROY] == 4);
  return 0;
}

static int check_print(void) {
  PGresult *r = PQmakeEmptyPGresult(NULL, PGRES_TUPLES_OK);
  PGresAttDesc attrs[2] = {{0}};
  attrs[0].name = "id";
  attrs[1].name = "name";
  CHECK(r && PQsetResultAttrs(r, 2, attrs));
  CHECK(PQsetvalue(r, 0, 0, "7", 1) && PQsetvalue(r, 0, 1, "Ada", 3));
  FILE *out = tmpfile();
  CHECK(out);
  PQprintOpt opt = {0};
  opt.header = 1;
  opt.align = 1;
  opt.fieldSep = "|";
  PQprint(out, r, &opt);
  PQprintTuples(r, out, 1, 1, 0);
  PQdisplayTuples(r, out, 1, ":", 1, 0);
  PQclear(r);
  rewind(out);
  const char *expected =
      "id|name\n--+----\n 7|Ada \n(1 row)\n\n"
      " id name\n 7 Ada\n"
      "id :name :\n---:-----:\n7  :Ada  :\n\nQuery returned 1 row.\n";
  while (*expected) {
    CHECK(fgetc(out) == *expected++);
  }
  CHECK(fgetc(out) == EOF);
  CHECK(fclose(out) == 0);
  return 0;
}

/* Supply protocol fields offline, as in the command tag tests below. */
static int add_field(PGresult *r, char code, const char *text) {
  PGMessageField *field = PQresultAlloc(r, sizeof(PGMessageField) + strlen(text) + 1);
  if (!field) {
    return 0;
  }
  field->next = r->errFields;
  field->code = code;
  strcpy(field->contents, text);
  r->errFields = field;
  return 1;
}

static int check_message(PGresult *r, PGVerbosity level, PGContextVisibility context,
                         const char *expected) {
  char *text = PQresultVerboseErrorMessage(r, level, context);
  int match = text && !strcmp(text, expected);
  PQfreemem(text);
  return match;
}

static int check_diagnostics(void) {
  CHECK(check_message(NULL, PQERRORS_DEFAULT, PQSHOW_CONTEXT_ALWAYS,
                      "PGresult is not an error result\n"));
  PGresult *r = PQmakeEmptyPGresult(NULL, PGRES_FATAL_ERROR);
  CHECK(r && check_message(r, PQERRORS_VERBOSE, PQSHOW_CONTEXT_ERRORS,
                           "no error message available\n"));
  r->errMsg = PQresultAlloc(r, 8);
  CHECK(r->errMsg);
  strcpy(r->errMsg, "local\n");
  CHECK(check_message(r, PQERRORS_DEFAULT, PQSHOW_CONTEXT_ERRORS, "local\n"));
  CHECK(add_field(r, PG_DIAG_SEVERITY, "ERROR") &&
        add_field(r, PG_DIAG_MESSAGE_PRIMARY, "missing"));
  CHECK(add_field(r, PG_DIAG_STATEMENT_POSITION, "10") &&
        add_field(r, PG_DIAG_MESSAGE_DETAIL, "detail"));
  CHECK(check_message(r, PQERRORS_SQLSTATE, PQSHOW_CONTEXT_ALWAYS,
                      "ERROR:  missing at character 10\n"));
  CHECK(add_field(r, PG_DIAG_SQLSTATE, "42P01") &&
        add_field(r, PG_DIAG_CONTEXT, "function f"));
  CHECK(add_field(r, PG_DIAG_MESSAGE_HINT, "check name") &&
        add_field(r, PG_DIAG_TABLE_NAME, "items"));
  CHECK(add_field(r, PG_DIAG_SOURCE_FUNCTION, "lookup") &&
        add_field(r, PG_DIAG_SOURCE_FILE, "rel.c") &&
        add_field(r, PG_DIAG_SOURCE_LINE, "42"));
  CHECK(check_message(r, PQERRORS_SQLSTATE, PQSHOW_CONTEXT_ALWAYS, "ERROR:  42P01\n"));
  CHECK(check_message(
      r, PQERRORS_DEFAULT, PQSHOW_CONTEXT_NEVER,
      "ERROR:  missing at character 10\nDETAIL:  detail\nHINT:  check name\n"));
  r->errQuery = "SELECT\r\n\titems";
  CHECK(check_message(r, PQERRORS_TERSE, PQSHOW_CONTEXT_ALWAYS,
                      "ERROR:  missing at character 10\n"));
  char *verbose =
      PQresultVerboseErrorMessage(r, PQERRORS_VERBOSE, PQSHOW_CONTEXT_ERRORS);
  CHECK(!strcmp(PQresultErrorMessage(r), "local\n"));
  PQclear(r);
  CHECK(verbose &&
        !strcmp(verbose, "ERROR:  42P01: missing\nLINE 2:  items\n         ^\n"
                         "DETAIL:  detail\nHINT:  check name\nCONTEXT:  function "
                         "f\nTABLE NAME:  items\nLOCATION:  lookup, rel.c:42\n"));
  PQfreemem(verbose);
  r = PQmakeEmptyPGresult(NULL, PGRES_NONFATAL_ERROR);
  CHECK(r && add_field(r, PG_DIAG_MESSAGE_PRIMARY, "notice") &&
        add_field(r, PG_DIAG_CONTEXT, "here"));
  CHECK(check_message(r, PQERRORS_DEFAULT, PQSHOW_CONTEXT_ERRORS, "notice\n"));
  r->errQuery = "0123456789012345678901234567890123456789012345678901234567890123456789"
                "0123456789";
  CHECK(add_field(r, PG_DIAG_STATEMENT_POSITION, "61"));
  CHECK(check_message(
      r, PQERRORS_DEFAULT, PQSHOW_CONTEXT_NEVER,
      "notice\nLINE 1: "
      "...012345678901234567890123456789012345678901234567890123456789...\n"
      "                                                             ^\n"));
  PQclear(r);
  r = PQmakeEmptyPGresult(NULL, PGRES_NONFATAL_ERROR);
  CHECK(r && add_field(r, PG_DIAG_MESSAGE_PRIMARY, "notice") &&
        add_field(r, PG_DIAG_CONTEXT, "here"));
  r->client_encoding = 6;
  CHECK(add_field(r, PG_DIAG_INTERNAL_QUERY, "界x") &&
        add_field(r, PG_DIAG_INTERNAL_POSITION, "2"));
  CHECK(
      check_message(r, PQERRORS_DEFAULT, PQSHOW_CONTEXT_ALWAYS,
                    "notice\nLINE 1: 界x\n          ^\nQUERY:  界x\nCONTEXT:  here\n"));
  PQclear(r);
  return 0;
}

int main(void) {
#ifdef REFERENCE
  CHECK(PQlibVersion() == 170004);
#endif
  CHECK(!check_print());
  CHECK(!check_diagnostics());
  CHECK(!check_events());
  CHECK(!PQcmdStatus(NULL) && !*PQcmdTuples(NULL));
  CHECK(!*PQoidStatus(NULL) && PQoidValue(NULL) == InvalidOid);
  CHECK(!PQnparams(NULL) && PQparamtype(NULL, 0) == InvalidOid);
  CHECK(!*PQresultErrorMessage(NULL) && !PQresultErrorField(NULL, PG_DIAG_SQLSTATE));
  PGresult *meta = PQmakeEmptyPGresult(NULL, PGRES_COMMAND_OK);
  CHECK(meta && !*PQcmdStatus(meta) && !*PQcmdTuples(meta));
  CHECK(!PQnparams(meta) && !*PQresultErrorMessage(meta));

  /* Only the protocol normally supplies these fields. Seed both implementations
     directly, then read and copy the result through the public interfaces. */
  const char *tags[] = {"SELECT 12", "UPDATE 12", "DELETE 12", "FETCH 12",
                        "MERGE 12",  "MOVE 12",   "COPY 12"};
  for (int i = 0; i < 7; i++) {
    strcpy(meta->cmdStatus, tags[i]);
    CHECK(!strcmp(PQcmdTuples(meta), "12") && !*PQoidStatus(meta));
  }
  strcpy(meta->cmdStatus, "UPDATE 4x");
  CHECK(!*PQcmdTuples(meta));
  strcpy(meta->cmdStatus, "INSERT 42x 0");
  CHECK(!strcmp(PQoidStatus(meta), "42") && PQoidValue(meta) == InvalidOid);
  strcpy(meta->cmdStatus, "INSERT 4294967295 001");
  PGresult *tag = PQcopyResult(meta, 0);
  PQclear(meta);
  CHECK(tag && !strcmp(PQcmdStatus(tag), "INSERT 4294967295 001"));
  CHECK(!strcmp(PQcmdTuples(tag), "001") && PQoidValue(tag) == (Oid)-1);
  CHECK(!strcmp(PQoidStatus(tag), "4294967295"));
  tag->paramDescs = PQresultAlloc(tag, 2 * sizeof(PGresParamDesc));
  CHECK(tag->paramDescs);
  tag->numParameters = 2;
  tag->paramDescs[0].typid = 23;
  tag->paramDescs[1].typid = 17;
  CHECK(PQnparams(tag) == 2 && PQparamtype(tag, 0) == 23 && PQparamtype(tag, 1) == 17);
  CHECK(!PQparamtype(tag, -1) && !PQparamtype(tag, 2));
  meta = PQcopyResult(tag, PG_COPYRES_ATTRS);
  CHECK(meta && !PQnparams(meta));
  PQclear(tag);
  PQclear(meta);

  PGresult *error = PQmakeEmptyPGresult(NULL, PGRES_FATAL_ERROR);
  CHECK(error && !*PQresultErrorMessage(error));
  error->errMsg = PQresultAlloc(error, 16);
  PGMessageField *state = PQresultAlloc(error, sizeof(PGMessageField) + 6);
  PGMessageField *msg = PQresultAlloc(error, sizeof(PGMessageField) + 8);
  CHECK(error->errMsg && state && msg);
  strcpy(error->errMsg, "ERROR: missing\n");
  error->errFields = msg;
  msg->next = state;
  msg->code = PG_DIAG_MESSAGE_PRIMARY;
  strcpy(msg->contents, "missing");
  state->next = NULL;
  state->code = PG_DIAG_SQLSTATE;
  strcpy(state->contents, "42P01");
  CHECK(!strcmp(PQresultErrorMessage(error), "ERROR: missing\n"));
  CHECK(!strcmp(PQresultErrorField(error, PG_DIAG_MESSAGE_PRIMARY), "missing"));
  CHECK(!strcmp(PQresultErrorField(error, PG_DIAG_SQLSTATE), "42P01"));
  CHECK(!PQresultErrorField(error, PG_DIAG_MESSAGE_HINT));
  meta = PQcopyResult(error, PG_COPYRES_TUPLES);
  CHECK(meta && !*PQresultErrorMessage(meta) &&
        !PQresultErrorField(meta, PG_DIAG_SQLSTATE));
  PQclear(meta);
  PQclear(error);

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
