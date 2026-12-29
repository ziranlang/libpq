#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
pg=${1:?Pass the absolute path to a built PostgreSQL 17.4 source tree}/src
lib=$pg/interfaces/libpq
work=$(mktemp -d "$TMPDIR/libpq-print.XXXXXXXX")
trap 'rm -r "$work"' EXIT
cc -std=c99 -DREFERENCE -I"$lib" -I"$pg/include" tests/print.c -L"$lib" -Wl,-rpath,"$lib" -lpq -o "$work/reference"
cc -std=c99 -Wall -Wextra -Werror -I. tests/print.c -o "$work/module"
"$work/reference" > "$work/expected"
"$work/module" > "$work/actual"
cmp "$work/expected" "$work/actual"
(cd ../.. && ./ziran run modules/libpq/tests/print.c) > "$work/zx"
cmp "$work/expected" "$work/zx"
