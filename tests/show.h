/* Print results the same way natively and on ZX. */
#include <libpq-fe.h>
#ifndef ZIRAN_LIBPQ_ENGINE_H
#include <libpq-events.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef ZIRAN_LIBPQ_ENGINE_H
/* libpq exports these names without declaring them in its headers. */
extern void (*(pqsignal)(int number, void (*handler)(int)))(int);
extern int(pg_utf_mblen)(const unsigned char *text);
#undef PQfreeNotify
extern void(PQfreeNotify)(PGnotify *notify);
#endif

#define CHECK(condition) check((condition) != 0, #condition, __LINE__)

static inline void check(int ok, const char *text, int line) {
  if (!ok) {
    printf("FAILED line %d: %s\n", line, text);
    exit(1);
  }
}

static inline const char *shown(const char *text) {
  return text ? text : "(none)";
}

/* The first line of a message. */
static inline void show_line(const char *label, const char *message) {
  int length = message ? (int)strcspn(message, "\n") : 0;
  printf("%s: %.*s\n", label, length, shown(message));
}

static inline void show_values(const PGresult *r) {
  for (int row = 0; row < PQntuples(r) && row < 5; row++) {
    for (int col = 0; col < PQnfields(r); col++) {
      printf(col ? " | " : "  ");
      if (PQgetisnull(r, row, col)) {
        printf("null");
      } else if (PQfformat(r, col)) {
        for (int i = 0; i < PQgetlength(r, row, col); i++) {
          printf("%02x", (unsigned char)PQgetvalue(r, row, col)[i]);
        }
      } else {
        printf("%s", PQgetvalue(r, row, col));
      }
    }
    printf("\n");
  }
}

/* Print a result and clear it. */
static inline void show_result(const char *label, PGresult *r) {
  if (!r) {
    printf("%s -> no result\n", label);
    return;
  }
  printf("%s -> %s \"%s\" rows=%d changed=\"%s\"", label,
         PQresStatus(PQresultStatus(r)), PQcmdStatus(r), PQntuples(r), PQcmdTuples(r));
  for (int i = 0; i < PQnfields(r); i++) {
    printf("%s%s:%u", i ? ", " : " ", shown(PQfname(r, i)), PQftype(r, i));
  }
  printf("\n");
  if (*PQresultErrorMessage(r)) {
    printf("  %s", PQresultErrorMessage(r));
  }
  show_values(r);
  PQclear(r);
}

static inline void show_exec(PGconn *conn, const char *sql) {
  show_result(sql, PQexec(conn, sql));
}

static inline PGconn *test_connection(void) {
  PGconn *conn = PQconnectdb(getenv("PQ_TEST"));
  if (PQstatus(conn) != CONNECTION_OK) {
    printf("no connection: %s", PQerrorMessage(conn));
    exit(1);
  }
  return conn;
}
