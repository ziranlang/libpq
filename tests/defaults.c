#define _POSIX_C_SOURCE 200809L
#include <libpq-fe.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Only run with the isolated environments in defaults.sh. Never emit secrets. */
int main(void) {
  if (!getenv("LIBPQ_TEST_ISOLATED")) {
    return 12;
  }
  if (PQlibVersion() != 170004) {
    return 1;
  }
  /* ZX has an image-local filesystem. Produce the same service files with
   * the C API in each runtime, inside a fresh private directory. */
  const char *dir = "services";
  if (setenv("HOME", ".", 1)) {
    return 11;
  }
  if (mkdir(dir, 0700) || chdir(dir)) {
    return 5;
  }
  FILE *file = fopen(".pg_service.conf", "w");
  if (!file) {
    return 6;
  }
  fputs("[other]\n"
        "port=1\n"
        "  [sample]\n"
        "  # A duplicate does not replace the first value\n"
        "port=7001\n"
        "port=7002\n"
        "application_name=with spaces\n"
        "sslrootcert=system\n"
        "[broken]\n"
        "dbname=retained\n"
        "service=sample\n"
        "port=123\n"
        "[explicit]\n"
        "sslmode=prefer\n"
        "sslrootcert=system\n",
        file);
  if (fclose(file)) {
    return 7;
  }
  file = fopen("pg_service.conf", "w");
  if (!file) {
    return 8;
  }
  fputs("[system]\nport=8000\n", file);
  if (fclose(file)) {
    return 9;
  }
  PQconninfoOption *opts = PQconndefaults();
  if (!opts) {
    return 2;
  }
  for (int i = 0; opts[i].keyword; i++) {
    PQconninfoOption *o = &opts[i];
    const char *v = o->val;
    if (!strcmp(o->keyword, "user") && !getenv("PGUSER") && !getenv("PGSERVICE")) {
      struct passwd *pw = getpwuid(geteuid());
      if (pw ? (!v || strcmp(v, pw->pw_name)) : v != NULL) {
        return 3;
      }
      v = "<effective account>";
    }
    if (v && *o->dispchar == '*') {
      return 4;
    }
    printf("%s=%s%s\n", o->keyword, v ? "+" : "-", v ? v : "");
  }
  PQconninfoFree(opts);
  if (remove(".pg_service.conf") || remove("pg_service.conf") || chdir("..") ||
      rmdir(dir)) {
    return 10;
  }
  return 0;
}
