#ifndef ZIRAN_LIBPQ_FE_H
#define ZIRAN_LIBPQ_FE_H
#include <stdlib.h>
#include <string.h>
#if !__STDC_HOSTED__ && !defined(__GNUC__) && !defined(__clang__) && !defined(_MSC_VER)
/* A ZX image connects through the provider. */
#define ZIRAN_LIBPQ_ENGINE
#include <zx.h>
#endif
#include "../bytes/ziran_bytes.h"
#include "conninfo.h"
#include "pqexpbuffer.h"

static inline int PQlibVersion(void) {
  return 170004;
}

/* Connection-free libpq uses octal and doubles SQL backslashes. */
static inline unsigned char *PQescapeBytea(const unsigned char *src, size_t n,
                                           size_t *length) {
  size_t size = 1;
  for (size_t i = 0; i < n; ++i) {
    unsigned c = src[i];
    size_t add = c < 32 || c > 126 ? 5 : c == '\\' ? 4 : c == '\'' ? 2 : 1;
    if (size > (size_t)-1 - add) {
      return NULL;
    }
    size += add;
  }
  *length = size;
  unsigned char *out = malloc(size);
  if (!out) {
    return NULL;
  }
  size_t j = 0;
  for (size_t i = 0; i < n; ++i) {
    unsigned c = src[i];
    if (c < 32 || c > 126) {
      out[j++] = '\\';
      out[j++] = '\\';
      out[j++] = '0' + (c >> 6);
      out[j++] = '0' + ((c >> 3) & 7);
      out[j++] = '0' + (c & 7);
    } else {
      if (c == '\\') {
        out[j++] = c;
        out[j++] = c;
        out[j++] = c;
      }
      if (c == '\'') {
        out[j++] = c;
      }
      out[j++] = c;
    }
  }
  out[j] = 0;
  return out;
}

static inline unsigned char *PQunescapeBytea(const unsigned char *s, size_t *length) {
  if (!s) {
    return NULL;
  }
  int hex = s[0] == '\\' && s[1] == 'x';
  size_t n = strlen((const char *)s);
  unsigned char *out = malloc((hex ? (n - 2) / 2 : n) + 1);
  if (!out) {
    return NULL;
  }
  size_t j = 0;
  if (hex) {
    s += 2;
    while (*s) {
      int hi = zx_hex_digit(*s++);
      if (hi >= 0 && *s) {
        int lo = zx_hex_digit(*s++);
        if (lo >= 0) {
          out[j++] = hi * 16 + lo;
        }
      }
    }
  } else {
    while (*s) {
      if (*s != '\\') {
        out[j++] = *s++;
        continue;
      }
      ++s;
      if (*s == '\\') {
        out[j++] = *s++;
      } else if (s[0] >= '0' && s[0] <= '3' && s[1] >= '0' && s[1] <= '7' &&
                 s[2] >= '0' && s[2] <= '7') {
        out[j++] = (s[0] - '0') * 64 + (s[1] - '0') * 8 + s[2] - '0';
        s += 3;
      }
    }
  }
  *length = j;
  return out;
}

static inline void PQfreemem(void *ptr) {
  free(ptr);
}

/* PostgreSQL encoding IDs. Width prediction does not validate sequences. */
static inline int PQmblen(const char *s, int encoding) {
  unsigned c = (unsigned char)s[0];
  if (c < 128) {
    return 1;
  }
  switch (encoding) {
  case 4: /* EUC_TW */
    if (c == 0x8e) {
      return 4;
    }
    /* fall through */
  case 1:
  case 3:
  case 5:
  case 40: /* EUC_JP, EUC_KR, EUC_JIS_2004, JOHAB */
    return c == 0x8f ? 3 : 2;
  case 6: /* UTF8 */
    return c < 0xc0 || c >= 0xf8 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
  case 7: /* MULE_INTERNAL */
    if (c >= 0x81 && c <= 0x8d) {
      return 2;
    }
    if (c >= 0x90 && c <= 0x9b) {
      return 3;
    }
    return c == 0x9c || c == 0x9d ? 4 : 1;
  case 35:
  case 41: /* SJIS, SHIFT_JIS_2004 */
    return c >= 0xa1 && c <= 0xdf ? 1 : 2;
  case 39: /* GB18030 */
    return s[1] >= '0' && s[1] <= '9' ? 4 : 2;
  case 2:
  case 36:
  case 37:
  case 38: /* EUC_CN, BIG5, GBK, UHC */
    return 2;
  default:
    return 1;
  }
}

static inline int PQmblenBounded(const char *s, int encoding) {
  int n = PQmblen(s, encoding), i = 0;
  while (i < n && s[i]) {
    ++i;
  }
  return i;
}

#include "encoding.h"

/* Connection-free PGresults, following PostgreSQL 17.4 fe-exec.c. */
#include <limits.h>
typedef unsigned int Oid;
#define InvalidOid ((Oid)0)
typedef struct pg_conn PGconn;
typedef struct pg_result PGresult;

/* PostgreSQL 17.4 libpq-events.h and libpq-events.c. */
typedef enum {
  PGEVT_REGISTER,
  PGEVT_CONNRESET,
  PGEVT_CONNDESTROY,
  PGEVT_RESULTCREATE,
  PGEVT_RESULTCOPY,
  PGEVT_RESULTDESTROY
} PGEventId;

typedef struct {
  PGconn *conn;
} PGEventRegister;

typedef struct {
  PGconn *conn;
} PGEventConnReset;

typedef struct {
  PGconn *conn;
} PGEventConnDestroy;

typedef struct {
  PGconn *conn;
  PGresult *result;
} PGEventResultCreate;

typedef struct {
  const PGresult *src;
  PGresult *dest;
} PGEventResultCopy;

typedef struct {
  PGresult *result;
} PGEventResultDestroy;

typedef int (*PGEventProc)(PGEventId, void *, void *);

typedef struct pq_event {
  struct pq_event *next;
  PGEventProc proc;
  void *pass;
  void *data;
  int initialized;
  char name[];
} pq_event;

typedef void (*PQnoticeReceiver)(void *, const PGresult *);
typedef void (*PQnoticeProcessor)(void *, const char *);

typedef struct {
  PQnoticeReceiver receiver;
  void *receiver_data;
  PQnoticeProcessor processor;
  void *processor_data;
} pq_notices;

struct pg_conn {
#ifdef ZIRAN_LIBPQ_ENGINE
  /* The provider calls RUN and keeps the connection in HANDLE, in this order. */
  zx_value run;
  int reserved;
  zx_value handle;
  /* The addresses of these stand for objects that a ZX program cannot read. */
  char ssl, gss;
  struct pq_text *texts;
  const char *const *ssl_names;
  FILE *trace;
  /* What the functions below need from the provider. Only connections have these, so a
   * program that makes none does not need the provider. */
  char *(*error)(const PGconn *conn);
  void (*watch)(PGconn *conn);
  void (*disconnect)(PGconn *conn);
#endif
  pq_event *events;
  pq_notices notices;
};

typedef enum {
  PGRES_EMPTY_QUERY,
  PGRES_COMMAND_OK,
  PGRES_TUPLES_OK,
  PGRES_COPY_OUT,
  PGRES_COPY_IN,
  PGRES_BAD_RESPONSE,
  PGRES_NONFATAL_ERROR,
  PGRES_FATAL_ERROR,
  PGRES_COPY_BOTH,
  PGRES_SINGLE_TUPLE,
  PGRES_PIPELINE_SYNC,
  PGRES_PIPELINE_ABORTED,
  PGRES_TUPLES_CHUNK
} ExecStatusType;

#define PG_COPYRES_ATTRS 1
#define PG_COPYRES_TUPLES 2
#define PG_COPYRES_EVENTS 4
#define PG_COPYRES_NOTICEHOOKS 8

typedef struct pgresAttDesc {
  char *name;
  Oid tableid;
  int columnid, format;
  Oid typid;
  int typlen, atttypmod;
} PGresAttDesc;

typedef struct pq_block {
  struct pq_block *next;
  void *data;
} pq_block;

typedef struct {
  char *value;
  int len;
} pq_cell;

#define PG_DIAG_SEVERITY 'S'
#define PG_DIAG_SEVERITY_NONLOCALIZED 'V'
#define PG_DIAG_SQLSTATE 'C'
#define PG_DIAG_MESSAGE_PRIMARY 'M'
#define PG_DIAG_MESSAGE_DETAIL 'D'
#define PG_DIAG_MESSAGE_HINT 'H'
#define PG_DIAG_STATEMENT_POSITION 'P'
#define PG_DIAG_INTERNAL_POSITION 'p'
#define PG_DIAG_INTERNAL_QUERY 'q'
#define PG_DIAG_CONTEXT 'W'
#define PG_DIAG_SCHEMA_NAME 's'
#define PG_DIAG_TABLE_NAME 't'
#define PG_DIAG_COLUMN_NAME 'c'
#define PG_DIAG_DATATYPE_NAME 'd'
#define PG_DIAG_CONSTRAINT_NAME 'n'
#define PG_DIAG_SOURCE_FILE 'F'
#define PG_DIAG_SOURCE_LINE 'L'
#define PG_DIAG_SOURCE_FUNCTION 'R'

typedef struct {
  Oid typid;
} PGresParamDesc;

typedef struct pgMessageField {
  struct pgMessageField *next;
  char code;
  char contents[];
} PGMessageField;

struct pg_result {
  pq_event *events;
  char cmdStatus[64];
  int numParameters;
  PGresParamDesc *paramDescs;
  char *errMsg;
  char *errQuery;
  int client_encoding;
  PGMessageField *errFields;
  char **messages;
  pq_notices notices;
  ExecStatusType status;
  int fields, count, capacity, binary;
  PGresAttDesc *attrs;
  pq_cell **rows;
  pq_block *blocks;
  size_t bytes;
  char empty[1];
};

static inline ExecStatusType PQresultStatus(const PGresult *r) {
  return r ? r->status : PGRES_FATAL_ERROR;
}

static inline char *PQresultErrorMessage(const PGresult *r) {
  return r && r->errMsg ? r->errMsg : "";
}

static inline char *PQresultErrorField(const PGresult *r, int code) {
  for (PGMessageField *field = r ? r->errFields : NULL; field; field = field->next) {
    if (field->code == code) {
      return field->contents;
    }
  }
  return NULL;
}

static inline int PQnparams(const PGresult *r) {
  return r ? r->numParameters : 0;
}

static inline Oid PQparamtype(const PGresult *r, int index) {
  if (!r || index < 0 || index >= r->numParameters || !r->paramDescs) {
    return InvalidOid;
  }
  return r->paramDescs[index].typid;
}

static inline char *PQcmdStatus(PGresult *r) {
  return r ? r->cmdStatus : NULL;
}

static inline int pq_decimal(char c) {
  return c >= '0' && c <= '9';
}

static inline char *PQoidStatus(const PGresult *r) {
  static char oid[24];
  if (!r || strncmp(r->cmdStatus, "INSERT ", 7)) {
    return "";
  }
  size_t n = 0;
  while (n < sizeof(oid) - 1 && pq_decimal(r->cmdStatus[7 + n])) {
    oid[n] = r->cmdStatus[7 + n];
    n++;
  }
  oid[n] = 0;
  return oid;
}

static inline Oid PQoidValue(const PGresult *r) {
  if (!r || strncmp(r->cmdStatus, "INSERT ", 7) || !pq_decimal(r->cmdStatus[7])) {
    return InvalidOid;
  }
  char *end;
  unsigned long oid = strtoul(r->cmdStatus + 7, &end, 10);
  return *end == ' ' || !*end ? (Oid)oid : InvalidOid;
}

static inline char *PQcmdTuples(PGresult *r) {
  if (!r) {
    return "";
  }
  char *p = r->cmdStatus;
  if (!strncmp(p, "INSERT ", 7)) {
    p = strchr(p + 7, ' ');
    if (!p) {
      return "";
    }
    p++;
  } else if (!strncmp(p, "SELECT ", 7) || !strncmp(p, "DELETE ", 7) ||
             !strncmp(p, "UPDATE ", 7)) {
    p += 7;
  } else if (!strncmp(p, "FETCH ", 6) || !strncmp(p, "MERGE ", 6)) {
    p += 6;
  } else if (!strncmp(p, "MOVE ", 5) || !strncmp(p, "COPY ", 5)) {
    p += 5;
  } else {
    return "";
  }
  for (char *digit = p; *digit; digit++) {
    if (!pq_decimal(*digit)) {
      return "";
    }
  }
  return p;
}

static inline char *PQresStatus(ExecStatusType status) {
  switch (status) {
  case PGRES_EMPTY_QUERY:
    return "PGRES_EMPTY_QUERY";
  case PGRES_COMMAND_OK:
    return "PGRES_COMMAND_OK";
  case PGRES_TUPLES_OK:
    return "PGRES_TUPLES_OK";
  case PGRES_COPY_OUT:
    return "PGRES_COPY_OUT";
  case PGRES_COPY_IN:
    return "PGRES_COPY_IN";
  case PGRES_BAD_RESPONSE:
    return "PGRES_BAD_RESPONSE";
  case PGRES_NONFATAL_ERROR:
    return "PGRES_NONFATAL_ERROR";
  case PGRES_FATAL_ERROR:
    return "PGRES_FATAL_ERROR";
  case PGRES_COPY_BOTH:
    return "PGRES_COPY_BOTH";
  case PGRES_SINGLE_TUPLE:
    return "PGRES_SINGLE_TUPLE";
  case PGRES_PIPELINE_SYNC:
    return "PGRES_PIPELINE_SYNC";
  case PGRES_PIPELINE_ABORTED:
    return "PGRES_PIPELINE_ABORTED";
  case PGRES_TUPLES_CHUNK:
    return "PGRES_TUPLES_CHUNK";
  default:
    return "invalid ExecStatusType code";
  }
}

/* Keep every returned pointer valid until PQclear, including replaced values. */
static inline void *PQresultAlloc(PGresult *r, size_t n) {
  if (!r) {
    return NULL;
  }
  if (!n) {
    return r->empty;
  }
  if (n > (size_t)-1 - sizeof(pq_block) ||
      r->bytes > (size_t)-1 - sizeof(pq_block) - n) {
    return NULL;
  }
  pq_block *b = malloc(sizeof(pq_block));
  if (!b) {
    return NULL;
  }
  b->data = malloc(n);
  if (!b->data) {
    free(b);
    return NULL;
  }
  b->next = r->blocks;
  r->blocks = b;
  r->bytes += sizeof(pq_block) + n;
  return b->data;
}

static inline size_t PQresultMemorySize(const PGresult *r) {
  return r ? r->bytes : 0;
}

static inline void PQclear(PGresult *r) {
  if (!r) {
    return;
  }
  for (pq_event *e = r->events; e; e = e->next) {
    if (e->initialized) {
      PGEventResultDestroy info = {r};
      e->proc(PGEVT_RESULTDESTROY, &info, e->pass);
    }
  }
  while (r->blocks) {
    pq_block *b = r->blocks;
    r->blocks = b->next;
    free(b->data);
    free(b);
  }
  free(r->rows);
  free(r);
}

/* Snapshot the registrations before dispatch. Instance data belongs to each
   individual result and is established by the callback. */
static inline int pq_snapshot_events(PGresult *r, const pq_event *src) {
  pq_event **tail = &r->events;
  for (; src; src = src->next) {
    size_t size = sizeof(pq_event) + strlen(src->name) + 1;
    pq_event *e = PQresultAlloc(r, size);
    if (!e) {
      return 0;
    }
    e->next = NULL;
    e->proc = src->proc;
    e->pass = src->pass;
    e->data = NULL;
    e->initialized = 0;
    strcpy(e->name, src->name);
    *tail = e;
    tail = &e->next;
  }
  return 1;
}

static inline PGresult *PQmakeEmptyPGresult(PGconn *conn, ExecStatusType status) {
  PGresult *r = calloc(1, sizeof(PGresult));
  if (r) {
    r->status = status;
    r->bytes = sizeof(PGresult);
    if (conn) {
      r->notices = conn->notices;
    }
#ifdef ZIRAN_LIBPQ_ENGINE
    if (conn && conn->error &&
        (status == PGRES_BAD_RESPONSE || status == PGRES_NONFATAL_ERROR ||
         status == PGRES_FATAL_ERROR || status == PGRES_PIPELINE_SYNC ||
         status == PGRES_PIPELINE_ABORTED)) {
      const char *message = conn->error(conn);
      r->errMsg = PQresultAlloc(r, strlen(message) + 1);
      if (r->errMsg) {
        strcpy(r->errMsg, message);
      }
    }
#endif
    if (conn && !pq_snapshot_events(r, conn->events)) {
      PQclear(r);
      return NULL;
    }
  }
  return r;
}

static inline int PQsetResultAttrs(PGresult *r, int n, PGresAttDesc *attrs) {
  if (!r || r->fields) {
    return 0;
  }
  if (n <= 0 || !attrs) {
    return 1;
  }
  if ((size_t)n > (size_t)-1 / sizeof(PGresAttDesc)) {
    return 0;
  }
  PGresAttDesc *a = PQresultAlloc(r, n * sizeof(PGresAttDesc));
  if (!a) {
    return 0;
  }
  memcpy(a, attrs, n * sizeof(PGresAttDesc));
  int binary = 1;
  for (int i = 0; i < n; i++) {
    if (!a[i].format) {
      binary = 0;
    }
    if (!attrs[i].name) {
      a[i].name = r->empty;
      continue;
    }
    size_t size = strlen(attrs[i].name) + 1;
    a[i].name = PQresultAlloc(r, size);
    if (!a[i].name) {
      return 0;
    }
    memcpy(a[i].name, attrs[i].name, size);
  }
  r->attrs = a;
  r->fields = n;
  r->binary = binary;
  return 1;
}

static inline int PQnfields(const PGresult *r) {
  return r ? r->fields : 0;
}

static inline int PQntuples(const PGresult *r) {
  return r ? r->count : 0;
}

static inline int PQbinaryTuples(const PGresult *r) {
  return r ? r->binary : 0;
}

static inline int pq_valid_field(const PGresult *r, int f) {
  return r && f >= 0 && f < r->fields;
}

static inline char *PQfname(const PGresult *r, int f) {
  return pq_valid_field(r, f) ? r->attrs[f].name : 0;
}

static inline Oid PQftable(const PGresult *r, int f) {
  return pq_valid_field(r, f) ? r->attrs[f].tableid : 0;
}

static inline int PQftablecol(const PGresult *r, int f) {
  return pq_valid_field(r, f) ? r->attrs[f].columnid : 0;
}

static inline int PQfformat(const PGresult *r, int f) {
  return pq_valid_field(r, f) ? r->attrs[f].format : 0;
}

static inline Oid PQftype(const PGresult *r, int f) {
  return pq_valid_field(r, f) ? r->attrs[f].typid : 0;
}

static inline int PQfsize(const PGresult *r, int f) {
  return pq_valid_field(r, f) ? r->attrs[f].typlen : 0;
}

static inline int PQfmod(const PGresult *r, int f) {
  return pq_valid_field(r, f) ? r->attrs[f].atttypmod : 0;
}

static inline int PQfnumber(const PGresult *r, const char *name) {
  if (!r || !name || !*name) {
    return -1;
  }
  for (int i = 0; i < r->fields; i++) {
    const char *s = name, *field = r->attrs[i].name;
    int quoted = 0, match = 1;
    while (*s) {
      char c = *s++;
      if (c == '"') {
        if (quoted && *s == '"') {
          s++;
        } else {
          quoted = !quoted;
          continue;
        }
      } else if (!quoted && c >= 'A' && c <= 'Z') {
        c += 'a' - 'A';
      }
      if (*field != c) {
        match = 0;
        break;
      }
      field++;
    }
    if (match && !*field) {
      return i;
    }
  }
  return -1;
}

static inline int pq_append_row(PGresult *r) {
  if (r->count == r->capacity) {
    if (r->capacity > INT_MAX / 2) {
      return 0;
    }
    int cap = r->capacity ? r->capacity * 2 : 8;
    if ((size_t)cap > ((size_t)-1 - r->bytes) / sizeof(pq_cell *)) {
      return 0;
    }
    pq_cell **rows = realloc(r->rows, cap * sizeof(pq_cell *));
    if (!rows) {
      return 0;
    }
    r->rows = rows;
    r->bytes += (cap - r->capacity) * sizeof(pq_cell *);
    r->capacity = cap;
  }
  pq_cell *row = PQresultAlloc(r, r->fields * sizeof(pq_cell));
  if (!row) {
    return 0;
  }
  for (int i = 0; i < r->fields; i++) {
    row[i].value = r->empty;
    row[i].len = -1;
  }
  r->rows[r->count++] = row;
  return 1;
}

static inline int PQsetvalue(PGresult *r, int t, int f, char *value, int len) {
  if (!pq_valid_field(r, f) || t < 0 || t > r->count) {
    return 0;
  }
  if (t == r->count && !pq_append_row(r)) {
    return 0;
  }
  char *data = r->empty;
  if (!value || len == -1) {
    len = -1;
  } else if (len <= 0) {
    len = 0;
  } else {
    data = PQresultAlloc(r, (size_t)len + 1);
    if (!data) {
      return 0;
    }
    memcpy(data, value, len);
    data[len] = 0;
  }
  pq_cell *cell = &r->rows[t][f];
  cell->value = data;
  cell->len = len;
  return 1;
}

static inline const pq_cell *pq_get_cell(const PGresult *r, int t, int f) {
  if (!pq_valid_field(r, f) || t < 0 || t >= r->count) {
    return NULL;
  }
  return &r->rows[t][f];
}

static inline char *PQgetvalue(const PGresult *r, int t, int f) {
  const pq_cell *c = pq_get_cell(r, t, f);
  return c ? c->value : NULL;
}

static inline int PQgetlength(const PGresult *r, int t, int f) {
  const pq_cell *c = pq_get_cell(r, t, f);
  return c && c->len > 0 ? c->len : 0;
}

static inline int PQgetisnull(const PGresult *r, int t, int f) {
  const pq_cell *c = pq_get_cell(r, t, f);
  return !c || c->len == -1;
}

static inline PGresult *PQcopyResult(const PGresult *src, int flags) {
  if (!src) {
    return NULL;
  }
  PGresult *r = PQmakeEmptyPGresult(NULL, PGRES_TUPLES_OK);
  if (!r) {
    return NULL;
  }
  strcpy(r->cmdStatus, src->cmdStatus);
  if ((flags & (PG_COPYRES_ATTRS | PG_COPYRES_TUPLES)) &&
      !PQsetResultAttrs(r, src->fields, src->attrs)) {
    PQclear(r);
    return NULL;
  }
  if (flags & PG_COPYRES_TUPLES) {
    for (int t = 0; t < src->count; t++) {
      for (int f = 0; f < src->fields; f++) {
        const pq_cell *c = &src->rows[t][f];
        if (!PQsetvalue(r, t, f, c->value, c->len)) {
          PQclear(r);
          return NULL;
        }
      }
    }
  }
  if (flags & PG_COPYRES_NOTICEHOOKS) {
    r->notices = src->notices;
  }
  if (flags & PG_COPYRES_EVENTS) {
    if (!pq_snapshot_events(r, src->events)) {
      PQclear(r);
      return NULL;
    }
    const pq_event *source = src->events;
    for (pq_event *e = r->events; e; e = e->next) {
      if (source->initialized) {
        PGEventResultCopy info = {src, r};
        e->initialized = e->proc(PGEVT_RESULTCOPY, &info, e->pass) != 0;
      }
      source = source->next;
    }
  }
  return r;
}

static inline void PQfinish(PGconn *conn) {
  if (!conn) {
    return;
  }
#ifdef ZIRAN_LIBPQ_ENGINE
  if (conn->disconnect) {
    conn->disconnect(conn);
  }
#endif
  for (pq_event *e = conn->events; e; e = e->next) {
    PGEventConnDestroy info = {conn};
    e->proc(PGEVT_CONNDESTROY, &info, e->pass);
  }
  while (conn->events) {
    pq_event *e = conn->events;
    conn->events = e->next;
    free(e);
  }
  free(conn);
}

#include "diagnostic.h"
#include "print.h"
#include "libpq-events.h"
#ifdef ZIRAN_LIBPQ_ENGINE
#include "engine.h"
#endif
#endif
