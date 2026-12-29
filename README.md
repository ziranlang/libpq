# PostgreSQL client

This module gives C99 programs on ZX the API of libpq 17.4: connections, queries, pipelines, COPY, notifications, large objects and the functions that need no server.

## Connect to a server

```c
#include <libpq-fe.h>
#include <stdio.h>

int main(void) {
  PGconn *conn = PQconnectdb("host=localhost dbname=shop");
  if (PQstatus(conn) != CONNECTION_OK) {
    fprintf(stderr, "%s", PQerrorMessage(conn));
    PQfinish(conn);
    return 1;
  }
  const char *values[] = {"100"};
  PGresult *r = PQexecParams(conn, "SELECT name, price FROM items WHERE price < $1", 1,
                             NULL, values, NULL, NULL, 0);
  for (int i = 0; i < PQntuples(r); i++) {
    printf("%s: %s\n", PQgetvalue(r, i, 0), PQgetvalue(r, i, 1));
  }
  PQclear(r);
  PQfinish(conn);
  return 0;
}
```

Connections run on Linux with the original libpq 17.4. Get it with `python3 -B build-linux.py`, which prints the `PKG_CONFIG_PATH` to set before `ziran run` or `ziran build`. The script downloads fixed Debian packages, compares their SHA-256 digests and puts them in `build/linux`. Programs that make no connection do not need the library.

Results, notices, events and texts behave as in libpq. A `PGresult` lives in the memory of the program, so it stays valid after `PQfinish`. These parts differ:

- `PQgetssl`, `PQsslStruct` and `PQgetgssctx` return an address that tells whether the connection has such a structure. A ZX program cannot call OpenSSL or GSSAPI with it.
- `PQtrace` writes to the given stream after each libpq call.
- A notice or event function can read its connection, but not run commands on it or close it.
- `PQsocket` gives the number of the socket for `PQsocketPoll`. Do not close it.
- `lo_import`, `lo_export`, service files, password files and certificates use the files of the computer, as libpq does.
- `PQregisterThreadLock` and `PQsetSSLKeyPassHook_OpenSSL` apply to the runtime of the program.

`python3 -B build-linux.py --server` also gets a PostgreSQL server and a Kerberos service for the tests. `python3 -B tests/engine.py` starts both in a temporary folder, runs `connection.c`, `queries.c`, `streams.c` and `objects.c` natively and from saved ZX images, compares the text and stops the servers.

## Escaping and encodings

Include `<libpq-fe.h>` in a Ziran C99 client. `PQescapeBytea` returns SQL literal content using libpq's initial connection-free settings. Its length includes the terminator. `PQunescapeBytea` decodes server output (hex or escape format) and reports the binary length. Free either buffer with `PQfreemem`. SQL parsing removes a quoting layer, so the functions are not direct inverses. `PQmblen` predicts the first character's byte count and `PQmblenBounded` stops at NUL. Neither validates encoding.

Import `libpq.c` for managed values. Pass byte arrays to escape, strings to decode, and UTF-8 strings with a PostgreSQL encoding ID to measure (6 for UTF-8). The adapter releases buffers and returns null on invalid argument types or allocation failure. Use C for raw non-UTF-8 input.

## Expandable buffers in C99

`<libpq-fe.h>` and `<pqexpbuffer.h>` expose the PostgreSQL 17.4 buffer API. Pair `createPQExpBuffer` with `destroyPQExpBuffer` for a heap object. For a caller-owned `PQExpBufferData`, pair `initPQExpBuffer` with `termPQExpBuffer`.

```c
PQExpBufferData b;
initPQExpBuffer(&b);
appendPQExpBuffer(&b, "item %d", 7);
appendBinaryPQExpBuffer(&b, "a\0b", 3);
if (!PQExpBufferDataBroken(b)) {
  fwrite(b.data, 1, b.len, stdout);
}
termPQExpBuffer(&b);
```

`len` excludes the final NUL. Growth can move `data`. An allocation, size or format failure leaves a broken buffer with zero capacity and a readable empty string. `resetPQExpBuffer` and `printfPQExpBuffer` can reinitialize it. `appendPQExpBufferVA` returns false when the caller should retry with a fresh argument list and the original `errno`. On true, check `PQExpBufferBroken` for failure.

The implementation adapts `pqexpbuffer.c` and `pqexpbuffer.h` under the PostgreSQL License. It uses C99 memory and formatting operations with PostgreSQL’s capacity and retry rules. Conversions depend on the runtime’s `vsnprintf`, with `%m` expanded from `strerror`. `tests/buffer.sh /absolute/path/to/postgresql-17.4` runs the same client against the upstream buffer object, native C99 and ZX.

## Encodings and string escaping

`pg_char_to_encoding("UTF-8")` returns 6. `pg_encoding_to_char(6)` returns the static name `UTF8`. Unknown names return −1 and unknown IDs return an empty string. `pg_valid_server_encoding` returns the ID or −1, while `pg_valid_server_encoding_id` returns 1 or 0. For example, SJIS (35) is client-only. `PQenv2encoding()` reads `PGCLIENTENCODING` and returns SQL_ASCII (0) for an unset, empty or unknown value.

`PQdsplen(text, id)` measures the first character in display columns. Provide the full predicted byte count in C, even for malformed input. PostgreSQL decodes UTF-8 without validation and gives nonspacing characters precedence over wide ones. The module uses PostgreSQL 17.4 `encnames.c`, `wchar.c` and its generated Unicode intervals because the bytes module validates UTF-8 and does not supply these display rules.

`PQescapeString(out, src, n)` needs `2*n + 1` bytes of output space. It stops at NUL or `n` bytes and returns the output length excluding NUL. Managed `PQescapeString(text)` returns the escaped string. Both forms double single quotes and backslashes without adding delimiters. These are libpq’s initial SQL_ASCII settings, independent of `PQenv2encoding()`. They cannot account for a live connection’s settings. Use query parameters for untrusted data.

From the SDK run `./ziran run modules/libpq/tests/encoding.c` and `./ziran run modules/libpq/tests/encoding.ts`. The native reference suite also compares every Unicode scalar and all first and second byte pairs across encoding IDs.

## Parse connection strings in C99

`PQconninfoParse("postgresql://[::1],db:5000/catalog", &error)` returns a table of `PQconninfoOption` records ending at a null `keyword`. Here `host` is `::1,db` and `port` is `,5000`. Keyword strings such as `dbname='two words'` use libpq quoting and backslash rules. Later assignments replace earlier ones. Omitted options have a null `val`. The parser reads no environment variables or service files and opens no connections.

On success, release the table and its copied values with `PQconninfoFree`. Treat metadata as read-only. On failure the result is null. Pass a `char **` for a diagnostic to release with `PQfreemem`, or pass `NULL` to omit it. Diagnostics can contain input text.

The parser adapts PostgreSQL 17.4 `fe-connect.c` under the PostgreSQL License, using the bytes module's `zx_hex_digit` after splitting URI components. The option metadata matches the reference build below, including its SSL and GSS defaults. Run `./ziran run modules/libpq/tests/conninfo.c` from the SDK.

## Inspect client defaults in C99

`PQconndefaults()` returns an independently owned option table. Release it with `PQconninfoFree`. Values from a `PGSERVICE` section take precedence over the corresponding environment variables, which take precedence over compiled defaults. Empty environment values count as set. When no user is specified, the client asks the runtime for the effective account. The table can contain sensitive values. Avoid logging it.

Service lookup uses `PGSERVICEFILE` or the user’s `.pg_service.conf`, then `pg_service.conf` in `PGSYSCONFDIR` or the reference build’s `/usr/local/pgsql/etc`. ZX reads files in its image filesystem. As in PostgreSQL 17.4 `fe-connect.c`, a service syntax error stops file processing and preserves preceding entries. No connection is made. `PQlibVersion()` reports the compatibility version `170004` following `fe-misc.c`.

Run `tests/defaults.sh /absolute/path/to/postgresql-17.4` to compare all option values with the pinned library in isolated environments. The fixture checks the implicit user against each runtime’s effective account before comparing the remaining values.

## Construct results in C99

Create a `PGresult` with `PQmakeEmptyPGresult(NULL, status)` and supply `PGresAttDesc` columns once with `PQsetResultAttrs`. `PQsetvalue` copies exactly the specified bytes. Write at row `PQntuples(result)` to append a row with all other columns initially NULL. Check each setter for failure. A NULL pointer or length −1 stores SQL NULL. Use `PQgetisnull` to distinguish it from a zero-length value and `PQgetlength` for binary data.

The result owns names, values and `PQresultAlloc` storage until `PQclear`. `PQcopyResult` with `PG_COPYRES_TUPLES` makes an independent copy including metadata. `PQresultMemorySize` counts this implementation's allocations.

`PQcmdStatus` returns the command tag. `PQcmdTuples` reads the affected count from that tag, independently of `PQntuples`. `PQoidStatus` and `PQoidValue` read the OID from an INSERT tag. `PQnparams` and `PQparamtype` describe prepared statement parameters. `PQresultErrorMessage` and `PQresultErrorField` expose diagnostics. Hand-built results start with an empty tag and no parameters or diagnostics. Copies retain the tag even with zero flags and omit parameters and diagnostics.

The accessors follow PostgreSQL 17.4 `fe-exec.c` and `postgres_ext.h`. The fixture uses `libpq-int.h` in the reference build to populate metadata normally supplied by the wire protocol. Applications should treat `PGresult` as opaque.

`PQresultVerboseErrorMessage(result, PQERRORS_VERBOSE, PQSHOW_CONTEXT_ERRORS)` formats a separate diagnostic string with SQLSTATE, query position and available object and source details. Free it with `PQfreemem` even if the result has already been cleared. The C99 formatter adapts PostgreSQL 17.4 `fe-exec.c` and `fe-protocol3.c` under the PostgreSQL License and uses the module’s expandable buffers and character widths. Labels use English.

Run `./ziran run modules/libpq/tests/results.c` from the SDK. The reference script runs the same checks against upstream 17.4 and the portable header.

## Print results in C99

`PQprintOpt opt = {0}; opt.header = opt.align = 1; opt.fieldSep = "|";` sets up an aligned table. Call `PQprint(stdout, result, &opt)` before `PQclear`. Set `expanded` for one record per block or `html3` for HTML tables. PostgreSQL's HTML format inserts names and values verbatim. Use trusted content. ZX writes directly to the stream and does not launch a terminal pager.

`PQprintTuples(result, stdout, 1, 0, 8)` prints headings and bordered rows with a minimum field width of eight bytes. `PQdisplayTuples(result, stdout, 1, "|", 1, 0)` sizes columns from the data and includes a row count. All three leave the stream and result owned by the caller.

The implementation adapts PostgreSQL 17.4 `fe-print.c` under the PostgreSQL License. It reuses the result accessors and keeps only per-column formatting state. Run `tests/print.sh /absolute/path/to/postgresql-17.4` in the SDK checkout to compare native and ZX output byte for byte with the reference library.

## Result events in C99

Include `<libpq-fe.h>` on ZX. It also exposes the event API from `libpq-events.h`. Events work on connections as in libpq. Without a server, use the module-specific `PGconn *ctx = pq_event_context()` to own registrations. Check for NULL, register each callback once with `PQregisterEventProc`, and pass `ctx` to `PQmakeEmptyPGresult`. After filling the result, call `PQfireResultCreateEvents(ctx, result)`. A retry calls only handlers that have yet to succeed.

`PQsetInstanceData` and `PQinstanceData` store and retrieve a pointer per registered callback on the context. `PQresultSetInstanceData` and `PQresultInstanceData` do the same on a result. The application owns these pointers. `PG_COPYRES_EVENTS` copies registrations and calls initialized handlers with `PGEVT_RESULTCOPY` after copying any requested tuples. Each handler sets its own destination data. `PQclear` fires destruction callbacks only for successfully initialized handlers. `PQfinish(ctx)` releases the context independently. Keep callback pass-through data valid until all results and the context are released.

The implementation follows PostgreSQL 17.4 `libpq-events.c` and `fe-exec.c` under the PostgreSQL License. The reference fixture obtains a native `PGconn` with an invalid option that fails before network access.

## Reuse and verification

The BSD-3-Clause Ziran bytes module supplies hex digits. Its strict decoder and validating UTF-8 routines do not implement PostgreSQL's malformed-pair consumption or encoding width rules. The portable adapter follows PostgreSQL 17.4 `src/interfaces/libpq/fe-exec.c`, `fe-misc.c` and `src/common/wchar.c` (PostgreSQL License, see LICENSE). These parts need no installed client or server.

Build the [17.4 source distribution](https://ftp.postgresql.org/pub/source/v17.4/) with `./configure --without-icu --without-readline --without-zlib` and `make -C src/interfaces/libpq`. Run `tests/reference.sh /absolute/path/to/postgresql-17.4` to compare binary transcripts. Run `./ziran run modules/libpq/tests/client.c` from the SDK for a portable client check.
