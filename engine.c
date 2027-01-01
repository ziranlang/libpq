/* PostgreSQL connections for ZX programs, through the installed libpq. */
#include <libpq-events.h>
#include <libpq-fe.h>
#include <stdbool.h>
#include <stdio.h>
#include "engine_ops.h"
#define BRIDGE_LIBRARY "libpq"
#include "../sql/objects.h"

/* A connection of the program. GUEST is the address of its PGconn. */
typedef struct Connection {
  struct Connection *next;
  ZxRuntime *runtime;
  PGconn *pg;
  uint32_t guest;
  /* Callbacks that run now, while libpq uses the connection. */
  int callbacks;
  bool watched, ended;
  FILE *trace;
  char *traced;
  size_t traced_size;
} Connection;

static _Thread_local Connection *connections;
/* The PGconn that a call is connecting, before the provider has its record. */
static _Thread_local uint32_t connecting;

/* Whether a connection was dropped during one of its callbacks. */
static _Thread_local bool connections_ended;

static Connection *connection_at(int64_t address) {
  return object_pointer(address, ZP_CONNECTION);
}

static int connection_run(Connection *c, int event, int64_t *at, size_t count) {
  c->callbacks++;
  int ok = engine_run(c->guest, event, at, count);
  c->callbacks--;
  return ok;
}

static PGconn *pg_at(int64_t address) {
  Connection *c = connection_at(address);
  return c ? c->pg : NULL;
}

/* ---- results ---- */

/* Records in the program's memory. Without memory, or after the end of its ROOM, a
 * block only counts what it needs. */
typedef struct {
  char *to;
  uint32_t base;
  size_t used, room;
} Block;

/* ALIGN is a power of two. */
static inline uint64_t block_put(Block *b, const void *data, size_t size,
                                 size_t align) {
  b->used = (b->used + align - 1) & ~(align - 1);
  size_t at = b->used;
  b->used += size;
  if (b->used > b->room) {
    b->to = NULL;
  }
  if (b->to && data && size) {
    memcpy(b->to + at, data, size);
  }
  return b->base + at;
}

static uint64_t block_text(Block *b, const char *text) {
  return text ? block_put(b, text, strlen(text) + 1, 1) : 0;
}

static void result_errors(Block *b, const PGresult *r, ZpResult *record) {
  static const char codes[] = "SVCMDHPpqWstcdnFLR";
  uint64_t next = 0;
  for (size_t i = sizeof codes - 1; i-- > 0;) {
    const char *text = PQresultErrorField(r, codes[i]);
    if (text) {
      uint64_t at = block_put(b, &next, sizeof next, 8);
      block_put(b, &codes[i], 1, 1);
      block_text(b, text);
      next = at;
    }
  }
  record->fields = next;
  uint64_t messages[ZP_VERBOSITIES * ZP_VISIBILITIES];
  for (int i = 0; i < ZP_VERBOSITIES * ZP_VISIBILITIES; ++i) {
    char *text =
        PQresultVerboseErrorMessage(r, (PGVerbosity)(i / ZP_VISIBILITIES),
                                    (PGContextVisibility)(i % ZP_VISIBILITIES));
    messages[i] = block_text(b, text);
    PQfreemem(text);
  }
  record->messages = block_put(b, messages, sizeof messages, 8);
}

static void result_block(Block *b, const PGresult *r, ZpResult *record) {
  /* An empty text for null values and missing names. */
  uint64_t empty = block_put(b, "", 1, 1);
  int columns = record->columns, rows = record->count;
  record->rows = block_put(b, NULL, (size_t)rows * ENGINE_POINTER, 8);
  size_t cells = b->used = (b->used + 7) & ~(size_t)7;
  block_put(b, NULL, (size_t)rows * columns * sizeof(ZpCell), 8);
  record->attributes = block_put(b, NULL, columns * sizeof(ZpAttribute), 8);
  for (int c = 0; c < columns; ++c) {
    ZpAttribute a = {block_text(b, PQfname(r, c)),
                     PQftable(r, c),
                     PQftablecol(r, c),
                     PQfformat(r, c),
                     PQftype(r, c),
                     PQfsize(r, c),
                     PQfmod(r, c)};
    if (b->to) {
      memcpy(b->to + (record->attributes - b->base) + c * sizeof a, &a, sizeof a);
    }
  }
  for (int row = 0; row < rows; ++row) {
    uint64_t first = b->base + cells + (size_t)row * columns * sizeof(ZpCell);
    if (b->to) {
      memcpy(b->to + (record->rows - b->base) + (size_t)row * sizeof first, &first,
             sizeof first);
    }
    for (int c = 0; c < columns; ++c) {
      ZpCell cell = {empty, -1, 0};
      int length = PQgetlength(r, row, c);
      if (length || !PQgetisnull(r, row, c)) {
        cell.length = length;
        cell.value = block_put(b, PQgetvalue(r, row, c), (size_t)cell.length + 1, 1);
      }
      if (b->to) {
        memcpy(b->to + cells + ((size_t)row * columns + c) * sizeof cell, &cell,
               sizeof cell);
      }
    }
  }
  record->parameters =
      block_put(b, NULL, (size_t)record->parameter_count * sizeof(uint32_t), 4);
  for (int i = 0; b->to && i < record->parameter_count; ++i) {
    uint32_t type = PQparamtype(r, i);
    memcpy(b->to + (record->parameters - b->base) + i * sizeof type, &type,
           sizeof type);
  }
  record->message = block_text(b, PQresultErrorMessage(r));
  if (record->status == PGRES_BAD_RESPONSE || record->status == PGRES_NONFATAL_ERROR ||
      record->status == PGRES_FATAL_ERROR) {
    result_errors(b, r, record);
  }
}

/* Copy a result into a new record of the program. Returns 0 without enough memory. */
/* The size of the last result with at most one row. The next one is often as large. */
static _Thread_local size_t result_size;

static uint32_t result_out(const PGresult *r) {
  ZpResult record = {.status = PQresultStatus(r),
                     .columns = PQnfields(r),
                     .count = PQntuples(r),
                     .binary = PQbinaryTuples(r),
                     .parameter_count = PQnparams(r)};
  strncpy(record.command, PQcmdStatus((PGresult *)r), sizeof record.command - 1);
  const size_t start = ZP_RESULT_ROOM + sizeof record;
  size_t room = record.count <= 1 ? result_size : 0;
  for (;;) {
    uint32_t address = room && room < INT32_MAX ? engine_alloc(room) : 0;
    if (room && !address) {
      return 0;
    }
    Block b = {address ? engine_bytes(address, room) : NULL, address, start, room};
    result_block(&b, r, &record);
    if (record.count <= 1) {
      result_size = b.used;
    }
    if (b.to) {
      record.size = (int32_t)b.used;
      memset(b.to, 0, ZP_RESULT_ROOM);
      memcpy(b.to + ZP_RESULT_ROOM, &record, sizeof record);
      return address;
    }
    engine_release(address);
    room = b.used;
  }
}

/* Tell the program about the results that libpq creates and drops on the way, when it
 * registered event procedures. */
static int result_watch(PGEventId id, void *info, void *pass) {
  Connection *c = pass;
  if (id == PGEVT_RESULTCREATE) {
    PGresult *r = ((PGEventResultCreate *)info)->result;
    int64_t at[] = {result_out(r)};
    if (at[0] && connection_run(c, ZP_EVENT_CREATED, at, 1)) {
      PQresultSetInstanceData(r, result_watch, (void *)(uintptr_t)at[0]);
    }
  } else if (id == PGEVT_RESULTDESTROY) {
    PGresult *r = ((PGEventResultDestroy *)info)->result;
    int64_t at[] = {(int64_t)(uintptr_t)PQresultInstanceData(r, result_watch)};
    if (at[0]) {
      connection_run(c, ZP_EVENT_DROPPED, at, 1);
    }
  } else if (id == PGEVT_CONNRESET) {
    connection_run(c, ZP_EVENT_RESET, NULL, 0);
  }
  return 1;
}

/* Return a result: at[1] is its record, or at[2] the PGresult that the program made
 * from it before. */
static void result_give(int64_t *at, PGresult *r) {
  at[0] = r != NULL;
  at[1] = at[2] = 0;
  if (r) {
    at[2] = (int64_t)(uintptr_t)PQresultInstanceData(r, result_watch);
    if (at[2]) {
      PQresultSetInstanceData(r, result_watch, NULL);
    } else {
      at[1] = result_out(r);
    }
    PQclear(r);
  }
}

static void notice_run(void *arg, const PGresult *r) {
  Connection *c = arg;
  int64_t at[] = {result_out(r)};
  if (at[0]) {
    connection_run(c, ZP_EVENT_NOTICE, at, 1);
  }
}

/* ---- connections ---- */

static Connection *connection_adopt(uint32_t guest, int64_t handle, PGconn *pg) {
  Connection *c = calloc(1, sizeof *c);
  if (!c) {
    return NULL;
  }
  object_new(handle, ZP_CONNECTION)->pointer = c;
  *c = (Connection){
      .next = connections, .runtime = engine_frame->runtime, .pg = pg, .guest = guest};
  connections = c;
  PQsetNoticeReceiver(pg, notice_run, c);
  return c;
}

/* The program's connection for a PGconn that libpq passes to a hook. */
static Connection *connection_of(PGconn *pg) {
  for (Connection *c = connections; c; c = c->next) {
    if (c->pg == pg) {
      return c->runtime == engine_frame->runtime ? c : NULL;
    }
  }
  return connecting ? connection_adopt(connecting, connecting + ENGINE_POINTER, pg)
                    : NULL;
}

static void connection_end(Connection *c) {
  Connection **at = &connections;
  PQfinish(c->pg);
  while (*at && *at != c) {
    at = &(*at)->next;
  }
  if (*at) {
    *at = c->next;
  }
  if (c->trace) {
    fclose(c->trace);
    free(c->traced);
  }
  free(c);
}

/* End the connections that the program dropped during a callback. */
static void connections_sweep(void) {
  connections_ended = false;
  for (Connection *c = connections, *next; c; c = next) {
    next = c->next;
    if (c->ended && !c->callbacks) {
      connection_end(c);
    } else if (c->ended) {
      connections_ended = true;
    }
  }
}

static int64_t object_end(EngineObject *o) {
  void *p = o->pointer;
  int kind = o->kind;
  o->kind = 0;
  o->pointer = NULL;
  if (kind == ZP_CANCEL_KEY) {
    PQfreeCancel(p);
  } else if (kind == ZP_CANCEL_CONNECTION) {
    PQcancelFinish(p);
  } else if (kind == ZP_CONNECTION) {
    Connection *c = p;
    if (c->callbacks) {
      c->ended = connections_ended = true;
    } else {
      connection_end(c);
    }
  }
  return 0;
}

/* A null-terminated array of texts. */
static const char **texts_at(int64_t address) {
  size_t count = 0;
  while (address && engine_pointer_at(address + (int64_t)count * ENGINE_POINTER)) {
    ++count;
  }
  if (!address) {
    return NULL;
  }
  const char **texts = engine_data(address, (count + 1) * sizeof *texts);
  for (size_t i = 0; i < count; ++i) {
    uint64_t text;
    memcpy(&text, &texts[i], sizeof text);
    texts[i] = engine_text((int64_t)text);
  }
  return texts;
}

/* at: the program's PGconn, function, then its arguments. at[1] tells whether there is
 * a connection. A handle follows the callback at the start of the PGconn. */
static void op_connect(int64_t *at) {
  uint32_t guest = (uint32_t)at[0];
  int64_t handle = at[0] + ENGINE_POINTER;
  const char *texts[7];
  const char **keywords = NULL, **values = NULL;
  PGconn *pg = NULL;
  engine_bytes(at[0], 2 * ENGINE_POINTER);
  if (at[1] == ZP_PQconnectdbParams || at[1] == ZP_PQconnectStartParams) {
    keywords = texts_at(at[2]);
    values = texts_at(at[3]);
  } else {
    for (int i = 0; i < 7; ++i) {
      texts[i] = engine_text(at[2 + i]);
    }
  }
  uint32_t outer = connecting;
  connecting = guest;
  switch (at[1]) {
  case ZP_PQconnectdb:
    pg = PQconnectdb(texts[0]);
    break;
  case ZP_PQconnectStart:
    pg = PQconnectStart(texts[0]);
    break;
  case ZP_PQconnectdbParams:
    pg = PQconnectdbParams(keywords, values, (int)at[4]);
    break;
  case ZP_PQconnectStartParams:
    pg = PQconnectStartParams(keywords, values, (int)at[4]);
    break;
  case ZP_PQsetdbLogin:
    pg = PQsetdbLogin(texts[0], texts[1], texts[2], texts[3], texts[4], texts[5],
                      texts[6]);
    break;
  }
  connecting = outer;
  if (pg && !connection_at(handle) && !connection_adopt(guest, handle, pg)) {
    PQfinish(pg);
    pg = NULL;
  }
  at[1] = pg != NULL;
}

/* at: connection text or 0, else keywords and values, whether dbname expands. */
static void op_ping(int64_t *at) {
  at[0] = at[1] ? PQpingParams(texts_at(at[1]), texts_at(at[2]), (int)at[3])
                : PQping(engine_text(at[0]));
}

static uint32_t trace_read(Connection *c) {
  uint32_t text = 0;
  if (c && c->trace && !fflush(c->trace) && c->traced_size) {
    text = engine_copy(c->traced, c->traced_size);
    rewind(c->trace);
  }
  return text;
}

/* at[0] returns the last lines of a trace. */
static void op_finish(int64_t *at) {
  EngineObject *o = object_at(at[0], ZP_CONNECTION);
  at[0] = 0;
  if (o) {
    Connection *c = o->pointer;
    PQfinish(c->pg);
    c->pg = NULL;
    at[0] = trace_read(c);
    object_end(o);
  }
}

/* The program registered its first event procedure. */
static void op_watch(int64_t *at) {
  Connection *c = connection_at(at[0]);
  if (c && !c->watched) {
    c->watched = PQregisterEventProc(c->pg, result_watch, "ziran", c);
  }
}

/* at: connection, function. */
static void op_number(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  switch (at[1]) {
#define NUMBER(function)                                                               \
  case ZP_##function:                                                                  \
    at[0] = (int64_t)function(pg);                                                     \
    break;
    ZP_NUMBERS(NUMBER)
#undef NUMBER
  case ZP_PQreset:
    PQreset(pg);
    break;
  case ZP_PQsslStruct:
    at[0] = PQsslStruct(pg, engine_text(at[2])) != NULL;
    break;
  case ZP_PQgetssl:
    at[0] = PQgetssl(pg) != NULL;
    break;
  case ZP_PQgetgssctx:
    at[0] = PQgetgssctx(pg) != NULL;
    break;
  case ZP_PQisthreadsafe:
    at[0] = PQisthreadsafe();
    break;
  case ZP_PQinitSSL:
    PQinitSSL((int)at[2]);
    break;
  case ZP_PQinitOpenSSL:
    PQinitOpenSSL((int)at[2], (int)at[3]);
    break;
  }
}

/* at: connection, function, number. */
static void op_setting(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  switch (at[1]) {
#define SETTING(function)                                                              \
  case ZP_##function:                                                                  \
    at[0] = (int64_t)function(pg, at[2]);                                              \
    break;
    ZP_SETTINGS(SETTING)
#undef SETTING
  case ZP_PQsetTraceFlags:
    PQsetTraceFlags(pg, (int)at[2]);
    break;
  }
}

/* at: connection, function, name. */
static void op_text(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  const char *text = NULL;
  switch (at[1]) {
#define TEXT(function)                                                                 \
  case ZP_##function:                                                                  \
    text = function(pg);                                                               \
    break;
    ZP_TEXTS(TEXT)
#undef TEXT
#define TEXT(function)                                                                 \
  case ZP_##function:                                                                  \
    text = function(pg, engine_text(at[2]));                                           \
    break;
    ZP_NAMED_TEXTS(TEXT)
#undef TEXT
  }
  at[0] = engine_copy_text(text);
}

/* at: connection, function, text. */
static void op_command(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  const char *text = engine_text(at[2]);
  switch (at[1]) {
#define COMMAND(function)                                                              \
  case ZP_##function:                                                                  \
    at[0] = (int64_t)function(pg, text);                                               \
    break;
    ZP_COMMANDS(COMMAND)
#undef COMMAND
  }
}

/* at: connection, function, text, second text. */
static void op_result(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  const char *text = engine_text(at[2]);
  PGresult *r = NULL;
  switch (at[1]) {
#define RESULT(function)                                                               \
  case ZP_##function:                                                                  \
    r = function(pg, text);                                                            \
    break;
    ZP_RESULTS(RESULT)
#undef RESULT
  case ZP_PQgetResult:
    r = PQgetResult(pg);
    break;
  case ZP_PQchangePassword:
    r = PQchangePassword(pg, text, engine_text(at[3]));
    break;
  }
  result_give(at, r);
}

/* at: connection, function, name, command, count, types, values, lengths, formats,
 * result format. */
static void op_query(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  const char *name = engine_text(at[2]), *command = engine_text(at[3]);
  int count = (int)at[4], format = (int)at[9];
  size_t size = count > 0 && count <= PQ_QUERY_PARAM_MAX_LIMIT ? (size_t)count : 0;
  const Oid *types = engine_data(at[5], size * sizeof *types);
  const int *lengths = engine_data(at[7], size * sizeof *lengths);
  const int *formats = engine_data(at[8], size * sizeof *formats);
  const char **values = engine_data(at[6], size * sizeof *values);
  for (size_t i = 0; values && i < size; ++i) {
    uint64_t value;
    memcpy(&value, &values[i], sizeof value);
    /* Only binary values have a length. */
    values[i] =
        formats && formats[i] && lengths
            ? engine_data((int64_t)value, lengths[i] > 0 ? (size_t)lengths[i] : 0)
            : engine_text((int64_t)value);
  }
  switch (at[1]) {
  case ZP_PQexecParams:
    result_give(
        at, PQexecParams(pg, command, count, types, values, lengths, formats, format));
    break;
  case ZP_PQprepare:
    result_give(at, PQprepare(pg, name, command, count, types));
    break;
  case ZP_PQexecPrepared:
    result_give(at, PQexecPrepared(pg, name, count, values, lengths, formats, format));
    break;
  case ZP_PQsendQueryParams:
    at[0] =
        PQsendQueryParams(pg, command, count, types, values, lengths, formats, format);
    break;
  case ZP_PQsendPrepare:
    at[0] = PQsendPrepare(pg, name, command, count, types);
    break;
  case ZP_PQsendQueryPrepared:
    at[0] = PQsendQueryPrepared(pg, name, count, values, lengths, formats, format);
    break;
  }
}

/* at: connection, function OID, result buffer, result length, whether the result is a
 * number, arguments, count. */
static void op_function(int64_t *at) {
  enum { ARGUMENTS = 1000 };

  PGconn *pg = pg_at(at[0]);
  int count = (int)at[6], length = 0;
  if (count < 0 || count > ARGUMENTS) {
    engine_throw("PQfn: too many arguments");
  }
  ZpArgument *in = engine_data(at[5], (size_t)count * sizeof *in);
  PQArgBlock *arguments = engine_data(at[5], (size_t)count * sizeof *arguments);
  for (int i = 0; i < count; ++i) {
    arguments[i] = (PQArgBlock){.len = in[i].length, .isint = in[i].is_number};
    if (in[i].is_number) {
      arguments[i].u.integer = (int)in[i].value;
    } else {
      arguments[i].u.ptr = engine_data((int64_t)in[i].value,
                                       in[i].length > 0 ? (size_t)in[i].length : 0);
    }
  }
  /* libpq trusts that the result fits, whatever the server sends. This much always
   * does, and the system only provides the pages that are used. */
  int *buffer = malloc(INT32_MAX);
  if (!buffer) {
    engine_throw("libpq is out of memory");
  }
  int64_t out = at[2], out_length = at[3];
  PGresult *r = PQfn(pg, (int)at[1], buffer, &length, (int)at[4], arguments, count);
  if (PQresultStatus(r) == PGRES_COMMAND_OK && length > 0) {
    engine_store(out, buffer, at[4] ? sizeof *buffer : (size_t)length);
  }
  engine_store(out_length, &length, sizeof length);
  free(buffer);
  result_give(at, r);
}

/* All connection options in one block, with separate values. */
static void op_options(int64_t *at) {
  PQconninfoOption *options = PQconninfo(pg_at(at[0]));
  size_t count = 0;
  at[0] = 0;
  while (options && options[count].keyword) {
    ++count;
  }
  uint32_t block = 0;
  for (Block b = {0}; options;) {
    uint64_t table = block_put(&b, NULL, (count + 1) * sizeof(ZpOption), 8);
    for (size_t i = 0; i <= count; ++i) {
      const PQconninfoOption *o = &options[i];
      ZpOption option = {0};
      if (o->keyword) {
        option = (ZpOption){.keyword = block_text(&b, o->keyword),
                            .variable = block_text(&b, o->envvar),
                            .compiled = block_text(&b, o->compiled),
                            .label = block_text(&b, o->label),
                            .display = block_text(&b, o->dispchar),
                            .width = o->dispsize};
      }
      if (b.to) {
        memcpy(b.to + (table - b.base) + i * sizeof option, &option, sizeof option);
      }
    }
    if (b.to || !(block = engine_alloc(b.used))) {
      break;
    }
    b = (Block){engine_bytes(block, b.used), block, 0, b.used};
  }
  for (size_t i = 0; block && i < count; ++i) {
    uint32_t value = engine_copy_text(options[i].val);
    engine_store_pointer(block + (int64_t)i * (int64_t)sizeof(ZpOption) +
                             (int64_t)offsetof(ZpOption, value),
                         value);
  }
  PQconninfoFree(options);
  at[0] = block;
}

/* The attribute names of a connection, with a null pointer at the end. */
static void op_ssl_names(int64_t *at) {
  const char *const *names = PQsslAttributeNames(pg_at(at[0]));
  size_t count = 0;
  while (names[count]) {
    ++count;
  }
  uint32_t block = 0;
  for (Block b = {0};;) {
    uint64_t table = block_put(&b, NULL, (count + 1) * ENGINE_POINTER, 8);
    for (size_t i = 0; i <= count; ++i) {
      uint64_t name = block_text(&b, names[i]);
      if (b.to) {
        memcpy(b.to + (table - b.base) + i * sizeof name, &name, sizeof name);
      }
    }
    if (b.to || !(block = engine_alloc(b.used))) {
      break;
    }
    b = (Block){engine_bytes(block, b.used), block, 0, b.used};
  }
  at[0] = block;
}

/* at: connection, function, text, length, destination. at[1] returns the error flag of
 * a text, or the size of binary data. */
static void op_escape(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  size_t length = (size_t)at[3], size = 0;
  if (at[1] == ZP_PQescapeByteaConn) {
    unsigned char *out =
        PQescapeByteaConn(pg, engine_data(at[2], length), length, &size);
    at[0] = out ? engine_copy(out, size) : 0;
    at[1] = (int64_t)size;
    PQfreemem(out);
    return;
  }
  /* These stop at a zero byte, so a length past the end of the text is allowed. */
  const char *view = engine_bytes(at[2], 1);
  size_t left = view ? engine_linear()->size - (size_t)at[2] : 0;
  size_t used = view ? strnlen(view, length < left ? length : left) : 0;
  if (at[1] == ZP_PQescapeStringConn) {
    int error = 0;
    /* This runs no function of the program, so the texts can stay where they are. */
    if (engine_inside(at[4], used * 2 + 1)) {
      size = PQescapeStringConn(pg, engine_bytes(at[4], 1), view, used, &error);
      at[0] = (int64_t)size;
      at[1] = error;
      return;
    }
    char *out = malloc(used * 2 + 1);
    if (!out) {
      engine_throw("libpq is out of memory");
    }
    size = PQescapeStringConn(pg, out, view, used, &error);
    engine_store(at[4], out, size + 1);
    free(out);
    at[0] = (int64_t)size;
    at[1] = error;
    return;
  }
  const char *text = engine_data(at[2], used);
  char *out = at[1] == ZP_PQescapeLiteral ? PQescapeLiteral(pg, text, used)
                                          : PQescapeIdentifier(pg, text, used);
  at[0] = engine_copy_text(out);
  PQfreemem(out);
}

/* at: connection, password, user, algorithm, whether a connection takes part. */
static void op_encrypt(int64_t *at) {
  const char *password = engine_text(at[1]), *user = engine_text(at[2]);
  char *out =
      at[4] ? PQencryptPasswordConn(pg_at(at[0]), password, user, engine_text(at[3]))
            : PQencryptPassword(password, user);
  at[0] = engine_copy_text(out);
  PQfreemem(out);
}

static void op_notify(int64_t *at) {
  PGnotify *n = PQnotifies(pg_at(at[0]));
  at[0] = 0;
  if (n) {
    Block b = {.used = sizeof(ZpNotify)};
    block_text(&b, n->relname);
    block_text(&b, n->extra);
    uint32_t block = engine_alloc(b.used);
    if (block) {
      b = (Block){engine_bytes(block, b.used), block, sizeof(ZpNotify), b.used};
      ZpNotify record = {.process = n->be_pid};
      record.relation = block_text(&b, n->relname);
      record.extra = block_text(&b, n->extra);
      memcpy(b.to, &record, sizeof record);
    }
    at[0] = block;
    PQfreemem(n);
  }
}

/* at: connection, function, data, size. */
static void op_put(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  int size = (int)at[3];
  const char *data = engine_data(at[2], size > 0 ? (size_t)size : 0);
  at[0] = at[1] == ZP_PQputCopyData ? PQputCopyData(pg, data, size)
                                    : PQputnbytes(pg, data, size);
}

/* at: connection, function, buffer, size or whether to wait. at[1] returns a new row.
 */
static void op_get(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  if (at[1] == ZP_PQgetCopyData) {
    char *row = NULL;
    at[0] = PQgetCopyData(pg, &row, (int)at[3]);
    at[1] = row ? engine_copy(row, (size_t)at[0]) : 0;
    PQfreemem(row);
    return;
  }
  int size = (int)at[3];
  if (size > 0) {
    engine_bytes(at[2], (size_t)size);
  }
  char *buffer = calloc(1, (size_t)(size > 0 ? size : 0) + 1);
  if (!buffer) {
    engine_throw("libpq is out of memory");
  }
  int64_t out = at[2];
  at[0] = at[1] == ZP_PQgetline ? PQgetline(pg, buffer, size)
                                : PQgetlineAsync(pg, buffer, size);
  if (size > 0) {
    engine_store(out, buffer,
                 at[1] == ZP_PQgetline ? strlen(buffer) + 1
                 : at[0] > 0           ? (size_t)at[0]
                                       : 0);
  }
  free(buffer);
}

/* Large objects. at: connection, function, object or descriptor, then arguments. */
static void op_large(int64_t *at) {
  PGconn *pg = pg_at(at[0]);
  size_t size = (size_t)at[4];
  char *buffer;
  switch (at[1]) {
  case ZP_lo_open:
    at[0] = lo_open(pg, (Oid)at[2], (int)at[3]);
    break;
  case ZP_lo_read:
    engine_bytes(at[3], size);
    buffer = malloc(size + 1);
    if (!buffer) {
      engine_throw("libpq is out of memory");
    }
    at[0] = lo_read(pg, (int)at[2], buffer, size);
    if (at[0] > 0) {
      engine_store(at[3], buffer, (size_t)at[0]);
    }
    free(buffer);
    break;
  case ZP_lo_write:
    at[0] = lo_write(pg, (int)at[2], engine_data(at[3], size), size);
    break;
  case ZP_lo_lseek:
    at[0] = lo_lseek(pg, (int)at[2], (int)at[3], (int)at[4]);
    break;
  case ZP_lo_lseek64:
    at[0] = lo_lseek64(pg, (int)at[2], at[3], (int)at[4]);
    break;
  case ZP_lo_truncate:
    at[0] = lo_truncate(pg, (int)at[2], (size_t)at[3]);
    break;
  case ZP_lo_truncate64:
    at[0] = lo_truncate64(pg, (int)at[2], at[3]);
    break;
  case ZP_lo_import_with_oid:
    at[0] = lo_import_with_oid(pg, engine_text(at[3]), (Oid)at[2]);
    break;
  case ZP_lo_export:
    at[0] = lo_export(pg, (Oid)at[2], engine_text(at[3]));
    break;
  }
}

/* The program writes the trace itself, so libpq writes to memory. at: connection, what.
 */
static void op_trace(int64_t *at) {
  Connection *c = connection_at(at[0]);
  at[0] = 0;
  if (!c) {
    return;
  }
  if (at[1] == ZP_TRACE_READ) {
    at[0] = trace_read(c);
  } else if (at[1] == ZP_TRACE_STOP) {
    PQuntrace(c->pg);
    at[0] = trace_read(c);
  } else {
    if (!c->trace) {
      c->trace = open_memstream(&c->traced, &c->traced_size);
    }
    if (c->trace) {
      PQtrace(c->pg, c->trace);
    }
  }
}

/* at: handle, what, connection or error buffer, size. */
static void op_cancel(int64_t *at) {
  int what = (int)at[1];
  if (what == ZP_CANCEL_GET) {
    object_put(at, at[0], ZP_CANCEL_KEY, PQgetCancel(pg_at(at[2])));
  } else if (what == ZP_CANCEL_CREATE) {
    object_put(at, at[0], ZP_CANCEL_CONNECTION, PQcancelCreate(pg_at(at[2])));
  } else if (what == ZP_CANCEL_SEND) {
    char error[256] = "";
    int size = at[3] < (int64_t)sizeof error ? (int)at[3] : (int)sizeof error;
    at[0] = PQcancel(object_pointer(at[0], ZP_CANCEL_KEY), error, size);
    if (size > 0 && !at[0]) {
      engine_store(at[2], error, strlen(error) + 1);
    }
  } else {
    int kind = what == ZP_CANCEL_FREE ? ZP_CANCEL_KEY : ZP_CANCEL_CONNECTION;
    EngineObject *o = object_at(at[0], kind);
    PGcancelConn *c = o ? o->pointer : NULL;
    switch (what) {
    case ZP_CANCEL_BLOCKING:
      at[0] = PQcancelBlocking(c);
      break;
    case ZP_CANCEL_START:
      at[0] = PQcancelStart(c);
      break;
    case ZP_CANCEL_POLL:
      at[0] = PQcancelPoll(c);
      break;
    case ZP_CANCEL_STATUS:
      at[0] = PQcancelStatus(c);
      break;
    case ZP_CANCEL_SOCKET:
      at[0] = PQcancelSocket(c);
      break;
    case ZP_CANCEL_ERROR:
      at[0] = engine_copy_text(PQcancelErrorMessage(c));
      break;
    case ZP_CANCEL_RESET:
      PQcancelReset(c);
      break;
    default:
      if (o) {
        object_end(o);
      }
    }
  }
}

/* at: socket, read, write, end, whether to wait. Otherwise the current time. */
static void op_poll(int64_t *at) {
  at[0] = at[4] ? PQsocketPoll((int)at[0], (int)at[1], (int)at[2], at[3])
                : PQgetCurrentTimeUSec();
}

/* ---- hooks of the whole library ---- */

static EngineCall *hooks[ZP_HOOKS];

static void lock_run(int acquire) {
  int64_t at[] = {acquire};
  call_run(hooks[ZP_HOOK_LOCK], ZP_EVENT_LOCK, at, 1);
}

static int key_run(char *buffer, int size, PGconn *pg) {
  Connection *c = engine_frame ? connection_of(pg) : NULL;
  uint32_t out = c && size > 0 ? engine_alloc((size_t)size) : 0;
  int64_t at[] = {out, size, c ? c->guest : 0};
  int length = 0;
  *buffer = 0;
  if (out) {
    memset(engine_bytes(out, (size_t)size), 0, (size_t)size);
    if (call_run(hooks[ZP_HOOK_KEY], ZP_EVENT_KEY, at, 3) && at[0] > 0 &&
        at[0] < size) {
      length = (int)at[0];
      memcpy(buffer, engine_bytes(out, (size_t)length), (size_t)length);
      buffer[length] = 0;
    }
    engine_release(out);
  }
  return length;
}

/* at: which, registration or 0. */
static void op_hook(int64_t *at) {
  int which = at[0] == ZP_HOOK_LOCK ? ZP_HOOK_LOCK : ZP_HOOK_KEY;
  EngineCall *old = hooks[which];
  hooks[which] = at[1] ? call_new(at[1]) : NULL;
  if (which == ZP_HOOK_LOCK) {
    PQregisterThreadLock(at[1] ? lock_run : NULL);
  } else {
    PQsetSSLKeyPassHook_OpenSSL(at[1] ? key_run : NULL);
  }
  call_free(old);
}

/* at: buffer, size, connection. */
static void op_key_password(int64_t *at) {
  int size = (int)at[1];
  if (size <= 0) {
    at[0] = 0;
    return;
  }
  engine_bytes(at[0], (size_t)size);
  char *buffer = calloc(1, (size_t)size);
  if (!buffer) {
    engine_throw("libpq is out of memory");
  }
  int length = PQdefaultSSLKeyPassHook_OpenSSL(buffer, size, pg_at(at[2]));
  engine_store(at[0], buffer, strnlen(buffer, (size_t)size - 1) + 1);
  free(buffer);
  at[0] = length;
}

/* Whether an operation only reads the connection in its first slot. libpq is still
 * using a connection while a callback runs, so nothing else is allowed there. */
static bool operation_reads(int operation, const int64_t *at) {
  switch (operation) {
  case ZP_OP_TEXT:
  case ZP_OP_ESCAPE:
  case ZP_OP_OPTIONS:
  case ZP_OP_SSL_NAMES:
    return true;
  case ZP_OP_TRACE:
    return at[1] == ZP_TRACE_READ;
  case ZP_OP_SETTING:
    return at[1] == ZP_PQsetErrorVerbosity || at[1] == ZP_PQsetErrorContextVisibility;
  case ZP_OP_NUMBER:
    switch (at[1]) {
    case ZP_PQstatus:
    case ZP_PQtransactionStatus:
    case ZP_PQprotocolVersion:
    case ZP_PQserverVersion:
    case ZP_PQsocket:
    case ZP_PQbackendPID:
    case ZP_PQpipelineStatus:
    case ZP_PQconnectionNeedsPassword:
    case ZP_PQconnectionUsedPassword:
    case ZP_PQconnectionUsedGSSAPI:
    case ZP_PQclientEncoding:
    case ZP_PQsslInUse:
    case ZP_PQgssEncInUse:
    case ZP_PQisnonblocking:
    case ZP_PQsslStruct:
    case ZP_PQgetssl:
    case ZP_PQgetgssctx:
    case ZP_PQisthreadsafe:
      return true;
    }
  }
  return false;
}

static ZxValue engine_native(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
#define ENGINE_ENTRY(name, function) op_##function,
  static void (*const operations[])(int64_t *) = {ZP_OPERATIONS(ENGINE_ENTRY)};
#undef ENGINE_ENTRY
  (void)self;
  int64_t at[ZP_SLOTS];
  EngineFrame f;
  int operation = engine_begin(&f, r, args, count, ZP_OP_COUNT, at, sizeof at);
  if (connections && !operation_reads(operation, at)) {
    for (Connection *c = connections; c; c = c->next) {
      if (c->callbacks && c->runtime == r && at[0] == c->guest + ENGINE_POINTER) {
        engine_throw("libpq: a callback can read its connection, but not use it");
      }
    }
  }
  operations[operation](at);
  if (connections_ended) {
    connections_sweep();
  }
  return engine_end(&f, args, at, sizeof at);
}

void zx_libpq_register(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_native(r, "libpq.engine", engine_native);
}
