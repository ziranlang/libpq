/* Statements, parameters, errors, quoting, events and server functions. */
#include "show.h"
#include <stdint.h>

static void plain(PGconn *conn) {
  show_exec(conn, "SELECT 1 AS one, 'text' AS t, NULL AS n, 1.50::numeric AS d, "
                  "'\\x00ff'::bytea AS b, ARRAY[1,2] AS a, '' AS empty");
  PQsetClientEncoding(conn, "UTF8");
  PQclear(PQexec(conn, "SET client_min_messages = error; DROP TABLE IF EXISTS items"));
  show_exec(conn, "CREATE TABLE items(id serial PRIMARY KEY, name text, price "
                  "numeric(8,2) CHECK (price > 0))");
  show_exec(conn, "INSERT INTO items(name, price) VALUES ('pen', 1.5), ('ink', 12), "
                  "(NULL, 3) RETURNING id, name");
  show_exec(conn, "UPDATE items SET price = price * 2 WHERE id < 3");
  show_exec(conn, "SELECT 1; SELECT 2 AS last");
  show_exec(conn, "");
  PGresult *r = PQexec(conn, "SELECT id, name, price, tableoid FROM items ORDER BY id");
  for (int i = 0; i < PQnfields(r); i++) {
    printf("field %s: table %d, column %d, type %u, size %d, modifier %d, format %d\n",
           PQfname(r, i), PQftable(r, i) != 0, PQftablecol(r, i), PQftype(r, i),
           PQfsize(r, i), PQfmod(r, i), PQfformat(r, i));
  }
  printf("number of price %d, of nothing %d, binary %d\n", PQfnumber(r, "PRICE"),
         PQfnumber(r, "nothing"), PQbinaryTuples(r));
  PGresult *copy = PQcopyResult(r, PG_COPYRES_ATTRS | PG_COPYRES_TUPLES);
  PQclear(r);
  CHECK(PQsetvalue(copy, 3, 1, "added", 5));
  printf("copy has %d rows, %s, %s, null %d\n", PQntuples(copy), PQgetvalue(copy, 1, 1),
         PQgetvalue(copy, 3, 1), PQgetisnull(copy, 3, 0));
  PQclear(copy);
  /* Enough rows to need many messages. */
  r = PQexec(conn, "SELECT i, repeat('x', i % 50) AS t, CASE WHEN i % 7 > 0 THEN i END "
                   "FROM generate_series(1, 20000) i");
  int64_t sum = 0, length = 0, nulls = 0;
  for (int i = 0; i < PQntuples(r); i++) {
    sum += atoi(PQgetvalue(r, i, 0));
    length += PQgetlength(r, i, 1);
    nulls += PQgetisnull(r, i, 2);
  }
  printf("%d rows, sum %d, length %d, nulls %d, size %d\n", PQntuples(r), (int)sum,
         (int)length, (int)nulls, PQresultMemorySize(r) > 500000);
  PQclear(r);
}

static uint32_t swap(uint32_t n) {
  return n >> 24 | (n >> 8 & 0xff00) | (n << 8 & 0xff0000) | n << 24;
}

static void parameters(PGconn *conn) {
  const char *texts[] = {"40", "it's", NULL};
  show_result("params",
              PQexecParams(conn, "SELECT $1::int + 2, $2::text, $3::text IS NULL", 3,
                           NULL, texts, NULL, NULL, 0));
  uint32_t number = swap(1000);
  const char bytes[] = "a\0b";
  const Oid types[] = {23, 17, 25};
  const char *values[] = {(const char *)&number, bytes, "plain"};
  const int lengths[] = {4, 3, 0}, formats[] = {1, 1, 0};
  show_result("binary", PQexecParams(conn, "SELECT $1 * 2, $2, length($2), $3", 3,
                                     types, values, lengths, formats, 1));
  show_result(
      "prepare",
      PQprepare(conn, "add", "SELECT $1::int + $2::int AS sum, $3::text", 0, NULL));
  const char *numbers[] = {"3", "4", "x"};
  show_result("run", PQexecPrepared(conn, "add", 3, numbers, NULL, NULL, 0));
  show_result("run again", PQexecPrepared(conn, "add", 3, numbers, NULL, NULL, 1));
  PGresult *r = PQdescribePrepared(conn, "add");
  printf("add takes %d values:", PQnparams(r));
  for (int i = 0; i < PQnparams(r); i++) {
    printf(" %u", PQparamtype(r, i));
  }
  printf(", gives %d: %s\n", PQnfields(r), PQfname(r, 0));
  PQclear(r);
  show_result("close", PQclosePrepared(conn, "add"));
  show_result("run closed", PQexecPrepared(conn, "add", 3, numbers, NULL, NULL, 0));
  show_exec(conn, "BEGIN");
  printf("transaction %d\n", PQtransactionStatus(conn));
  show_exec(conn, "DECLARE rows CURSOR FOR SELECT i, i * i AS square FROM "
                  "generate_series(1, 9) i");
  r = PQdescribePortal(conn, "rows");
  printf("rows gives %d: %s %s\n", PQnfields(r), PQfname(r, 0), PQfname(r, 1));
  PQclear(r);
  show_exec(conn, "FETCH 2 FROM rows");
  show_result("close portal", PQclosePortal(conn, "rows"));
  show_exec(conn, "FETCH 2 FROM rows");
  printf("transaction %d\n", PQtransactionStatus(conn));
  show_exec(conn, "ROLLBACK");
  show_result("too many",
              PQexecParams(conn, "SELECT 1", 70000, NULL, NULL, NULL, NULL, 0));
}

static void show_error(PGresult *r) {
  static const char codes[] = {
      PG_DIAG_SEVERITY,           PG_DIAG_SEVERITY_NONLOCALIZED,
      PG_DIAG_SQLSTATE,           PG_DIAG_MESSAGE_PRIMARY,
      PG_DIAG_MESSAGE_DETAIL,     PG_DIAG_MESSAGE_HINT,
      PG_DIAG_STATEMENT_POSITION, PG_DIAG_INTERNAL_POSITION,
      PG_DIAG_INTERNAL_QUERY,     PG_DIAG_CONTEXT,
      PG_DIAG_SCHEMA_NAME,        PG_DIAG_TABLE_NAME,
      PG_DIAG_COLUMN_NAME,        PG_DIAG_DATATYPE_NAME,
      PG_DIAG_CONSTRAINT_NAME,    PG_DIAG_SOURCE_FILE,
      PG_DIAG_SOURCE_FUNCTION};
  for (int i = 0; i < (int)sizeof codes; i++) {
    const char *text = PQresultErrorField(r, codes[i]);
    if (text) {
      printf("  %c: %s\n", codes[i], text);
    }
  }
  for (int verbosity = PQERRORS_TERSE; verbosity <= PQERRORS_SQLSTATE; verbosity++) {
    for (int context = PQSHOW_CONTEXT_NEVER; context <= PQSHOW_CONTEXT_ALWAYS;
         context++) {
      char *text = PQresultVerboseErrorMessage(r, verbosity, context);
      printf("  verbosity %d, context %d: %s", verbosity, context, text);
      PQfreemem(text);
    }
  }
  PQclear(r);
}

static void errors(PGconn *conn) {
  show_error(PQexec(conn, "SELECT nothing,\n  1 FROM items"));
  show_error(PQexec(conn, "INSERT INTO items(name, price) VALUES ('free', 0)"));
  show_error(PQexec(conn, "DO $$ BEGIN PERFORM 1/0; END $$"));
  printf("verbosity was %d", PQsetErrorVerbosity(conn, PQERRORS_VERBOSE));
  printf(", context was %d\n", PQsetErrorContextVisibility(conn, PQSHOW_CONTEXT_NEVER));
  show_exec(conn, "DO $$ BEGIN PERFORM 1/0; END $$");
  printf("  connection: %s", PQerrorMessage(conn));
  printf("verbosity was %d", PQsetErrorVerbosity(conn, PQERRORS_DEFAULT));
  printf(", context was %d\n",
         PQsetErrorContextVisibility(conn, PQSHOW_CONTEXT_ERRORS));
}

/* Many texts in a row, and what they do to the error of the connection. */
static void escaping(PGconn *conn) {
  static const char *const texts[] = {
      "plain", "it's", "''", "", "a\\b", "\\'\\", "caf\xc3\xa9's", "bad \xff", "last"};
  char out[64];
  for (int turn = 0; turn < 4; turn++) {
    if (turn == 2) {
      PQclear(PQexec(conn, "SET standard_conforming_strings = off"));
      PQclear(PQexec(conn, "SET escape_string_warning = off"));
    }
    PQclear(PQexec(conn, "SELECT nothing"));
    printf("error before: %d\n", *PQerrorMessage(conn) != 0);
    for (size_t i = 0; i < sizeof texts / sizeof *texts; i++) {
      int error = 5;
      size_t length = PQescapeStringConn(conn, out, texts[i], strlen(texts[i]), &error);
      printf("  %d %d", (int)length, error);
      for (size_t k = 0; k < length; k++) {
        printf(" %02x", (unsigned char)out[k]);
      }
      printf(out[length] ? " no end\n" : "\n");
      if (turn % 2 && i == 3) {
        PQclear(PQexec(conn, "SELECT nothing"));
      }
    }
    printf("error after: %d\n", *PQerrorMessage(conn) != 0);
  }
  PQclear(PQexec(conn, "RESET standard_conforming_strings"));
  PQclear(PQexec(conn, "RESET escape_string_warning"));
  size_t length = PQescapeStringConn(conn, out, "one\0two", 7, NULL);
  printf("%d", (int)length);
  length = PQescapeStringConn(conn, out, "one\0two", 7, NULL);
  printf(" %d", (int)length);
  length = PQescapeStringConn(conn, out, "it's short", 4, NULL);
  printf(" %d %s\n", (int)length, out);
}

static void quoting(PGconn *conn) {
  char out[64];
  int error = 5;
  size_t length = PQescapeStringConn(conn, out, "it's \\ here", 99, &error);
  printf("%s %d, error %d\n", out, (int)length, error);
  length = PQescapeStringConn(conn, out, "bad \xff here", 10, &error);
  printf("bad text gives error %d\n", error);
  char *text = PQescapeLiteral(conn, "it's \\ here", 11);
  printf("%s\n", text);
  PQfreemem(text);
  text = PQescapeLiteral(conn, "short text", 5);
  printf("%s\n", text);
  PQfreemem(text);
  text = PQescapeIdentifier(conn, "My \"table\"", 10);
  printf("%s\n", text);
  PQfreemem(text);
  text = PQescapeLiteral(conn, "\xff", 1);
  printf("bad literal %d", text != NULL);
  printf(": %s", PQerrorMessage(conn));
  size_t size = 0;
  unsigned char *bytes =
      PQescapeByteaConn(conn, (const unsigned char *)"a\0'\\\xff", 5, &size);
  printf("%s %d\n", (char *)bytes, (int)size);
  PQfreemem(bytes);
  PQclear(PQexec(conn, "SET standard_conforming_strings = off"));
  bytes = PQescapeByteaConn(conn, (const unsigned char *)"a\0'\\\xff", 5, &size);
  printf("%s %d\n", (char *)bytes, (int)size);
  PQfreemem(bytes);
  PQclear(PQexec(conn, "RESET standard_conforming_strings"));
}

/* Call functions of the server by their OID. */
static void functions(PGconn *conn) {
  int number = 0, length = 0;
  char text[64] = "";
  PQArgBlock two[2];
  two[0].len = two[1].len = 4;
  two[0].isint = two[1].isint = 1;
  two[0].u.integer = 40;
  two[1].u.integer = 2;
  PGresult *r = PQfn(conn, 177, &number, &length, 1, two, 2); /* int4pl */
  printf("int4pl %s: %d in %d bytes\n", PQresStatus(PQresultStatus(r)), number, length);
  PQclear(r);
  PQArgBlock one;
  one.len = 5;
  one.isint = 0;
  one.u.ptr = (int *)"quiet";
  r = PQfn(conn, 871, (int *)text, &length, 0, &one, 1); /* upper */
  printf("upper %s: %.*s\n", PQresStatus(PQresultStatus(r)), length, text);
  PQclear(r);
  r = PQfn(conn, 1, &number, &length, 1, NULL, 0);
  show_result("no such function", r);
}

/* ---- events ---- */

static int living;

static int watch(PGEventId id, void *info, void *data) {
  static const char *const names[] = {"register", "reset", "destroy",
                                      "create",   "copy",  "clear"};
  printf("event %s", names[id]);
  if (id == PGEVT_REGISTER) {
    printf(" for \"%s\"", (char *)data);
    PQsetInstanceData(((PGEventRegister *)info)->conn, watch, "own data");
  } else if (id == PGEVT_RESULTCREATE) {
    PGEventResultCreate *created = info;
    living++;
    PQresultSetInstanceData(created->result, watch, "result data");
    printf(" %s %d rows, connection has %s", PQcmdStatus(created->result),
           PQntuples(created->result), (char *)PQinstanceData(created->conn, watch));
  } else if (id == PGEVT_RESULTCOPY) {
    living++;
    PQresultSetInstanceData(((PGEventResultCopy *)info)->dest, watch, "copied data");
  } else if (id == PGEVT_RESULTDESTROY) {
    living--;
    printf(" with %s",
           (char *)PQresultInstanceData(((PGEventResultDestroy *)info)->result, watch));
  } else if (id == PGEVT_CONNDESTROY) {
    printf(", status %d", PQstatus(((PGEventConnDestroy *)info)->conn));
  }
  printf("\n");
  return 1;
}

static void events(void) {
  PGconn *conn = test_connection();
  CHECK(PQregisterEventProc(conn, watch, "watch", "the data"));
  printf("again %d\n", PQregisterEventProc(conn, watch, "watch", NULL));
  /* The first result ends inside the library. */
  PGresult *r = PQexec(conn, "SELECT 1; SELECT i FROM generate_series(1, 3) i");
  PGresult *copy = PQcopyResult(r, PG_COPYRES_TUPLES | PG_COPYRES_EVENTS);
  PQclear(r);
  PQclear(copy);
  PQclear(PQexec(conn, "SELECT broken"));
  PQreset(conn);
  CHECK(PQsendQuery(conn, "SELECT 5"));
  while ((r = PQgetResult(conn)) != NULL) {
    PQclear(r);
  }
  PQfinish(conn);
  printf("left %d\n", living);
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  PGconn *conn = test_connection();
  plain(conn);
  parameters(conn);
  errors(conn);
  quoting(conn);
  escaping(conn);
  functions(conn);
  PQfinish(conn);
  events();
  printf("width of a character %d\n",
         pg_utf_mblen((const unsigned char *)"\xe2\x82\xac"));
  return 0;
}
