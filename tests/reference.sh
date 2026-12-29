#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
pg=${1:?Pass the absolute path to a built PostgreSQL 17.4 source tree}/src
lib=$pg/interfaces/libpq
work=$(mktemp -d "$TMPDIR/libpq-test.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
cc -std=c99 -DREFERENCE -I"$lib" -I"$pg/include" tests/reference.c -L"$lib" -Wl,-rpath,"$lib" -lpq -o "$work/reference"
cc -std=c99 -Wall -Wextra -Werror -I. tests/reference.c -o "$work/module"
"$work/reference" > "$work/expected"
"$work/module" > "$work/actual"
cmp "$work/expected" "$work/actual"
cc -std=c99 -DREFERENCE -I"$lib" -I"$pg/include" tests/results.c -L"$lib" -Wl,-rpath,"$lib" -lpq -o "$work/results-reference"
cc -std=c99 -Wall -Wextra -Werror -I. tests/results.c -o "$work/results-module"
"$work/results-reference"
"$work/results-module"
cc -std=c99 -DREFERENCE -I"$lib" -I"$pg/include" tests/conninfo.c -L"$lib" -Wl,-rpath,"$lib" -lpq -o "$work/conninfo-reference"
cc -std=c99 -Wall -Wextra -Werror -I. tests/conninfo.c -o "$work/conninfo-module"
env -i PGUSER=fixture "$work/conninfo-reference"
env -i PGUSER=fixture "$work/conninfo-module"
cc -std=c99 -DREFERENCE -I"$lib" -I"$pg/include" tests/encoding.c -L"$lib" -Wl,-rpath,"$lib" -lpq -o "$work/encoding-reference"
cc -std=c99 -Wall -Wextra -Werror -I. tests/encoding.c -o "$work/encoding-module"
for name in '' UTF-8 windows-932 bogus; do
  PGCLIENTENCODING=$name "$work/encoding-reference"
  PGCLIENTENCODING=$name "$work/encoding-module"
done
tests/print.sh "$1"
tests/defaults.sh "$1"
tests/buffer.sh "$1"
