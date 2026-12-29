#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
pg=${1:?Pass an absolute PostgreSQL 17.4 source tree}/src
lib=$pg/interfaces/libpq
work=$(mktemp -d "$TMPDIR/libpq-buffer.XXXXXXXX")
trap 'rm -r "$work"' EXIT
# appendPQExpBufferVA is declared in pqexpbuffer.h but hidden in libpq.so.
cc -std=c99 -DREFERENCE -I"$lib" -I"$pg/include" tests/client.c "$lib/pqexpbuffer.o" "$pg/port/libpgport.a" -L"$lib" -Wl,-rpath,"$lib" -lpq -lm -o "$work/reference"
cc -std=c99 -Wall -Wextra -Werror -I. tests/client.c -o "$work/module"
env -i PGUSER=fixture "$work/reference"
env -i PGUSER=fixture "$work/module"
cd ../..
env -i PATH="$PATH" HOME="$work" TMPDIR="$work" PGUSER=fixture ./ziran run modules/libpq/tests/client.c
