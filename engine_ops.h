#ifndef ZIRAN_LIBPQ_ENGINE_OPS_H
#define ZIRAN_LIBPQ_ENGINE_OPS_H
#include <stdint.h>

/* Operations and records that a ZX program shares with the libpq provider. Every
 * operation takes an array of slots, which hold numbers and addresses in the image's C
 * memory. The first slot is the connection where there is one, and returns the result.
 */
enum { ZP_SLOTS = 12 };

#define ZP_OPERATIONS(X)                                                               \
  X(CONNECT, connect)                                                                  \
  X(PING, ping)                                                                        \
  X(FINISH, finish)                                                                    \
  X(WATCH, watch)                                                                      \
  X(NUMBER, number)                                                                    \
  X(SETTING, setting)                                                                  \
  X(TEXT, text)                                                                        \
  X(COMMAND, command)                                                                  \
  X(RESULT, result)                                                                    \
  X(QUERY, query)                                                                      \
  X(FUNCTION, function)                                                                \
  X(OPTIONS, options)                                                                  \
  X(SSL_NAMES, ssl_names)                                                              \
  X(ESCAPE, escape)                                                                    \
  X(ENCRYPT, encrypt)                                                                  \
  X(NOTIFY, notify)                                                                    \
  X(PUT, put)                                                                          \
  X(GET, get)                                                                          \
  X(LARGE, large)                                                                      \
  X(TRACE, trace)                                                                      \
  X(CANCEL, cancel)                                                                    \
  X(POLL, poll)                                                                        \
  X(HOOK, hook)                                                                        \
  X(KEY_PASSWORD, key_password)

#define ZP_OPERATION_ID(name, function) ZP_OP_##name,

enum { ZP_OPERATIONS(ZP_OPERATION_ID) ZP_OP_COUNT };

#undef ZP_OPERATION_ID

/* Kinds of handles. */
enum { ZP_CONNECTION = 1, ZP_CANCEL_KEY, ZP_CANCEL_CONNECTION };

/* Functions that take only a connection and return a number. */
#define ZP_NUMBERS(X)                                                                  \
  X(PQstatus)                                                                          \
  X(PQtransactionStatus)                                                               \
  X(PQprotocolVersion)                                                                 \
  X(PQserverVersion)                                                                   \
  X(PQsocket)                                                                          \
  X(PQbackendPID)                                                                      \
  X(PQpipelineStatus)                                                                  \
  X(PQconnectionNeedsPassword)                                                         \
  X(PQconnectionUsedPassword)                                                          \
  X(PQconnectionUsedGSSAPI)                                                            \
  X(PQclientEncoding)                                                                  \
  X(PQsslInUse)                                                                        \
  X(PQgssEncInUse)                                                                     \
  X(PQisBusy)                                                                          \
  X(PQconsumeInput)                                                                    \
  X(PQflush)                                                                           \
  X(PQisnonblocking)                                                                   \
  X(PQconnectPoll)                                                                     \
  X(PQresetStart)                                                                      \
  X(PQresetPoll)                                                                       \
  X(PQrequestCancel)                                                                   \
  X(PQenterPipelineMode)                                                               \
  X(PQexitPipelineMode)                                                                \
  X(PQpipelineSync)                                                                    \
  X(PQsendPipelineSync)                                                                \
  X(PQsendFlushRequest)                                                                \
  X(PQsetSingleRowMode)                                                                \
  X(PQendcopy)

/* Functions that also take one number. */
#define ZP_SETTINGS(X)                                                                 \
  X(PQsetErrorVerbosity)                                                               \
  X(PQsetErrorContextVisibility)                                                       \
  X(PQsetnonblocking)                                                                  \
  X(PQsetChunkedRowsMode)                                                              \
  X(lo_creat)                                                                          \
  X(lo_create)                                                                         \
  X(lo_unlink)                                                                         \
  X(lo_close)                                                                          \
  X(lo_tell)                                                                           \
  X(lo_tell64)

/* Texts of a connection, and those that also take a name. */
#define ZP_TEXTS(X)                                                                    \
  X(PQdb)                                                                              \
  X(PQuser)                                                                            \
  X(PQpass)                                                                            \
  X(PQhost)                                                                            \
  X(PQhostaddr)                                                                        \
  X(PQport)                                                                            \
  X(PQtty)                                                                             \
  X(PQoptions)                                                                         \
  X(PQerrorMessage)
#define ZP_NAMED_TEXTS(X)                                                              \
  X(PQparameterStatus)                                                                 \
  X(PQsslAttribute)

/* Functions that take one text and return a number. */
#define ZP_COMMANDS(X)                                                                 \
  X(PQsendQuery)                                                                       \
  X(PQsendDescribePrepared)                                                            \
  X(PQsendDescribePortal)                                                              \
  X(PQsendClosePrepared)                                                               \
  X(PQsendClosePortal)                                                                 \
  X(PQputCopyEnd)                                                                      \
  X(PQputline)                                                                         \
  X(PQsetClientEncoding)                                                               \
  X(lo_import)

/* Functions that take one text and return a PGresult. */
#define ZP_RESULTS(X)                                                                  \
  X(PQexec)                                                                            \
  X(PQdescribePrepared)                                                                \
  X(PQdescribePortal)                                                                  \
  X(PQclosePrepared)                                                                   \
  X(PQclosePortal)

/* Functions with parameters. The first three return a PGresult. */
#define ZP_QUERIES(X)                                                                  \
  X(PQexecParams)                                                                      \
  X(PQprepare)                                                                         \
  X(PQexecPrepared)                                                                    \
  X(PQsendQueryParams)                                                                 \
  X(PQsendPrepare)                                                                     \
  X(PQsendQueryPrepared)

#define ZP_FUNCTION_ID(name) ZP_##name,

enum {
  ZP_NUMBERS(ZP_FUNCTION_ID) ZP_SETTINGS(ZP_FUNCTION_ID) ZP_TEXTS(ZP_FUNCTION_ID)
      ZP_NAMED_TEXTS(ZP_FUNCTION_ID) ZP_COMMANDS(ZP_FUNCTION_ID)
          ZP_RESULTS(ZP_FUNCTION_ID) ZP_QUERIES(ZP_FUNCTION_ID)
  /* The rest return nothing, or do not fit a table. */
  ZP_PQreset,
  ZP_PQsetTraceFlags,
  ZP_PQgetResult,
  ZP_PQchangePassword,
  ZP_PQconnectdb,
  ZP_PQconnectStart,
  ZP_PQconnectdbParams,
  ZP_PQconnectStartParams,
  ZP_PQsetdbLogin,
  ZP_PQsslStruct,
  ZP_PQgetssl,
  ZP_PQgetgssctx,
  ZP_PQisthreadsafe,
  ZP_PQinitOpenSSL,
  ZP_PQinitSSL,
  ZP_PQescapeStringConn,
  ZP_PQescapeLiteral,
  ZP_PQescapeIdentifier,
  ZP_PQescapeByteaConn,
  ZP_PQputCopyData,
  ZP_PQputnbytes,
  ZP_PQgetCopyData,
  ZP_PQgetline,
  ZP_PQgetlineAsync,
  ZP_lo_open,
  ZP_lo_read,
  ZP_lo_write,
  ZP_lo_lseek,
  ZP_lo_lseek64,
  ZP_lo_truncate,
  ZP_lo_truncate64,
  ZP_lo_import_with_oid,
  ZP_lo_export
};

#undef ZP_FUNCTION_ID

enum { ZP_TRACE_START, ZP_TRACE_READ, ZP_TRACE_STOP };

enum {
  ZP_CANCEL_GET,
  ZP_CANCEL_SEND,
  ZP_CANCEL_FREE,
  ZP_CANCEL_CREATE,
  ZP_CANCEL_BLOCKING,
  ZP_CANCEL_START,
  ZP_CANCEL_POLL,
  ZP_CANCEL_STATUS,
  ZP_CANCEL_SOCKET,
  ZP_CANCEL_ERROR,
  ZP_CANCEL_RESET,
  ZP_CANCEL_FINISH
};

enum { ZP_HOOK_LOCK, ZP_HOOK_KEY, ZP_HOOKS };

/* What the provider asks the program. Each callback gets an address of slots: the
 * registration, the event, then the arguments. */
enum {
  ZP_EVENT_RELEASE,
  ZP_EVENT_NOTICE,  /* record */
  ZP_EVENT_CREATED, /* record, returns the PGresult */
  ZP_EVENT_DROPPED, /* PGresult */
  ZP_EVENT_RESET,
  ZP_EVENT_LOCK, /* acquire */
  ZP_EVENT_KEY   /* buffer, size, connection, returns the length */
};

/* Records that the provider writes. A pointer in C memory takes eight bytes. */
typedef struct {
  uint64_t name;
  uint32_t table;
  int32_t column, format;
  uint32_t type;
  int32_t size, modifier;
} ZpAttribute;

typedef struct {
  uint64_t value;
  int32_t length, reserved;
} ZpCell;

typedef struct {
  uint64_t relation;
  int32_t process, reserved;
  uint64_t extra, next;
} ZpNotify;

typedef struct {
  uint64_t keyword, variable, compiled, value, label, display;
  int64_t width;
} ZpOption;

/* The error message of a result for each verbosity and visibility of the context. */
enum { ZP_VERBOSITIES = 4, ZP_VISIBILITIES = 3 };

/* A result is one block of SIZE bytes: room for the PGresult, this record, and
 * everything that its addresses name. */
enum { ZP_RESULT_ROOM = 320 };

typedef struct {
  uint64_t rows, attributes, parameters, message, messages, fields;
  int32_t status, columns, count, binary, parameter_count, size;
  char command[64];
} ZpResult;

typedef struct {
  int32_t length, is_number;
  uint64_t value;
} ZpArgument;

#endif
