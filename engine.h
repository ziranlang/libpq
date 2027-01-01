#ifndef ZIRAN_LIBPQ_ENGINE_H
#define ZIRAN_LIBPQ_ENGINE_H

/* Connections to a PostgreSQL server. Included by libpq-fe.h in a ZX image, after the
 * results, which are the same with and without a server. */
#include <limits.h>
#include <signal.h>
#include "../sql/call.h"
#include "engine_ops.h"

/* The provider reads and writes these records in place. */
#define ZP_LAYOUT(name, record, own)                                                   \
  typedef char zp_layout_##name[sizeof(record) == sizeof(own) ? 1 : -1];
ZP_LAYOUT(attribute, PGresAttDesc, ZpAttribute)
ZP_LAYOUT(cell, pq_cell, ZpCell)
ZP_LAYOUT(option, PQconninfoOption, ZpOption)
#undef ZP_LAYOUT
typedef char zp_result_room[sizeof(PGresult) <= ZP_RESULT_ROOM ? 1 : -1];

typedef enum {
  CONNECTION_OK,
  CONNECTION_BAD,
  CONNECTION_STARTED,
  CONNECTION_MADE,
  CONNECTION_AWAITING_RESPONSE,
  CONNECTION_AUTH_OK,
  CONNECTION_SETENV,
  CONNECTION_SSL_STARTUP,
  CONNECTION_NEEDED,
  CONNECTION_CHECK_WRITABLE,
  CONNECTION_CONSUME,
  CONNECTION_GSS_STARTUP,
  CONNECTION_CHECK_TARGET,
  CONNECTION_CHECK_STANDBY,
  CONNECTION_ALLOCATED
} ConnStatusType;

typedef enum {
  PGRES_POLLING_FAILED,
  PGRES_POLLING_READING,
  PGRES_POLLING_WRITING,
  PGRES_POLLING_OK,
  PGRES_POLLING_ACTIVE
} PostgresPollingStatusType;

typedef enum {
  PQTRANS_IDLE,
  PQTRANS_ACTIVE,
  PQTRANS_INTRANS,
  PQTRANS_INERROR,
  PQTRANS_UNKNOWN
} PGTransactionStatusType;

typedef enum { PQPING_OK, PQPING_REJECT, PQPING_NO_RESPONSE, PQPING_NO_ATTEMPT } PGPing;

typedef enum { PQ_PIPELINE_OFF, PQ_PIPELINE_ON, PQ_PIPELINE_ABORTED } PGpipelineStatus;

#define LIBPQ_HAS_PIPELINING 1
#define LIBPQ_HAS_TRACE_FLAGS 1
#define LIBPQ_HAS_SSL_LIBRARY_DETECTION 1
#define LIBPQ_HAS_ASYNC_CANCEL 1
#define LIBPQ_HAS_CHANGE_PASSWORD 1
#define LIBPQ_HAS_CHUNK_MODE 1
#define LIBPQ_HAS_CLOSE_PREPARED 1
#define LIBPQ_HAS_SEND_PIPELINE_SYNC 1
#define LIBPQ_HAS_SOCKET_POLL 1
#define PQTRACE_SUPPRESS_TIMESTAMPS 1
#define PQTRACE_REGRESS_MODE 2
#define PQ_QUERY_PARAM_MAX_LIMIT 65535
#define PQnoPasswordSupplied "fe_sendauth: no password supplied\n"

typedef int64_t pg_int64;
typedef int64_t pg_usec_time_t;

typedef struct pgNotify {
  char *relname;
  int be_pid;
  char *extra;
  struct pgNotify *next;
} PGnotify;

typedef struct {
  int len, isint;

  union {
    int *ptr;
    int integer;
  } u;
} PQArgBlock;

typedef struct pg_cancel {
  zx_value handle;
} PGcancel;

typedef struct pg_cancel_conn {
  zx_value handle;
  char *error;
} PGcancelConn;

typedef void (*pgthreadlock_t)(int);
typedef int (*PQsslKeyPassHook_OpenSSL_type)(char *, int, PGconn *);
typedef void (*pqsigfunc)(int);

/* The last text of each function that lends one. */
typedef struct pq_text {
  struct pq_text *next;
  int function;
  char *value;
  char name[];
} pq_text;

#define ZP_HANDLE(c) ((c) ? ZSQL_ADDRESS(&(c)->handle) : 0)

static inline int64_t pq_call(int operation, int64_t *at) {
  return zsql_native(zxv_native("libpq.engine"), operation, at);
}

static inline void pq_trace_write(FILE *file, int64_t address) {
  char *text = ZSQL_POINTER(char *, address);
  if (text) {
    fwrite(text, 1, strlen(text), file);
    fflush(file);
    free(text);
  }
}

static inline void pq_trace_lines(const PGconn *c) {
  int64_t at[ZP_SLOTS] = {ZP_HANDLE(c), ZP_TRACE_READ};
  pq_trace_write(c->trace, pq_call(ZP_OP_TRACE, at));
}

/* What a connection knows for the next text to escape. */
enum {
  ZP_ESCAPE_UNKNOWN, /* Something else happened since the last one. */
  ZP_ESCAPE_QUOTES,
  ZP_ESCAPE_NO_BACKSLASHES,
  ZP_ESCAPE_BACKSLASHES
};

static inline void pq_happened(const PGconn *c) {
  if (c) {
    ((PGconn *)c)->escape = ZP_ESCAPE_UNKNOWN;
  }
}

/* An operation of a connection, which can add lines to its trace and run functions of
 * the program that work with the connection too. */
#define pq_engine(c, operation, at)                                                    \
  (pq_happened(c), (at)[0] = ZP_HANDLE(c), pq_call(operation, at), pq_happened(c),     \
   (c) && (c)->trace ? pq_trace_lines(c) : (void)0, (at)[0])

static inline int64_t pq_number(const PGconn *c, int function) {
  int64_t at[ZP_SLOTS] = {0, function};
  return pq_engine(c, ZP_OP_NUMBER, at);
}

static inline int64_t pq_setting(PGconn *c, int function, int64_t value) {
  int64_t at[ZP_SLOTS] = {0, function, value};
  return pq_engine(c, ZP_OP_SETTING, at);
}

static inline int64_t pq_command(PGconn *c, int function, const char *text) {
  int64_t at[ZP_SLOTS] = {0, function, ZSQL_ADDRESS(text)};
  return pq_engine(c, ZP_OP_COMMAND, at);
}

/* A text stays valid until the same call gives another one. */
static inline char *pq_borrow(const PGconn *c, int function, const char *name) {
  static pq_text *unconnected;
  pq_text **list = c ? &((PGconn *)c)->texts : &unconnected, *t = *list;
  int64_t at[ZP_SLOTS] = {0, function, ZSQL_ADDRESS(name)};
  char *value = ZSQL_POINTER(char *, pq_engine(c, ZP_OP_TEXT, at));
  const char *key = name ? name : "";
  while (t && (t->function != function || strcmp(t->name, key))) {
    t = t->next;
  }
  if (!t) {
    t = calloc(1, sizeof(pq_text) + strlen(key) + 1);
    if (!t) {
      free(value);
      return NULL;
    }
    t->function = function;
    strcpy(t->name, key);
    t->next = *list;
    *list = t;
  }
  if (value && t->value && !strcmp(value, t->value)) {
    free(value);
  } else {
    free(t->value);
    t->value = value;
  }
  return t->value;
}

/* ---- results ---- */

/* Complete a record of the provider, which has room for the PGresult in front. */
static inline PGresult *pq_result(PGconn *c, int64_t address) {
  PGresult *r = ZSQL_POINTER(PGresult *, address);
  const ZpResult *in = ZSQL_POINTER(const ZpResult *, address + ZP_RESULT_ROOM);
  if (!r) {
    return NULL;
  }
  r->rows = ZSQL_POINTER(pq_cell **, in->rows);
  r->lent = 1;
  r->attrs = ZSQL_POINTER(PGresAttDesc *, in->attributes);
  r->paramDescs = ZSQL_POINTER(PGresParamDesc *, in->parameters);
  r->errMsg = ZSQL_POINTER(char *, in->message);
  r->messages = ZSQL_POINTER(char **, in->messages);
  r->errFields = ZSQL_POINTER(PGMessageField *, in->fields);
  r->status = (ExecStatusType)in->status;
  r->fields = in->columns;
  r->count = r->capacity = in->count;
  r->binary = in->binary;
  r->numParameters = in->parameter_count;
  r->bytes = (size_t)in->size;
  memcpy(r->cmdStatus, in->command, sizeof(r->cmdStatus));
  if (c->noticed) {
    r->notices = c->notices;
  }
  return r;
}

/* What an operation with a PGresult returned. */
static inline PGresult *pq_take(PGconn *c, int64_t *at) {
  return at[2] ? ZSQL_POINTER(PGresult *, at[2]) : pq_result(c, at[1]);
}

static inline PGresult *pq_result_of(PGconn *c, int function, const char *text,
                                     const char *second) {
  int64_t at[ZP_SLOTS] = {0, function, ZSQL_ADDRESS(text), ZSQL_ADDRESS(second)};
  pq_engine(c, ZP_OP_RESULT, at);
  return pq_take(c, at);
}

/* The provider calls this for notices, and for events once a program asks for them. */
static void pq_connection_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  PGconn *c = ZSQL_POINTER(PGconn *, at[0]);
  if (at[1] == ZP_EVENT_NOTICE) {
    PGresult *r = pq_result(c, at[2]);
    if (r) {
      r->notices = c->notices;
      c->notices.receiver(c->notices.receiver_data, r);
      PQclear(r);
    }
  } else if (at[1] == ZP_EVENT_CREATED) {
    PGresult *r = pq_result(c, at[2]);
    if (r) {
      pq_snapshot_events(r, c->events);
      PQfireResultCreateEvents(c, r);
    }
    at[2] = ZSQL_ADDRESS(r);
  } else if (at[1] == ZP_EVENT_DROPPED) {
    PQclear(ZSQL_POINTER(PGresult *, at[2]));
  } else if (at[1] == ZP_EVENT_RESET) {
    for (pq_event *e = c->events; e; e = e->next) {
      PGEventConnReset info = {c};
      e->proc(PGEVT_CONNRESET, &info, e->pass);
    }
  }
}

static void pq_watch(PGconn *c) {
  int64_t at[ZP_SLOTS] = {0};
  pq_engine(c, ZP_OP_WATCH, at);
}

/* ---- notices ---- */

static void pq_default_receiver(void *data, const PGresult *r) {
  (void)data;
  if (r->notices.processor) {
    r->notices.processor(r->notices.processor_data, PQresultErrorMessage(r));
  }
}

static void pq_default_processor(void *data, const char *message) {
  (void)data;
  fprintf(stderr, "%s", message);
}

static inline PQnoticeReceiver
PQsetNoticeReceiver(PGconn *conn, PQnoticeReceiver receiver, void *data) {
  PQnoticeReceiver old = conn ? conn->notices.receiver : NULL;
  if (conn) {
    conn->noticed = 1;
  }
  if (conn && receiver) {
    conn->notices.receiver = receiver;
    conn->notices.receiver_data = data;
  }
  return old;
}

static inline PQnoticeProcessor
PQsetNoticeProcessor(PGconn *conn, PQnoticeProcessor processor, void *data) {
  PQnoticeProcessor old = conn ? conn->notices.processor : NULL;
  if (conn) {
    conn->noticed = 1;
  }
  if (conn && processor) {
    conn->notices.processor = processor;
    conn->notices.processor_data = data;
  }
  return old;
}

/* ---- connections ---- */

static void pq_disconnect(PGconn *conn);

static char *pq_error(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQerrorMessage, NULL);
}

static inline PGconn *pq_connect(int function, int64_t *at) {
  PGconn *c = calloc(1, sizeof(PGconn));
  if (!c) {
    return NULL;
  }
  c->run = zxv_callback(pq_connection_run);
  c->notices.receiver = pq_default_receiver;
  c->notices.processor = pq_default_processor;
  c->error = pq_error;
  c->watch = pq_watch;
  c->disconnect = pq_disconnect;
  at[0] = ZSQL_ADDRESS(c);
  at[1] = function;
  pq_call(ZP_OP_CONNECT, at);
  if (!at[1]) {
    free(c);
    c = NULL;
  }
  return c;
}

static inline PGconn *PQconnectdb(const char *conninfo) {
  int64_t at[ZP_SLOTS] = {0, 0, ZSQL_ADDRESS(conninfo)};
  return pq_connect(ZP_PQconnectdb, at);
}

static inline PGconn *PQconnectStart(const char *conninfo) {
  int64_t at[ZP_SLOTS] = {0, 0, ZSQL_ADDRESS(conninfo)};
  return pq_connect(ZP_PQconnectStart, at);
}

static inline PGconn *PQconnectdbParams(const char *const *keywords,
                                        const char *const *values, int expand_dbname) {
  int64_t at[ZP_SLOTS] = {0, 0, ZSQL_ADDRESS(keywords), ZSQL_ADDRESS(values),
                          expand_dbname};
  return pq_connect(ZP_PQconnectdbParams, at);
}

static inline PGconn *PQconnectStartParams(const char *const *keywords,
                                           const char *const *values,
                                           int expand_dbname) {
  int64_t at[ZP_SLOTS] = {0, 0, ZSQL_ADDRESS(keywords), ZSQL_ADDRESS(values),
                          expand_dbname};
  return pq_connect(ZP_PQconnectStartParams, at);
}

static inline PGconn *PQsetdbLogin(const char *host, const char *port,
                                   const char *options, const char *tty,
                                   const char *dbname, const char *login,
                                   const char *password) {
  int64_t at[ZP_SLOTS] = {0,
                          0,
                          ZSQL_ADDRESS(host),
                          ZSQL_ADDRESS(port),
                          ZSQL_ADDRESS(options),
                          ZSQL_ADDRESS(tty),
                          ZSQL_ADDRESS(dbname),
                          ZSQL_ADDRESS(login),
                          ZSQL_ADDRESS(password)};
  return pq_connect(ZP_PQsetdbLogin, at);
}

#define PQsetdb(host, port, options, tty, dbname)                                      \
  PQsetdbLogin(host, port, options, tty, dbname, NULL, NULL)

static inline PGPing PQping(const char *conninfo) {
  int64_t at[ZP_SLOTS] = {ZSQL_ADDRESS(conninfo)};
  return (PGPing)pq_call(ZP_OP_PING, at);
}

static inline PGPing PQpingParams(const char *const *keywords,
                                  const char *const *values, int expand_dbname) {
  int64_t at[ZP_SLOTS] = {0, ZSQL_ADDRESS(keywords), ZSQL_ADDRESS(values),
                          expand_dbname};
  return (PGPing)pq_call(ZP_OP_PING, at);
}

/* The first part of PQfinish. The events and the PGconn follow. */
static void pq_disconnect(PGconn *conn) {
  int64_t at[ZP_SLOTS] = {ZP_HANDLE(conn)};
  pq_trace_write(conn->trace, pq_call(ZP_OP_FINISH, at));
  conn->trace = NULL;
  while (conn->texts) {
    pq_text *t = conn->texts;
    conn->texts = t->next;
    free(t->value);
    free(t);
  }
  free((void *)conn->ssl_names);
  conn->ssl_names = NULL;
}

static inline PostgresPollingStatusType PQconnectPoll(PGconn *conn) {
  return (PostgresPollingStatusType)pq_number(conn, ZP_PQconnectPoll);
}

static inline void PQreset(PGconn *conn) {
  pq_number(conn, ZP_PQreset);
}

static inline int PQresetStart(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQresetStart);
}

static inline PostgresPollingStatusType PQresetPoll(PGconn *conn) {
  return (PostgresPollingStatusType)pq_number(conn, ZP_PQresetPoll);
}

static inline PQconninfoOption *PQconninfo(PGconn *conn) {
  int64_t at[ZP_SLOTS] = {0};
  return ZSQL_POINTER(PQconninfoOption *, pq_engine(conn, ZP_OP_OPTIONS, at));
}

static inline char *PQdb(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQdb, NULL);
}

static inline char *PQuser(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQuser, NULL);
}

static inline char *PQpass(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQpass, NULL);
}

static inline char *PQhost(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQhost, NULL);
}

static inline char *PQhostaddr(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQhostaddr, NULL);
}

static inline char *PQport(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQport, NULL);
}

static inline char *PQtty(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQtty, NULL);
}

static inline char *PQoptions(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQoptions, NULL);
}

static inline char *PQerrorMessage(const PGconn *conn) {
  return pq_borrow(conn, ZP_PQerrorMessage, NULL);
}

static inline const char *PQparameterStatus(const PGconn *conn, const char *name) {
  return name ? pq_borrow(conn, ZP_PQparameterStatus, name) : NULL;
}

static inline ConnStatusType PQstatus(const PGconn *conn) {
  return (ConnStatusType)pq_number(conn, ZP_PQstatus);
}

static inline PGTransactionStatusType PQtransactionStatus(const PGconn *conn) {
  return (PGTransactionStatusType)pq_number(conn, ZP_PQtransactionStatus);
}

static inline int PQprotocolVersion(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQprotocolVersion);
}

static inline int PQserverVersion(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQserverVersion);
}

static inline int PQsocket(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQsocket);
}

static inline int PQbackendPID(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQbackendPID);
}

static inline PGpipelineStatus PQpipelineStatus(const PGconn *conn) {
  return (PGpipelineStatus)pq_number(conn, ZP_PQpipelineStatus);
}

static inline int PQconnectionNeedsPassword(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQconnectionNeedsPassword);
}

static inline int PQconnectionUsedPassword(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQconnectionUsedPassword);
}

static inline int PQconnectionUsedGSSAPI(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQconnectionUsedGSSAPI);
}

static inline int PQclientEncoding(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQclientEncoding);
}

static inline int PQsetClientEncoding(PGconn *conn, const char *encoding) {
  return (int)pq_command(conn, ZP_PQsetClientEncoding, encoding);
}

static inline PGVerbosity PQsetErrorVerbosity(PGconn *conn, PGVerbosity verbosity) {
  return (PGVerbosity)pq_setting(conn, ZP_PQsetErrorVerbosity, verbosity);
}

static inline PGContextVisibility
PQsetErrorContextVisibility(PGconn *conn, PGContextVisibility context) {
  return (PGContextVisibility)pq_setting(conn, ZP_PQsetErrorContextVisibility, context);
}

static inline int PQisthreadsafe(void) {
  return (int)pq_number(NULL, ZP_PQisthreadsafe);
}

/* ---- encryption ---- */

static inline int PQsslInUse(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQsslInUse);
}

static inline const char *PQsslAttribute(PGconn *conn, const char *name) {
  return name ? pq_borrow(conn, ZP_PQsslAttribute, name) : NULL;
}

static inline const char *const *PQsslAttributeNames(PGconn *conn) {
  static const char *const *unconnected;
  const char *const **slot = conn ? &conn->ssl_names : &unconnected;
  int64_t at[ZP_SLOTS] = {0};
  const char *const *names =
      ZSQL_POINTER(const char *const *, pq_engine(conn, ZP_OP_SSL_NAMES, at));
  if (*slot && names && !(*slot)[0] == !names[0]) {
    free((void *)names);
  } else {
    free((void *)*slot);
    *slot = names;
  }
  return *slot;
}

/* A pointer that is only good to compare, because OpenSSL is outside the program. */
static inline void *PQsslStruct(PGconn *conn, const char *name) {
  int64_t at[ZP_SLOTS] = {0, ZP_PQsslStruct, ZSQL_ADDRESS(name)};
  return conn && name && pq_engine(conn, ZP_OP_NUMBER, at) ? &conn->ssl : NULL;
}

static inline void *PQgetssl(PGconn *conn) {
  return conn && pq_number(conn, ZP_PQgetssl) ? &conn->ssl : NULL;
}

static inline void PQinitOpenSSL(int ssl, int crypto) {
  int64_t at[ZP_SLOTS] = {0, ZP_PQinitOpenSSL, ssl, crypto};
  pq_call(ZP_OP_NUMBER, at);
}

static inline void PQinitSSL(int ssl) {
  int64_t at[ZP_SLOTS] = {0, ZP_PQinitSSL, ssl};
  pq_call(ZP_OP_NUMBER, at);
}

static inline int PQgssEncInUse(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQgssEncInUse);
}

static inline void *PQgetgssctx(PGconn *conn) {
  return conn && pq_number(conn, ZP_PQgetgssctx) ? &conn->gss : NULL;
}

/* ---- hooks ---- */

static zx_value pq_hook_calls[ZP_HOOKS];
static pgthreadlock_t pq_lock;
static PQsslKeyPassHook_OpenSSL_type pq_key_hook;

static void pq_default_lock(int acquire) {
  (void)acquire;
}

static void pq_hook_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  if (at[1] == ZP_EVENT_LOCK) {
    pq_lock((int)at[2]);
  } else if (at[1] == ZP_EVENT_KEY) {
    at[2] = pq_key_hook(ZSQL_POINTER(char *, at[2]), (int)at[3],
                        ZSQL_POINTER(PGconn *, at[4]));
  }
}

static inline void pq_hook(int which, bool on) {
  pq_hook_calls[which] = zxv_callback(pq_hook_run);
  int64_t at[ZP_SLOTS] = {which, on ? ZSQL_ADDRESS(&pq_hook_calls[which]) : 0};
  pq_call(ZP_OP_HOOK, at);
}

static inline pgthreadlock_t PQregisterThreadLock(pgthreadlock_t handler) {
  pgthreadlock_t old = pq_lock ? pq_lock : pq_default_lock;
  pq_lock = handler ? handler : pq_default_lock;
  pq_hook(ZP_HOOK_LOCK, handler != NULL);
  return old;
}

static inline PQsslKeyPassHook_OpenSSL_type PQgetSSLKeyPassHook_OpenSSL(void) {
  return pq_key_hook;
}

static inline void PQsetSSLKeyPassHook_OpenSSL(PQsslKeyPassHook_OpenSSL_type hook) {
  pq_key_hook = hook;
  pq_hook(ZP_HOOK_KEY, hook != NULL);
}

static inline int PQdefaultSSLKeyPassHook_OpenSSL(char *buffer, int size,
                                                  PGconn *conn) {
  int64_t at[ZP_SLOTS] = {ZSQL_ADDRESS(buffer), size, ZP_HANDLE(conn)};
  return (int)pq_call(ZP_OP_KEY_PASSWORD, at);
}

/* ---- queries ---- */

static inline PGresult *PQexec(PGconn *conn, const char *query) {
  return pq_result_of(conn, ZP_PQexec, query, NULL);
}

/* The slots of the functions with parameters. */
static inline void pq_query(PGconn *c, int64_t *at, int function, const char *name,
                            const char *command, int count, const Oid *types) {
  at[1] = function;
  at[2] = ZSQL_ADDRESS(name);
  at[3] = ZSQL_ADDRESS(command);
  at[4] = count;
  at[5] = ZSQL_ADDRESS(types);
  pq_engine(c, ZP_OP_QUERY, at);
}

static inline PGresult *PQexecParams(PGconn *conn, const char *command, int count,
                                     const Oid *types, const char *const *values,
                                     const int *lengths, const int *formats,
                                     int result_format) {
  int64_t at[ZP_SLOTS] = {0,
                          0,
                          0,
                          0,
                          0,
                          0,
                          ZSQL_ADDRESS(values),
                          ZSQL_ADDRESS(lengths),
                          ZSQL_ADDRESS(formats),
                          result_format};
  pq_query(conn, at, ZP_PQexecParams, NULL, command, count, types);
  return pq_take(conn, at);
}

static inline PGresult *PQprepare(PGconn *conn, const char *name, const char *query,
                                  int count, const Oid *types) {
  int64_t at[ZP_SLOTS] = {0};
  pq_query(conn, at, ZP_PQprepare, name, query, count, types);
  return pq_take(conn, at);
}

static inline PGresult *PQexecPrepared(PGconn *conn, const char *name, int count,
                                       const char *const *values, const int *lengths,
                                       const int *formats, int result_format) {
  int64_t at[ZP_SLOTS] = {0,
                          0,
                          0,
                          0,
                          0,
                          0,
                          ZSQL_ADDRESS(values),
                          ZSQL_ADDRESS(lengths),
                          ZSQL_ADDRESS(formats),
                          result_format};
  pq_query(conn, at, ZP_PQexecPrepared, name, NULL, count, NULL);
  return pq_take(conn, at);
}

static inline int PQsendQuery(PGconn *conn, const char *query) {
  return (int)pq_command(conn, ZP_PQsendQuery, query);
}

static inline int PQsendQueryParams(PGconn *conn, const char *command, int count,
                                    const Oid *types, const char *const *values,
                                    const int *lengths, const int *formats,
                                    int result_format) {
  int64_t at[ZP_SLOTS] = {0,
                          0,
                          0,
                          0,
                          0,
                          0,
                          ZSQL_ADDRESS(values),
                          ZSQL_ADDRESS(lengths),
                          ZSQL_ADDRESS(formats),
                          result_format};
  pq_query(conn, at, ZP_PQsendQueryParams, NULL, command, count, types);
  return (int)at[0];
}

static inline int PQsendPrepare(PGconn *conn, const char *name, const char *query,
                                int count, const Oid *types) {
  int64_t at[ZP_SLOTS] = {0};
  pq_query(conn, at, ZP_PQsendPrepare, name, query, count, types);
  return (int)at[0];
}

static inline int PQsendQueryPrepared(PGconn *conn, const char *name, int count,
                                      const char *const *values, const int *lengths,
                                      const int *formats, int result_format) {
  int64_t at[ZP_SLOTS] = {0,
                          0,
                          0,
                          0,
                          0,
                          0,
                          ZSQL_ADDRESS(values),
                          ZSQL_ADDRESS(lengths),
                          ZSQL_ADDRESS(formats),
                          result_format};
  pq_query(conn, at, ZP_PQsendQueryPrepared, name, NULL, count, NULL);
  return (int)at[0];
}

static inline PGresult *PQgetResult(PGconn *conn) {
  return pq_result_of(conn, ZP_PQgetResult, NULL, NULL);
}

static inline PGresult *PQdescribePrepared(PGconn *conn, const char *name) {
  return pq_result_of(conn, ZP_PQdescribePrepared, name, NULL);
}

static inline PGresult *PQdescribePortal(PGconn *conn, const char *name) {
  return pq_result_of(conn, ZP_PQdescribePortal, name, NULL);
}

static inline PGresult *PQclosePrepared(PGconn *conn, const char *name) {
  return pq_result_of(conn, ZP_PQclosePrepared, name, NULL);
}

static inline PGresult *PQclosePortal(PGconn *conn, const char *name) {
  return pq_result_of(conn, ZP_PQclosePortal, name, NULL);
}

static inline int PQsendDescribePrepared(PGconn *conn, const char *name) {
  return (int)pq_command(conn, ZP_PQsendDescribePrepared, name);
}

static inline int PQsendDescribePortal(PGconn *conn, const char *name) {
  return (int)pq_command(conn, ZP_PQsendDescribePortal, name);
}

static inline int PQsendClosePrepared(PGconn *conn, const char *name) {
  return (int)pq_command(conn, ZP_PQsendClosePrepared, name);
}

static inline int PQsendClosePortal(PGconn *conn, const char *name) {
  return (int)pq_command(conn, ZP_PQsendClosePortal, name);
}

static inline PGresult *PQfn(PGconn *conn, int function, int *result, int *length,
                             int is_number, const PQArgBlock *arguments, int count) {
  int64_t at[ZP_SLOTS] = {0,
                          function,
                          ZSQL_ADDRESS(result),
                          ZSQL_ADDRESS(length),
                          is_number,
                          ZSQL_ADDRESS(arguments),
                          count};
  pq_engine(conn, ZP_OP_FUNCTION, at);
  return pq_take(conn, at);
}

/* ---- results that arrive over time ---- */

static inline int PQsetSingleRowMode(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQsetSingleRowMode);
}

static inline int PQsetChunkedRowsMode(PGconn *conn, int rows) {
  return (int)pq_setting(conn, ZP_PQsetChunkedRowsMode, rows);
}

static inline int PQisBusy(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQisBusy);
}

static inline int PQconsumeInput(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQconsumeInput);
}

static inline int PQflush(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQflush);
}

static inline int PQsetnonblocking(PGconn *conn, int on) {
  return (int)pq_setting(conn, ZP_PQsetnonblocking, on);
}

static inline int PQisnonblocking(const PGconn *conn) {
  return (int)pq_number(conn, ZP_PQisnonblocking);
}

static inline int PQenterPipelineMode(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQenterPipelineMode);
}

static inline int PQexitPipelineMode(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQexitPipelineMode);
}

static inline int PQpipelineSync(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQpipelineSync);
}

static inline int PQsendPipelineSync(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQsendPipelineSync);
}

static inline int PQsendFlushRequest(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQsendFlushRequest);
}

static inline int PQsocketPoll(int socket, int for_read, int for_write,
                               pg_usec_time_t end) {
  int64_t at[ZP_SLOTS] = {socket, for_read, for_write, end, 1};
  return (int)pq_call(ZP_OP_POLL, at);
}

static inline pg_usec_time_t PQgetCurrentTimeUSec(void) {
  int64_t at[ZP_SLOTS] = {0};
  return pq_call(ZP_OP_POLL, at);
}

/* Free with PQfreemem. */
static inline PGnotify *PQnotifies(PGconn *conn) {
  int64_t at[ZP_SLOTS] = {0};
  return ZSQL_POINTER(PGnotify *, pq_engine(conn, ZP_OP_NOTIFY, at));
}

static inline void PQfreeNotify(PGnotify *notify) {
  PQfreemem(notify);
}

/* ---- COPY ---- */

static inline int64_t pq_data(PGconn *c, int operation, int function, const void *data,
                              int size) {
  int64_t at[ZP_SLOTS] = {0, function, ZSQL_ADDRESS(data), size};
  return pq_engine(c, operation, at);
}

static inline int PQputCopyData(PGconn *conn, const char *data, int size) {
  return (int)pq_data(conn, ZP_OP_PUT, ZP_PQputCopyData, data, size);
}

static inline int PQputCopyEnd(PGconn *conn, const char *error) {
  return (int)pq_command(conn, ZP_PQputCopyEnd, error);
}

static inline int PQgetCopyData(PGconn *conn, char **buffer, int async) {
  int64_t at[ZP_SLOTS] = {0, ZP_PQgetCopyData, 0, async};
  pq_engine(conn, ZP_OP_GET, at);
  *buffer = ZSQL_POINTER(char *, at[1]);
  return (int)at[0];
}

static inline int PQgetline(PGconn *conn, char *buffer, int size) {
  return (int)pq_data(conn, ZP_OP_GET, ZP_PQgetline, buffer, size);
}

static inline int PQgetlineAsync(PGconn *conn, char *buffer, int size) {
  return (int)pq_data(conn, ZP_OP_GET, ZP_PQgetlineAsync, buffer, size);
}

static inline int PQputline(PGconn *conn, const char *text) {
  return (int)pq_command(conn, ZP_PQputline, text);
}

static inline int PQputnbytes(PGconn *conn, const char *data, int size) {
  return (int)pq_data(conn, ZP_OP_PUT, ZP_PQputnbytes, data, size);
}

static inline int PQendcopy(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQendcopy);
}

/* ---- quoting and passwords ---- */

/* Escape an ASCII text, which has the same form in every encoding. Returns -1 for a
 * text that only the library can escape. HOW knows what the server makes of a
 * backslash. */
static inline int64_t pq_escape_text(char *to, const char *from, size_t length,
                                     int how) {
  size_t size = 0;
  for (size_t i = 0; i < length && from[i]; i++) {
    unsigned char c = (unsigned char)from[i];
    if (c > 127 || (c == '\\' && how == ZP_ESCAPE_QUOTES)) {
      return -1;
    }
    if (c == '\'' || (c == '\\' && how == ZP_ESCAPE_BACKSLASHES)) {
      to[size++] = (char)c;
    }
    to[size++] = (char)c;
  }
  to[size] = '\0';
  return (int64_t)size;
}

/* What the SIZE of a text that the library escaped tells about the next one. */
static inline int pq_escape_learn(const char *from, size_t length, int64_t size) {
  int64_t plain = 0;
  int backslash = 0;
  for (size_t i = 0; i < length && from[i]; i++) {
    unsigned char c = (unsigned char)from[i];
    if (c > 127) {
      return ZP_ESCAPE_QUOTES;
    }
    plain += 1 + (c == '\'');
    backslash |= c == '\\';
  }
  return !backslash      ? ZP_ESCAPE_QUOTES
         : size == plain ? ZP_ESCAPE_NO_BACKSLASHES
                         : ZP_ESCAPE_BACKSLASHES;
}

static inline size_t PQescapeStringConn(PGconn *conn, char *to, const char *from,
                                        size_t length, int *error) {
  /* The library also clears the error of the connection, so it gets the first text. */
  int64_t size = conn && conn->escape != ZP_ESCAPE_UNKNOWN
                     ? pq_escape_text(to, from, length, conn->escape)
                     : -1;
  int64_t at[ZP_SLOTS] = {size, 0};
  if (size < 0) {
    at[1] = ZP_PQescapeStringConn;
    at[2] = ZSQL_ADDRESS(from);
    at[3] = (int64_t)length;
    at[4] = ZSQL_ADDRESS(to);
    pq_engine(conn, ZP_OP_ESCAPE, at);
    if (conn && !at[1]) {
      conn->escape = pq_escape_learn(from, length, at[0]);
    }
  }
  if (error) {
    *error = (int)at[1];
  }
  return (size_t)at[0];
}

static inline char *PQescapeLiteral(PGconn *conn, const char *text, size_t length) {
  int64_t at[ZP_SLOTS] = {0, ZP_PQescapeLiteral, ZSQL_ADDRESS(text), (int64_t)length};
  return ZSQL_POINTER(char *, pq_engine(conn, ZP_OP_ESCAPE, at));
}

static inline char *PQescapeIdentifier(PGconn *conn, const char *text, size_t length) {
  int64_t at[ZP_SLOTS] = {0, ZP_PQescapeIdentifier, ZSQL_ADDRESS(text),
                          (int64_t)length};
  return ZSQL_POINTER(char *, pq_engine(conn, ZP_OP_ESCAPE, at));
}

static inline unsigned char *PQescapeByteaConn(PGconn *conn, const unsigned char *from,
                                               size_t length, size_t *out_length) {
  int64_t at[ZP_SLOTS] = {0, ZP_PQescapeByteaConn, ZSQL_ADDRESS(from), (int64_t)length};
  pq_engine(conn, ZP_OP_ESCAPE, at);
  *out_length = (size_t)at[1];
  return ZSQL_POINTER(unsigned char *, at[0]);
}

static inline char *PQencryptPassword(const char *password, const char *user) {
  int64_t at[ZP_SLOTS] = {0, ZSQL_ADDRESS(password), ZSQL_ADDRESS(user)};
  return ZSQL_POINTER(char *, pq_call(ZP_OP_ENCRYPT, at));
}

static inline char *PQencryptPasswordConn(PGconn *conn, const char *password,
                                          const char *user, const char *algorithm) {
  int64_t at[ZP_SLOTS] = {0, ZSQL_ADDRESS(password), ZSQL_ADDRESS(user),
                          ZSQL_ADDRESS(algorithm), 1};
  return ZSQL_POINTER(char *, pq_engine(conn, ZP_OP_ENCRYPT, at));
}

static inline PGresult *PQchangePassword(PGconn *conn, const char *user,
                                         const char *password) {
  return pq_result_of(conn, ZP_PQchangePassword, user, password);
}

/* ---- cancelling ---- */

static inline int64_t pq_cancel(void *handle, int what) {
  int64_t at[ZP_SLOTS] = {ZSQL_ADDRESS(handle), what};
  return pq_call(ZP_OP_CANCEL, at);
}

/* Fill a new handle of SIZE bytes for the connection. */
static inline void *pq_cancel_new(PGconn *conn, int what, size_t size) {
  void *handle = calloc(1, size);
  if (handle) {
    int64_t at[ZP_SLOTS] = {ZSQL_ADDRESS(handle), what, ZP_HANDLE(conn)};
    pq_call(ZP_OP_CANCEL, at);
    if (!at[1]) {
      free(handle);
      handle = NULL;
    }
  }
  return handle;
}

static inline PGcancel *PQgetCancel(PGconn *conn) {
  return pq_cancel_new(conn, ZP_CANCEL_GET, sizeof(PGcancel));
}

static inline int PQcancel(PGcancel *cancel, char *error, int size) {
  int64_t at[ZP_SLOTS] = {ZSQL_ADDRESS(cancel), ZP_CANCEL_SEND, ZSQL_ADDRESS(error),
                          size};
  return (int)pq_call(ZP_OP_CANCEL, at);
}

static inline void PQfreeCancel(PGcancel *cancel) {
  if (cancel) {
    pq_cancel(cancel, ZP_CANCEL_FREE);
    free(cancel);
  }
}

static inline int PQrequestCancel(PGconn *conn) {
  return (int)pq_number(conn, ZP_PQrequestCancel);
}

static inline PGcancelConn *PQcancelCreate(PGconn *conn) {
  return pq_cancel_new(conn, ZP_CANCEL_CREATE, sizeof(PGcancelConn));
}

static inline int PQcancelBlocking(PGcancelConn *cancel) {
  return (int)pq_cancel(cancel, ZP_CANCEL_BLOCKING);
}

static inline int PQcancelStart(PGcancelConn *cancel) {
  return (int)pq_cancel(cancel, ZP_CANCEL_START);
}

static inline PostgresPollingStatusType PQcancelPoll(PGcancelConn *cancel) {
  return (PostgresPollingStatusType)pq_cancel(cancel, ZP_CANCEL_POLL);
}

static inline ConnStatusType PQcancelStatus(const PGcancelConn *cancel) {
  return (ConnStatusType)pq_cancel((void *)cancel, ZP_CANCEL_STATUS);
}

static inline int PQcancelSocket(const PGcancelConn *cancel) {
  return (int)pq_cancel((void *)cancel, ZP_CANCEL_SOCKET);
}

static inline char *PQcancelErrorMessage(const PGcancelConn *cancel) {
  static char *unconnected;
  char **slot = cancel ? &((PGcancelConn *)cancel)->error : &unconnected;
  char *text = ZSQL_POINTER(char *, pq_cancel((void *)cancel, ZP_CANCEL_ERROR));
  free(*slot);
  *slot = text;
  return text;
}

static inline void PQcancelReset(PGcancelConn *cancel) {
  pq_cancel(cancel, ZP_CANCEL_RESET);
}

static inline void PQcancelFinish(PGcancelConn *cancel) {
  if (cancel) {
    pq_cancel(cancel, ZP_CANCEL_FINISH);
    free(cancel->error);
    free(cancel);
  }
}

/* ---- tracing ---- */

static inline void PQuntrace(PGconn *conn) {
  if (conn && conn->trace) {
    int64_t at[ZP_SLOTS] = {ZP_HANDLE(conn), ZP_TRACE_STOP};
    pq_trace_write(conn->trace, pq_call(ZP_OP_TRACE, at));
    conn->trace = NULL;
  }
}

static inline void PQtrace(PGconn *conn, FILE *file) {
  PQuntrace(conn);
  if (conn && file) {
    int64_t at[ZP_SLOTS] = {ZP_HANDLE(conn), ZP_TRACE_START};
    pq_call(ZP_OP_TRACE, at);
    conn->trace = file;
  }
}

static inline void PQsetTraceFlags(PGconn *conn, int flags) {
  pq_setting(conn, ZP_PQsetTraceFlags, flags);
}

/* ---- large objects ---- */

static inline int64_t pq_large(PGconn *c, int function, int64_t object, int64_t a,
                               int64_t b) {
  int64_t at[ZP_SLOTS] = {0, function, object, a, b};
  return pq_engine(c, ZP_OP_LARGE, at);
}

static inline Oid lo_creat(PGconn *conn, int mode) {
  return (Oid)pq_setting(conn, ZP_lo_creat, mode);
}

static inline Oid lo_create(PGconn *conn, Oid object) {
  return (Oid)pq_setting(conn, ZP_lo_create, object);
}

static inline Oid lo_import(PGconn *conn, const char *path) {
  return (Oid)pq_command(conn, ZP_lo_import, path);
}

static inline Oid lo_import_with_oid(PGconn *conn, const char *path, Oid object) {
  return (Oid)pq_large(conn, ZP_lo_import_with_oid, object, ZSQL_ADDRESS(path), 0);
}

static inline int lo_export(PGconn *conn, Oid object, const char *path) {
  return (int)pq_large(conn, ZP_lo_export, object, ZSQL_ADDRESS(path), 0);
}

static inline int lo_unlink(PGconn *conn, Oid object) {
  return (int)pq_setting(conn, ZP_lo_unlink, object);
}

static inline int lo_open(PGconn *conn, Oid object, int mode) {
  return (int)pq_large(conn, ZP_lo_open, object, mode, 0);
}

static inline int lo_close(PGconn *conn, int fd) {
  return (int)pq_setting(conn, ZP_lo_close, fd);
}

static inline int lo_read(PGconn *conn, int fd, char *buffer, size_t size) {
  return (int)pq_large(conn, ZP_lo_read, fd, ZSQL_ADDRESS(buffer), (int64_t)size);
}

static inline int lo_write(PGconn *conn, int fd, const char *data, size_t size) {
  return (int)pq_large(conn, ZP_lo_write, fd, ZSQL_ADDRESS(data), (int64_t)size);
}

static inline int lo_lseek(PGconn *conn, int fd, int offset, int whence) {
  return (int)pq_large(conn, ZP_lo_lseek, fd, offset, whence);
}

static inline pg_int64 lo_lseek64(PGconn *conn, int fd, pg_int64 offset, int whence) {
  return pq_large(conn, ZP_lo_lseek64, fd, offset, whence);
}

static inline int lo_tell(PGconn *conn, int fd) {
  return (int)pq_setting(conn, ZP_lo_tell, fd);
}

static inline pg_int64 lo_tell64(PGconn *conn, int fd) {
  return pq_setting(conn, ZP_lo_tell64, fd);
}

static inline int lo_truncate(PGconn *conn, int fd, size_t size) {
  return (int)pq_large(conn, ZP_lo_truncate, fd, (int64_t)size, 0);
}

static inline int lo_truncate64(PGconn *conn, int fd, pg_int64 size) {
  return (int)pq_large(conn, ZP_lo_truncate64, fd, size, 0);
}

/* ---- names that old programs still use ---- */

static inline int pg_utf_mblen(const unsigned char *s) {
  return PQmblen((const char *)s, 6);
}

/* PostgreSQL 17.4 legacy-pqsignal.c. */
static inline pqsigfunc pqsignal(int number, pqsigfunc handler) {
  struct sigaction action, old;
  memset(&action, 0, sizeof action);
  action.sa_handler = handler;
  sigemptyset(&action.sa_mask);
  if (number != SIGALRM) {
    action.sa_flags |= SA_RESTART;
  }
#ifdef SA_NOCLDSTOP
  if (number == SIGCHLD) {
    action.sa_flags |= SA_NOCLDSTOP;
  }
#endif
  return sigaction(number, &action, &old) < 0 ? SIG_ERR : old.sa_handler;
}

#endif
