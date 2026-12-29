#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
pg=${1:?Pass an absolute PostgreSQL 17.4 source tree}/src
lib=$pg/interfaces/libpq
work=$(mktemp -d "$TMPDIR/libpq-defaults.XXXXXXXX")
trap 'rm -r "$work"' EXIT
cc -std=c99 -DREFERENCE -I"$lib" -I"$pg/include" tests/defaults.c -L"$lib" -Wl,-rpath,"$lib" -lpq -o "$work/reference"
cc -std=c99 -Wall -Wextra -Werror -I. tests/defaults.c -o "$work/module"
check_defaults() {
  (cd "$work" && env -i PATH="$PATH" HOME="$work" TMPDIR="$work" PGSYSCONFDIR=. LIBPQ_TEST_ISOLATED=1 "$@" "$work/reference") > "$work/expected"
  (cd "$work" && env -i PATH="$PATH" HOME="$work" TMPDIR="$work" PGSYSCONFDIR=. LIBPQ_TEST_ISOLATED=1 "$@" "$work/module") > "$work/native"
  diff -u "$work/expected" "$work/native"
  (cd ../.. && env -i PATH="$PATH" HOME="$work" TMPDIR="$work" PGSYSCONFDIR=. LIBPQ_TEST_ISOLATED=1 "$@" ./ziran run modules/libpq/tests/defaults.c) > "$work/zx"
  diff -u "$work/expected" "$work/zx"
}
check_defaults
check_defaults PGUSER=fixture PGHOST=local PGPORT= PGDATABASE=sample PGOPTIONS='-c x=y' PGCLIENTENCODING=UTF8 PGREQUIRESSL=1x
check_defaults PGUSER= PGSSLROOTCERT=system PGREQUIRESSL=0
check_defaults PGUSER=fixture PGSSLROOTCERT=system PGSSLMODE= PGREQUIRESSL=1
check_defaults PGUSER=fixture PGSERVICE=sample PGAPPNAME=ignored PGPORT=9000
check_defaults PGUSER=fixture PGSERVICE=broken PGSERVICEFILE="./.pg_service.conf" PGPORT=9000
check_defaults PGUSER=fixture PGSERVICE=system
check_defaults PGUSER=fixture PGSERVICE=system PGSERVICEFILE="./absent"
check_defaults PGUSER=fixture PGSERVICE=explicit PGSSLMODE=disable
check_defaults PGUSER=fixture PGSERVICE=unknown PGHOSTADDR=127.0.0.1 PGCONNECT_TIMEOUT=5 PGAPPNAME=demo PGCHANNELBINDING=prefer PGLOADBALANCEHOSTS=random PGTARGETSESSIONATTRS=read-write PGSSLMINPROTOCOLVERSION=TLSv1.3
check_defaults PGUSER=fixture PGSERVICE=sample PGREQUIRESSL=1
