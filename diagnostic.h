#ifndef ZIRAN_LIBPQ_DIAGNOSTIC_H
#define ZIRAN_LIBPQ_DIAGNOSTIC_H

/* Adapted from PostgreSQL 17.4 fe-exec.c and fe-protocol3.c.
 * PostgreSQL License, see LICENSE. */
typedef enum {
  PQERRORS_TERSE,
  PQERRORS_DEFAULT,
  PQERRORS_VERBOSE,
  PQERRORS_SQLSTATE
} PGVerbosity;

typedef enum {
  PQSHOW_CONTEXT_NEVER,
  PQSHOW_CONTEXT_ERRORS,
  PQSHOW_CONTEXT_ALWAYS
} PGContextVisibility;

static inline int pq_error_width(const char *s, int encoding) {
  int width = PQdsplen(s, encoding);
  return width > 0 ? width : 1;
}

/* Positions count characters, while clipping and caret placement count display
 * columns. Scan the selected line without allocating a query-sized index. */
static inline void pq_error_cursor(PQExpBuffer b, const char *query, int pos, int enc) {
  const char *start = query, *cursor = query;
  int line = 1;
  for (int i = 1; i < pos; i++) {
    if (!*cursor) {
      return;
    }
    if (*cursor == '\r' || *cursor == '\n') {
      if (*cursor == '\r' || cursor == query || cursor[-1] != '\r') {
        line++;
      }
      start = cursor + 1;
    }
    cursor += PQmblenBounded(cursor, enc);
  }
  const char *end = start;
  size_t width = 0, caret = 0;
  while (*end && *end != '\r' && *end != '\n') {
    width += pq_error_width(end, enc);
    if (end < cursor) {
      caret = width;
    }
    end += PQmblenBounded(end, enc);
  }
  const char *left = start, *right = end;
  if (width > 60) {
    size_t limit = caret <= 50 ? 60 : caret + 10;
    size_t shown = 0;
    right = start;
    while (right < end && shown + pq_error_width(right, enc) <= limit) {
      shown += pq_error_width(right, enc);
      right += PQmblenBounded(right, enc);
    }
    while (shown > 60) {
      int n = pq_error_width(left, enc);
      shown -= n;
      caret -= n;
      left += PQmblenBounded(left, enc);
    }
  }
  size_t before = b->len;
  appendPQExpBuffer(b, "LINE %d: %s", line, left == start ? "" : "...");
  if (PQExpBufferBroken(b)) {
    return;
  }
  caret += b->len - before;
  for (const char *p = left; p < right; p++) {
    appendPQExpBufferChar(b, *p == '\t' ? ' ' : *p);
  }
  appendPQExpBufferStr(b, right == end ? "\n" : "...\n");
  for (size_t i = 0; i < caret; i++) {
    appendPQExpBufferChar(b, ' ');
  }
  appendPQExpBufferStr(b, "^\n");
}

static inline void pq_error_field(PQExpBuffer b, const PGresult *r, int code,
                                  const char *label) {
  const char *value = PQresultErrorField(r, code);
  if (value) {
    appendPQExpBuffer(b, "%s:  %s\n", label, value);
  }
}

static inline void pq_error_message(PQExpBuffer b, const PGresult *r,
                                    PGVerbosity verbosity,
                                    PGContextVisibility context) {
  if (!r || (r->status != PGRES_FATAL_ERROR && r->status != PGRES_NONFATAL_ERROR)) {
    appendPQExpBufferStr(b, "PGresult is not an error result\n");
    return;
  }
  if (!r->errFields) {
    appendPQExpBufferStr(b, r->errMsg && *r->errMsg ? r->errMsg
                                                    : "no error message available\n");
    return;
  }
  const char *severity = PQresultErrorField(r, PG_DIAG_SEVERITY);
  const char *state = PQresultErrorField(r, PG_DIAG_SQLSTATE);
  if (severity) {
    appendPQExpBuffer(b, "%s:  ", severity);
  }
  if (verbosity == PQERRORS_SQLSTATE) {
    if (state) {
      appendPQExpBuffer(b, "%s\n", state);
      return;
    }
    verbosity = PQERRORS_TERSE;
  }
  if (verbosity == PQERRORS_VERBOSE && state) {
    appendPQExpBuffer(b, "%s: ", state);
  }
  const char *primary = PQresultErrorField(r, PG_DIAG_MESSAGE_PRIMARY);
  if (primary) {
    appendPQExpBufferStr(b, primary);
  }
  const char *position = PQresultErrorField(r, PG_DIAG_STATEMENT_POSITION);
  const char *query = r->errQuery;
  if (!position) {
    position = PQresultErrorField(r, PG_DIAG_INTERNAL_POSITION);
    query = PQresultErrorField(r, PG_DIAG_INTERNAL_QUERY);
  }
  if (position && (!query || verbosity == PQERRORS_TERSE)) {
    appendPQExpBuffer(b, " at character %s", position);
  }
  appendPQExpBufferChar(b, '\n');
  if (verbosity == PQERRORS_TERSE) {
    return;
  }
  int pos = position && query ? atoi(position) : 0;
  if (pos > 0) {
    pq_error_cursor(b, query, pos, r->client_encoding);
  }
  pq_error_field(b, r, PG_DIAG_MESSAGE_DETAIL, "DETAIL");
  pq_error_field(b, r, PG_DIAG_MESSAGE_HINT, "HINT");
  pq_error_field(b, r, PG_DIAG_INTERNAL_QUERY, "QUERY");
  if (context == PQSHOW_CONTEXT_ALWAYS ||
      (context == PQSHOW_CONTEXT_ERRORS && r->status == PGRES_FATAL_ERROR)) {
    pq_error_field(b, r, PG_DIAG_CONTEXT, "CONTEXT");
  }
  if (verbosity == PQERRORS_VERBOSE) {
    pq_error_field(b, r, PG_DIAG_SCHEMA_NAME, "SCHEMA NAME");
    pq_error_field(b, r, PG_DIAG_TABLE_NAME, "TABLE NAME");
    pq_error_field(b, r, PG_DIAG_COLUMN_NAME, "COLUMN NAME");
    pq_error_field(b, r, PG_DIAG_DATATYPE_NAME, "DATATYPE NAME");
    pq_error_field(b, r, PG_DIAG_CONSTRAINT_NAME, "CONSTRAINT NAME");
    const char *fn = PQresultErrorField(r, PG_DIAG_SOURCE_FUNCTION);
    const char *file = PQresultErrorField(r, PG_DIAG_SOURCE_FILE);
    const char *line = PQresultErrorField(r, PG_DIAG_SOURCE_LINE);
    if (fn || file || line) {
      appendPQExpBufferStr(b, "LOCATION:  ");
      if (fn) {
        appendPQExpBuffer(b, "%s, ", fn);
      }
      if (file && line) {
        appendPQExpBuffer(b, "%s:%s", file, line);
      }
      appendPQExpBufferChar(b, '\n');
    }
  }
}

static inline char *PQresultVerboseErrorMessage(const PGresult *r,
                                                PGVerbosity verbosity,
                                                PGContextVisibility context) {
  if (r && r->messages && verbosity >= PQERRORS_TERSE &&
      verbosity <= PQERRORS_SQLSTATE && context >= PQSHOW_CONTEXT_NEVER &&
      context <= PQSHOW_CONTEXT_ALWAYS) {
    /* The provider has formatted this error, which can quote the query. */
    const char *text = r->messages[verbosity * 3 + context];
    char *message = malloc(strlen(text) + 1);
    return message ? strcpy(message, text) : NULL;
  }
  PQExpBufferData b;
  initPQExpBuffer(&b);
  pq_error_message(&b, r, verbosity, context);
  if (PQExpBufferDataBroken(b)) {
    char *message = malloc(sizeof("out of memory\n"));
    if (message) {
      strcpy(message, "out of memory\n");
    }
    return message;
  }
  return b.data;
}
#endif
