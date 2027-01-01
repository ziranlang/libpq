# Changelog

## [Unreleased]

- Read results, above all rows one by one, copy data and escape texts faster on ZX.
- Use the shared SQL core. A result keeps its values in a few large blocks instead of two allocations per value.
- Connect to PostgreSQL servers from ZX on Linux with every function of libpq 17.4: queries, pipelines, COPY, notifications, large objects, SSL and Kerberos.
- Format PostgreSQL result errors with selectable verbosity, context and query carets in C99.
- Build and reuse expandable PostgreSQL text and binary buffers in C99.
- Inspect PostgreSQL connection defaults from service files, environment settings and the effective account in C99.
- Print PostgreSQL results as text, expanded records or HTML tables from C99.
- Register C99 result callbacks and track instance data across creation, copying and cleanup.
- Look up PostgreSQL encodings, measure display width and escape SQL string content offline in C99 and managed ZX.
- Read command tags, affected row counts, INSERT OIDs, parameter types and error fields from C99 results.
- Parse PostgreSQL URI and keyword connection strings offline with PQconninfoParse and PQconninfoFree.
- Build and copy PostgreSQL results and read field metadata, binary values and SQL NULLs in C99.
- Escape and decode PostgreSQL bytea and measure multibyte characters on ZX.
