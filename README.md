# PostgreSQL client utilities

Include `<libpq-fe.h>` in a Ziran C99 client. `PQescapeBytea` returns SQL literal content using libpq's initial connection-free settings. Its length includes the terminator. `PQunescapeBytea` decodes server output (hex or escape format) and reports the binary length. Free either buffer with `PQfreemem`. SQL parsing removes a quoting layer, so the functions are not direct inverses. `PQmblen` predicts the first character's byte count and `PQmblenBounded` stops at NUL. Neither validates encoding.

Import `libpq.c` for managed values. Pass byte arrays to escape, strings to decode, and UTF-8 strings with a PostgreSQL encoding ID to measure (6 for UTF-8). The adapter releases buffers and returns null on invalid argument types or allocation failure. Use C for raw non-UTF-8 input. This package has no connection or query API.

## Construct results in C99

Create a `PGresult` with `PQmakeEmptyPGresult(NULL, status)` and supply `PGresAttDesc` columns once with `PQsetResultAttrs`. `PQsetvalue` copies exactly the specified bytes. Write at row `PQntuples(result)` to append a row with all other columns initially NULL. Check each setter for failure. A NULL pointer or length −1 stores SQL NULL. Use `PQgetisnull` to distinguish it from a zero-length value and `PQgetlength` for binary data.

The result owns names, values and `PQresultAlloc` storage until `PQclear`. `PQcopyResult` with `PG_COPYRES_TUPLES` makes an independent copy including metadata. `PQresultMemorySize` counts this implementation's allocations. Only connection-free results are supported. No server, connection hooks or events are involved.

Run `./ziran run modules/libpq/tests/results.c` from the SDK. The reference script runs the same checks against upstream 17.4 and the portable header.

## Reuse and verification

The BSD-3-Clause Ziran bytes module supplies hex digits. Its strict decoder and validating UTF-8 routines do not implement PostgreSQL's malformed-pair consumption or encoding width rules. The portable adapter follows PostgreSQL 17.4 `src/interfaces/libpq/fe-exec.c`, `fe-misc.c` and `src/common/wchar.c` (PostgreSQL License, see LICENSE). It requires no installed client or server.

Build the [17.4 source distribution](https://ftp.postgresql.org/pub/source/v17.4/) with `./configure --without-icu --without-readline --without-zlib` and `make -C src/interfaces/libpq`. Run `tests/reference.sh /absolute/path/to/postgresql-17.4` to compare binary transcripts. Run `./ziran run modules/libpq/tests/client.c` from the SDK for a portable client check.
