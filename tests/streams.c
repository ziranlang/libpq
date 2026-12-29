/* Results that arrive over time: rows, pipelines, notifications, COPY, cancelling and
 * traces. */
#include "show.h"

static int wait_input(PGconn *conn) {
  return PQsocketPoll(PQsocket(conn), 1, 0, PQgetCurrentTimeUSec() + 10000000) > 0;
}

/* Take all results of a query like a program with its own loop. */
static void drain(const char *label, PGconn *conn) {
  for (;;) {
    while (PQisBusy(conn)) {
      CHECK(wait_input(conn));
      CHECK(PQconsumeInput(conn));
    }
    PGresult *r = PQgetResult(conn);
    if (!r) {
      printf("%s ends\n", label);
      return;
    }
    show_result(label, r);
  }
}

static void sending(PGconn *conn) {
  const char *values[] = {"6", "7"};
  CHECK(PQsendQuery(conn, "SELECT 1 AS a; SELECT 2 AS b; SELECT broken"));
  printf("second query at once %d", PQsendQuery(conn, "SELECT 3"));
  printf(": %s", PQerrorMessage(conn));
  drain("query", conn);
  CHECK(PQsendQueryParams(conn, "SELECT $1::int * $2::int AS product", 2, NULL, values,
                          NULL, NULL, 0));
  drain("params", conn);
  CHECK(PQsendPrepare(conn, "later", "SELECT $1::int - $2::int AS rest", 2, NULL));
  drain("prepare", conn);
  CHECK(PQsendQueryPrepared(conn, "later", 2, values, NULL, NULL, 0));
  drain("prepared", conn);
  CHECK(PQsendDescribePrepared(conn, "later"));
  PGresult *r = PQgetResult(conn);
  printf("later takes %d and gives %s\n", PQnparams(r), PQfname(r, 0));
  PQclear(r);
  drain("describe", conn);
  CHECK(PQsendClosePrepared(conn, "later"));
  drain("close", conn);
  PQclear(PQexec(conn, "BEGIN; DECLARE c CURSOR FOR SELECT 1 AS x"));
  CHECK(PQsendDescribePortal(conn, "c"));
  r = PQgetResult(conn);
  printf("portal gives %s\n", PQfname(r, 0));
  PQclear(r);
  drain("describe portal", conn);
  CHECK(PQsendClosePortal(conn, "c"));
  drain("close portal", conn);
  PQclear(PQexec(conn, "COMMIT"));
}

static void rows(PGconn *conn) {
  printf("too early %d\n", PQsetSingleRowMode(conn));
  CHECK(PQsendQuery(conn, "SELECT i AS single FROM generate_series(1, 3) i"));
  CHECK(PQsetSingleRowMode(conn));
  drain("single", conn);
  CHECK(PQsendQuery(conn, "SELECT i AS chunk FROM generate_series(1, 5) i"));
  CHECK(PQsetChunkedRowsMode(conn, 2));
  drain("chunk", conn);
}

static void nonblocking(PGconn *conn) {
  printf("nonblocking %d", PQisnonblocking(conn));
  printf(", set %d", PQsetnonblocking(conn, 1));
  printf(", now %d\n", PQisnonblocking(conn));
  /* More than the socket takes at once. */
  size_t size = 4000000;
  char *query = malloc(size + 40);
  strcpy(query, "SELECT length('");
  memset(query + strlen(query), 'q', size);
  strcpy(query + 15 + size, "') AS size");
  CHECK(PQsendQuery(conn, query));
  int left;
  while ((left = PQflush(conn)) > 0) {
    CHECK(PQsocketPoll(PQsocket(conn), 1, 1, -1) > 0);
    CHECK(PQconsumeInput(conn));
  }
  printf("flushed %d\n", left);
  drain("large", conn);
  free(query);
  PQsetnonblocking(conn, 0);
}

static void pipeline(PGconn *conn) {
  const char *value[] = {"5"};
  CHECK(PQenterPipelineMode(conn));
  printf("pipeline %d\n", PQpipelineStatus(conn));
  CHECK(PQsendQueryParams(conn, "SELECT $1::int AS first", 1, NULL, value, NULL, NULL,
                          0));
  CHECK(PQsendQueryParams(conn, "SELECT 1/0 AS second", 0, NULL, NULL, NULL, NULL, 0));
  CHECK(PQsendQueryParams(conn, "SELECT 3 AS third", 0, NULL, NULL, NULL, NULL, 0));
  CHECK(PQpipelineSync(conn));
  CHECK(PQsendQueryParams(conn, "SELECT 4 AS fourth", 0, NULL, NULL, NULL, NULL, 0));
  CHECK(PQsendPipelineSync(conn));
  CHECK(PQsendQueryParams(conn, "SELECT 5 AS fifth", 0, NULL, NULL, NULL, NULL, 0));
  CHECK(PQsendFlushRequest(conn));
  CHECK(PQflush(conn) == 0);
  printf("leave too early %d\n", PQexitPipelineMode(conn));
  int empty = 0, syncs = 0;
  while (empty < 5) {
    PGresult *r = PQgetResult(conn);
    if (!r) {
      printf("  null, pipeline %d\n", PQpipelineStatus(conn));
      empty++;
      continue;
    }
    syncs += PQresultStatus(r) == PGRES_PIPELINE_SYNC;
    show_result("pipeline", r);
  }
  CHECK(PQpipelineSync(conn));
  PGresult *r = PQgetResult(conn);
  show_result("last", r);
  printf("syncs %d, leave %d", syncs, PQexitPipelineMode(conn));
  printf(", pipeline %d\n", PQpipelineStatus(conn));
}

static void notifications(PGconn *conn) {
  PGconn *other = test_connection();
  PQclear(PQexec(conn, "LISTEN news"));
  printf("nothing yet %d\n", PQnotifies(conn) != NULL);
  PQclear(PQexec(other, "NOTIFY news, 'hello'; SELECT pg_notify('news', '')"));
  PGnotify *n = NULL;
  for (int i = 0; i < 2; i++) {
    while (!(n = PQnotifies(conn))) {
      CHECK(wait_input(conn));
      CHECK(PQconsumeInput(conn));
    }
    printf("%s \"%s\" from the other %d\n", n->relname, n->extra,
           n->be_pid == PQbackendPID(other));
    if (i) {
      PQfreemem(n);
    } else {
      PQfreeNotify(n);
    }
  }
  PQfinish(other);
}

static void copying(PGconn *conn) {
  char *row = NULL;
  int length;
  PQclear(PQexec(conn, "CREATE TEMP TABLE lines(id int, text text)"));
  show_exec(conn, "COPY lines FROM STDIN");
  printf("put %d", PQputCopyData(conn, "1\tone\n2\ttw", 10));
  printf(" %d", PQputCopyData(conn, "o\n3\t\\N\n", 7));
  printf(" end %d\n", PQputCopyEnd(conn, NULL));
  drain("copy", conn);
  PQclear(PQexec(conn, "COPY lines FROM STDIN"));
  CHECK(PQputCopyData(conn, "9\tlost\n", 7) == 1);
  CHECK(PQputCopyEnd(conn, "changed my mind") == 1);
  drain("copy", conn);
  show_exec(conn, "COPY lines TO STDOUT");
  while ((length = PQgetCopyData(conn, &row, 0)) > 0) {
    printf("  %d: %s", length, row);
    PQfreemem(row);
  }
  printf("end %d %d\n", length, row != NULL);
  drain("copy", conn);
  PQclear(PQexec(conn, "COPY (SELECT 7) TO STDOUT (FORMAT binary)"));
  while ((length = PQgetCopyData(conn, &row, 0)) > 0) {
    printf("  %d bytes, first %02x\n", length, (unsigned char)row[0]);
    PQfreemem(row);
  }
  drain("binary", conn);
}

/* The COPY functions of old programs. */
static void old_copying(PGconn *conn) {
  char line[12];
  PQclear(PQexec(conn, "COPY lines FROM STDIN"));
  printf("put %d", PQputline(conn, "4\tfour\n"));
  printf(" %d", PQputnbytes(conn, "5\tfive and more\nrest", 16));
  printf(" %d", PQputline(conn, "\\.\n"));
  printf(" end %d\n", PQendcopy(conn));
  PQclear(PQexec(conn, "COPY lines TO STDOUT"));
  int state;
  do {
    state = PQgetline(conn, line, sizeof line);
    printf("  %d \"%s\"\n", state, line);
  } while (state != EOF && strcmp(line, "\\."));
  drain("old copy", conn);
  PQclear(PQexec(conn, "COPY lines TO STDOUT"));
  while ((state = PQgetlineAsync(conn, line, sizeof line)) >= 0) {
    if (state) {
      printf("  %d \"%.*s\"\n", state, state - (line[state - 1] == '\n'), line);
    } else {
      CHECK(wait_input(conn));
      CHECK(PQconsumeInput(conn));
    }
  }
  drain("old copy", conn);
}

static void cancelled(const char *label, PGconn *conn) {
  PGresult *r = PQgetResult(conn);
  printf("%s: %s %s\n", label, PQresStatus(PQresultStatus(r)),
         shown(PQresultErrorField(r, PG_DIAG_SQLSTATE)));
  PQclear(r);
  while ((r = PQgetResult(conn)) != NULL) {
    PQclear(r);
  }
}

/* Ways to end a query that would run for a minute. The loop gives the server time to
 * start it, because an early request does nothing. */
static void sleep_query(PGconn *conn, PGconn *watcher) {
  char sql[120];
  snprintf(sql, sizeof sql,
           "SELECT 1 FROM pg_stat_activity WHERE pid = %d AND wait_event = 'PgSleep'",
           PQbackendPID(conn));
  CHECK(PQsendQuery(conn, "SELECT pg_sleep(60)"));
  for (int running = 0; !running;) {
    PGresult *r = PQexec(watcher, sql);
    running = PQntuples(r);
    PQclear(r);
  }
}

static void cancelling(PGconn *conn) {
  PGconn *watcher = test_connection();
  char error[256] = "";
  PGcancel *key = PQgetCancel(conn);
  sleep_query(conn, watcher);
  printf("cancel %d \"%s\"\n", PQcancel(key, error, sizeof error), error);
  cancelled("cancel", conn);
  PQfreeCancel(key);
  printf("no key %d", PQcancel(NULL, error, sizeof error));
  printf(" \"%s\"\n", error);
  sleep_query(conn, watcher);
  printf("request %d\n", PQrequestCancel(conn));
  cancelled("request", conn);

  PGcancelConn *c = PQcancelCreate(conn);
  printf("created %d, status %d, socket %d, error \"%s\"\n", c != NULL,
         PQcancelStatus(c), PQcancelSocket(c), PQcancelErrorMessage(c));
  sleep_query(conn, watcher);
  printf("blocking %d", PQcancelBlocking(c));
  printf(", status %d\n", PQcancelStatus(c));
  cancelled("blocking", conn);
  printf("twice %d", PQcancelBlocking(c));
  printf(" \"%.60s\"\n", PQcancelErrorMessage(c));
  PQcancelReset(c);
  printf("reset, status %d\n", PQcancelStatus(c));
  sleep_query(conn, watcher);
  CHECK(PQcancelStart(c));
  PostgresPollingStatusType state = PGRES_POLLING_WRITING;
  while (state == PGRES_POLLING_READING || state == PGRES_POLLING_WRITING) {
    CHECK(PQsocketPoll(PQcancelSocket(c), state == PGRES_POLLING_READING,
                       state == PGRES_POLLING_WRITING, -1) > 0);
    state = PQcancelPoll(c);
  }
  printf("steps end with %d, status %d\n", state, PQcancelStatus(c));
  cancelled("steps", conn);
  PQcancelFinish(c);
  PQfinish(watcher);
}

static void traces(PGconn *conn) {
  FILE *out = stdout;
  PQtrace(conn, out);
  PQsetTraceFlags(conn, PQTRACE_SUPPRESS_TIMESTAMPS | PQTRACE_REGRESS_MODE);
  PQclear(PQexec(conn, "SELECT 'traced' AS word"));
  const char *value[] = {"8"};
  PQclear(PQexecParams(conn, "SELECT $1::int", 1, NULL, value, NULL, NULL, 0));
  printf("between\n");
  PQclear(PQexec(conn, "SELECT broken"));
  PQuntrace(conn);
  PQclear(PQexec(conn, "SELECT 'not traced'"));
  printf("after\n");
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  PGconn *conn = test_connection();
  sending(conn);
  rows(conn);
  nonblocking(conn);
  pipeline(conn);
  notifications(conn);
  copying(conn);
  old_copying(conn);
  cancelling(conn);
  traces(conn);
  printf("time runs %d\n", PQgetCurrentTimeUSec() > 1700000000000000LL);
  printf("poll in the past %d\n",
         PQsocketPoll(PQsocket(conn), 1, 0, PQgetCurrentTimeUSec() - 1));
  PQfinish(conn);
  return 0;
}
