# Changelog

## [Unreleased]

- Read command tags, affected row counts, INSERT OIDs, parameter types and error fields from C99 results.
- Parse PostgreSQL URI and keyword connection strings offline with PQconninfoParse and PQconninfoFree.
- Build and copy PostgreSQL results and read field metadata, binary values and SQL NULLs in C99.
- Escape and decode PostgreSQL bytea and measure multibyte characters on ZX.
