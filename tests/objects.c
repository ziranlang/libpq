/* Large objects, and files that go in and out of them. */
#include "show.h"
#ifndef INV_READ
#define INV_WRITE 0x00020000
#define INV_READ 0x00040000
#endif

static void show_object(PGconn *conn, Oid object) {
  char sql[80];
  snprintf(sql, sizeof sql, "SELECT encode(lo_get(%u), 'escape') AS data", object);
  PGresult *r = PQexec(conn, sql);
  printf("  %s\n", PQntuples(r) ? PQgetvalue(r, 0, 0) : PQerrorMessage(conn));
  PQclear(r);
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  const char *folder = getenv("PQ_TEST_DIR");
  char path[500], buffer[40];
  PGconn *conn = test_connection();
  PQclear(PQexec(conn,
                 "SELECT lo_unlink(oid) FROM pg_largeobject_metadata WHERE oid IN "
                 "(70001, 70002)"));
  PQclear(PQexec(conn, "BEGIN"));
  Oid named = lo_create(conn, 70001), any = lo_creat(conn, INV_READ | INV_WRITE);
  printf("created %u, another %d, twice %u\n", named, any != 0 && any != named,
         lo_create(conn, 0) != 0);
  int fd = lo_open(conn, named, INV_READ | INV_WRITE);
  printf("open %d, write %d", fd, lo_write(conn, fd, "The quick\0brown fox", 19));
  printf(", at %d", lo_tell(conn, fd));
  printf(", back to %d", lo_lseek(conn, fd, 4, SEEK_SET));
  int length = lo_read(conn, fd, buffer, 5);
  printf(", read %d \"%.*s\"", length, length, buffer);
  printf(", at %d\n", lo_tell(conn, fd));
  printf("far seek %lld", (long long)lo_lseek64(conn, fd, 5000000000LL, SEEK_SET));
  printf(", at %lld", (long long)lo_tell64(conn, fd));
  printf(", write %d", lo_write(conn, fd, "far", 3));
  printf(", end %lld\n", (long long)lo_lseek64(conn, fd, 0, SEEK_END));
  printf("truncate %d", lo_truncate64(conn, fd, 4000000000LL));
  printf(", end %lld", (long long)lo_lseek64(conn, fd, 0, SEEK_END));
  printf(", truncate %d", lo_truncate(conn, fd, 9));
  printf(", end %d", lo_lseek(conn, fd, 0, SEEK_END));
  printf(", read at the end %d", lo_read(conn, fd, buffer, sizeof buffer));
  printf(", close %d\n", lo_close(conn, fd));
  show_object(conn, named);
  snprintf(path, sizeof path, "%s/object", folder);
  printf("export %d\n", lo_export(conn, named, path));
  Oid copy = lo_import(conn, path);
  printf("import %d, as %u\n", copy != 0, lo_import_with_oid(conn, path, 70002));
  show_object(conn, copy);
  show_object(conn, 70002);
  printf("unlink %d %d %d %d\n", lo_unlink(conn, named), lo_unlink(conn, any),
         lo_unlink(conn, copy), lo_unlink(conn, 70002));
  PQclear(PQexec(conn, "SAVEPOINT s"));
  printf("missing object %d", lo_open(conn, 1, INV_READ));
  printf(": %s", PQerrorMessage(conn));
  PQclear(PQexec(conn, "ROLLBACK TO s"));
  printf("missing file %u", lo_import(conn, "/nonexistent/file"));
  show_line(" ", PQerrorMessage(conn));
  PQclear(PQexec(conn, "ROLLBACK"));
  PQfinish(conn);
  return 0;
}
