/* Connect to a server in every way, and read and change what a connection holds. */
#include "show.h"
#include <signal.h>

static const char *option(PQconninfoOption *options, const char *name) {
  for (PQconninfoOption *o = options; o && o->keyword; o++) {
    if (!strcmp(o->keyword, name)) {
      return o->val;
    }
  }
  return NULL;
}

/* A copy of the value that the test runner gave for a keyword. */
static char *given(const char *variable, const char *name) {
  PQconninfoOption *options = PQconninfoParse(getenv(variable), NULL);
  const char *value = option(options, name);
  char *copy = value ? strcpy(malloc(strlen(value) + 1), value) : NULL;
  PQconninfoFree(options);
  return copy;
}

static void describe(const char *label, PGconn *conn) {
  printf("%s: status %d, database %s, user %s, transaction %d, protocol %d, server %d, "
         "socket %d, process %d\n",
         label, PQstatus(conn), PQdb(conn), PQuser(conn), PQtransactionStatus(conn),
         PQprotocolVersion(conn), PQserverVersion(conn), PQsocket(conn) >= 0,
         PQbackendPID(conn) > 0);
}

static void details(PGconn *conn) {
  char *host = given("PQ_TEST", "host"), *port = given("PQ_TEST", "port");
  printf(
      "host %d, address \"%s\", port %d, password \"%s\", tty \"%s\", options \"%s\"\n",
      !strcmp(PQhost(conn), host), PQhostaddr(conn), !strcmp(PQport(conn), port),
      PQpass(conn), PQtty(conn), PQoptions(conn));
  printf(
      "needs password %d, used password %d, GSSAPI %d, encrypted %d %d, error \"%s\"\n",
      PQconnectionNeedsPassword(conn), PQconnectionUsedPassword(conn),
      PQconnectionUsedGSSAPI(conn), PQsslInUse(conn), PQgssEncInUse(conn),
      PQerrorMessage(conn));
  printf("version %s, encoding %s, strings %s, zone %s, unknown %s\n",
         PQparameterStatus(conn, "server_version"),
         PQparameterStatus(conn, "client_encoding"),
         PQparameterStatus(conn, "standard_conforming_strings"),
         PQparameterStatus(conn, "TimeZone"),
         shown(PQparameterStatus(conn, "nothing")));
  const char *zone = PQparameterStatus(conn, "TimeZone");
  PQclear(PQexec(conn, "SET TimeZone = 'Asia/Tokyo'"));
  printf("zone was kept %d, is %s\n", zone != NULL,
         PQparameterStatus(conn, "TimeZone"));
  PQconninfoOption *options = PQconninfo(conn);
  int count = 0;
  while (options[count].keyword) {
    count++;
  }
  printf("%d options, dbname %s, port %d, service %s, label %s, width %d\n", count,
         option(options, "dbname"), !strcmp(option(options, "port"), port),
         shown(option(options, "service")), options[1].label, options[1].dispsize);
  PQconninfoFree(options);
  printf("encoding %d", PQclientEncoding(conn));
  printf(", set %d", PQsetClientEncoding(conn, "LATIN1"));
  printf(", now %d %s", PQclientEncoding(conn),
         pg_encoding_to_char(PQclientEncoding(conn)));
  printf(", bad %d\n", PQsetClientEncoding(conn, "nonsense"));
  show_line("error", PQerrorMessage(conn));
  free(host);
  free(port);
}

static void ways(void) {
  char *host = given("PQ_TEST", "host"), *port = given("PQ_TEST", "port");
  const char *keywords[] = {"host", "port", "user", "dbname", "application_name", NULL};
  const char *values[] = {host, port, "tester", "postgres", "ways", NULL};
  PGconn *conn = PQconnectdbParams(keywords, values, 0);
  describe("parameters", conn);
  show_exec(conn, "SHOW application_name");
  PQfinish(conn);
  const char *names[] = {"dbname", "application_name", NULL};
  const char *texts[] = {getenv("PQ_TEST"), "expanded", NULL};
  conn = PQconnectdbParams(names, texts, 1);
  describe("expanded", conn);
  PQfinish(conn);
  conn = PQsetdbLogin(host, port, "-c work_mem=1MB", NULL, "postgres", "tester", NULL);
  describe("login", conn);
  show_exec(conn, "SHOW work_mem");
  PQfinish(conn);
  conn = PQsetdb(host, port, NULL, NULL, "nowhere");
  printf("login without a user %d\n", PQstatus(conn));
  PQfinish(conn);
  printf("ping %d %d", PQping(getenv("PQ_TEST")), PQpingParams(keywords, values, 0));
  printf(" %d %d\n", PQping("host=/nonexistent"), PQping("bad"));
  free(host);
  free(port);
}

/* Wait like a program with its own loop. */
static int wait_for(PGconn *conn, PostgresPollingStatusType state) {
  return PQsocketPoll(PQsocket(conn), state == PGRES_POLLING_READING,
                      state == PGRES_POLLING_WRITING,
                      PQgetCurrentTimeUSec() + 10000000) > 0;
}

static void steps(void) {
  const char *names[] = {"dbname", NULL}, *values[] = {getenv("PQ_TEST"), NULL};
  for (int way = 0; way < 2; way++) {
    PGconn *conn = way ? PQconnectStartParams(names, values, 1)
                       : PQconnectStart(getenv("PQ_TEST"));
    printf("started %d, status is not final %d\n", conn != NULL,
           PQstatus(conn) != CONNECTION_OK && PQstatus(conn) != CONNECTION_BAD);
    PostgresPollingStatusType state = PGRES_POLLING_WRITING;
    while (state == PGRES_POLLING_READING || state == PGRES_POLLING_WRITING) {
      CHECK(wait_for(conn, state));
      state = PQconnectPoll(conn);
    }
    printf("ended with %d\n", state);
    describe("steps", conn);
    int process = PQbackendPID(conn);
    PQreset(conn);
    printf("reset: status %d, new process %d\n", PQstatus(conn),
           process != PQbackendPID(conn));
    process = PQbackendPID(conn);
    printf("reset start %d\n", PQresetStart(conn));
    state = PGRES_POLLING_WRITING;
    while (state == PGRES_POLLING_READING || state == PGRES_POLLING_WRITING) {
      CHECK(wait_for(conn, state));
      state = PQresetPoll(conn);
    }
    printf("reset poll %d, new process %d\n", state, process != PQbackendPID(conn));
    PQfinish(conn);
  }
}

static void failures(void) {
  PGconn *conn = PQconnectdb("host=/nonexistent port=1 user=tester dbname=postgres");
  describe("failed", conn);
  show_line("error", PQerrorMessage(conn));
  PGresult *r = PQexec(conn, "SELECT 1");
  printf("exec %s\n", PQresStatus(PQresultStatus(r)));
  PQclear(r);
  r = PQmakeEmptyPGresult(conn, PGRES_FATAL_ERROR);
  show_line("empty result", PQresultErrorMessage(r));
  PQclear(r);
  PQfinish(conn);
  conn = PQconnectdb("nonsense");
  show_line("bad text", PQerrorMessage(conn));
  PQfinish(conn);
  PQfinish(NULL);
  show_line("no connection", PQerrorMessage(NULL));
  printf("no connection %d %d %d\n", PQstatus(NULL), PQsocket(NULL),
         PQtransactionStatus(NULL));
}

/* ---- notices ---- */

static void take_notice(void *data, const PGresult *r) {
  printf("notice %s: %s %s \"%s\"\n", (char *)data, PQresStatus(PQresultStatus(r)),
         PQresultErrorField(r, PG_DIAG_SQLSTATE),
         PQresultErrorField(r, PG_DIAG_MESSAGE_PRIMARY));
}

static void take_message(void *data, const char *message) {
  ++*(int *)data;
  printf("message %d: %s", *(int *)data, message);
}

static void notices(PGconn *conn) {
  const char *raise =
      "DO $$ BEGIN RAISE NOTICE 'one %', 1; RAISE WARNING 'two'; END $$";
  static int count;
  PQnoticeProcessor standard = PQsetNoticeProcessor(conn, take_message, &count);
  printf("standard processor %d, now ours %d\n", standard != NULL,
         PQsetNoticeProcessor(conn, NULL, NULL) == take_message);
  show_result("do", PQexec(conn, raise));
  PQnoticeReceiver receiver = PQsetNoticeReceiver(conn, take_notice, "here");
  printf("standard receiver %d\n", receiver != NULL);
  show_result("do", PQexec(conn, raise));
  printf("ours %d\n", PQsetNoticeReceiver(conn, receiver, NULL) == take_notice);
  show_result("do", PQexec(conn, raise));
  printf("%d messages, none without a connection %d\n", count,
         !PQsetNoticeReceiver(NULL, take_notice, NULL) &&
             !PQsetNoticeProcessor(NULL, take_message, NULL));
}

/* ---- passwords and certificates ---- */

static void passwords(PGconn *admin) {
  char text[600];
  snprintf(text, sizeof text, "%s user=locked", getenv("PQ_TEST"));
  PGconn *conn = PQconnectdb(text);
  printf("no password: %d, needed %d, message %d\n", PQstatus(conn),
         PQconnectionNeedsPassword(conn),
         strstr(PQerrorMessage(conn), PQnoPasswordSupplied) != NULL);
  PQfinish(conn);
  snprintf(text, sizeof text, "%s user=locked password='correct horse'",
           getenv("PQ_TEST"));
  conn = PQconnectdb(text);
  printf("password: %d, used %d, \"%s\"\n", PQstatus(conn),
         PQconnectionUsedPassword(conn), PQpass(conn));
  char *hash = PQencryptPassword("secret", "tester");
  printf("%s\n", hash);
  PQfreemem(hash);
  hash = PQencryptPasswordConn(conn, "secret", "tester", "md5");
  printf("%s\n", hash);
  PQfreemem(hash);
  hash = PQencryptPasswordConn(conn, "secret", "tester", NULL);
  printf("%.19s %d\n", hash, (int)strlen(hash));
  PQfreemem(hash);
  hash = PQencryptPasswordConn(conn, "secret", "tester", "rot13");
  printf("unknown method %d: %s", hash != NULL, PQerrorMessage(conn));
  PQfinish(conn);
  show_exec(admin, "DROP ROLE IF EXISTS changed");
  show_exec(admin, "CREATE ROLE changed LOGIN");
  show_result("change", PQchangePassword(admin, "changed", "new 'password'"));
  show_exec(admin, "SELECT rolpassword LIKE 'SCRAM-SHA-256$4096:%' FROM pg_authid "
                   "WHERE rolname = 'changed'");
  show_exec(admin, "DROP ROLE changed");
}

static int asked;

static int key_password(char *buffer, int size, PGconn *conn) {
  asked++;
  printf("password for the key of %s in %d bytes\n", PQuser(conn), size);
  /* The standard hook reads the option sslpassword. */
  int length = PQdefaultSSLKeyPassHook_OpenSSL(buffer, size, conn);
  printf("standard hook gave %d \"%s\"\n", length, buffer);
  strcpy(buffer, "open sesame");
  return (int)strlen(buffer);
}

static void encryption(PGconn *plain) {
  char text[2400];
  const char *keys = getenv("PQ_TEST_KEYS");
  PQinitOpenSSL(0, 0);
  PQinitSSL(1);
  printf("without encryption: %d %s, names %d, any library %s, struct %d %d %d\n",
         PQsslInUse(plain), shown(PQsslAttribute(plain, "protocol")),
         PQsslAttributeNames(plain)[0] != NULL, PQsslAttribute(NULL, "library"),
         PQsslStruct(plain, "OpenSSL") != NULL, PQgetssl(plain) != NULL,
         PQgetgssctx(plain) != NULL);
  snprintf(text, sizeof text,
           "%s user=certified sslcert=%s/client.crt sslkey=%s/client.key "
           "sslpassword=short",
           getenv("PQ_TEST_SSL"), keys, keys);
  printf("hook %d", PQgetSSLKeyPassHook_OpenSSL() != NULL);
  PQsetSSLKeyPassHook_OpenSSL(key_password);
  printf(" then %d\n", PQgetSSLKeyPassHook_OpenSSL() == key_password);
  PGconn *conn = PQconnectdb(text);
  describe("certificate", conn);
  printf("asked %d, %s\n", asked, PQerrorMessage(conn));
  printf(
      "in use %d, library %s, protocol %s, cipher %s, bits %s, alpn %s, unknown %s\n",
      PQsslInUse(conn), PQsslAttribute(conn, "library"),
      PQsslAttribute(conn, "protocol"), PQsslAttribute(conn, "cipher"),
      PQsslAttribute(conn, "key_bits"), PQsslAttribute(conn, "alpn"),
      shown(PQsslAttribute(conn, "nothing")));
  for (const char *const *name = PQsslAttributeNames(conn); *name; name++) {
    printf("%s ", *name);
  }
  printf("\nstructures %d %d %d\n", PQgetssl(conn) != NULL,
         PQgetssl(conn) == PQsslStruct(conn, "OpenSSL"),
         PQsslStruct(conn, "Other") != NULL);
  show_exec(conn, "SELECT ssl, version, client_dn FROM pg_stat_ssl WHERE pid = "
                  "pg_backend_pid()");
  PQfinish(conn);
  PQsetSSLKeyPassHook_OpenSSL(NULL);
  printf("hook %d\n", PQgetSSLKeyPassHook_OpenSSL() != NULL);
  conn = PQconnectdb(text);
  printf("wrong key password %d\n", PQstatus(conn));
  PQfinish(conn);
}

static int locks, unlocks;

static void take_lock(int acquire) {
  if (acquire) {
    locks++;
  } else {
    unlocks++;
  }
}

/* Kerberos tickets, with encryption and without. */
static void tickets(void) {
  static const char *const modes[] = {"gssencmode=require",
                                      "gssencmode=disable sslmode=disable"};
  pgthreadlock_t standard = PQregisterThreadLock(take_lock);
  for (int i = 0; i < 2; i++) {
    char text[600];
    snprintf(text, sizeof text, "%s %s", getenv("PQ_TEST_GSS"), modes[i]);
    PGconn *conn = PQconnectdb(text);
    describe(modes[i], conn);
    printf("%s\nencrypted %d, context %d, used %d, SSL %d\n", PQerrorMessage(conn),
           PQgssEncInUse(conn), PQgetgssctx(conn) != NULL, PQconnectionUsedGSSAPI(conn),
           PQsslInUse(conn));
    show_exec(conn,
              "SELECT gss_authenticated, principal, encrypted FROM pg_stat_gssapi "
              "WHERE pid = pg_backend_pid()");
    PQfinish(conn);
    printf("thread lock: used %d, balanced %d\n", locks > 0, locks == unlocks);
  }
  printf("standard lock %d", standard != NULL);
  printf(", ours %d\n", PQregisterThreadLock(NULL) == take_lock);
}

static volatile sig_atomic_t caught;

static void catch (int number) {
  caught = number;
}

/* Signal handling that libpq still exports for old programs. */
static void signals(void) {
  void (*old)(int) = pqsignal(SIGUSR1, catch);
  printf("handler %d", old == SIG_DFL);
  raise(SIGUSR1);
  printf(", caught %d", caught == SIGUSR1);
  printf(", ours %d", pqsignal(SIGUSR1, SIG_IGN) == catch);
  printf(", bad number %d\n", pqsignal(-1, catch) == SIG_ERR);
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  printf("thread safe %d\n", PQisthreadsafe());
  PGconn *conn = test_connection();
  describe("main", conn);
  details(conn);
  PQfinish(conn);
  ways();
  steps();
  failures();
  conn = test_connection();
  notices(conn);
  passwords(conn);
  encryption(conn);
  tickets();
  PQfinish(conn);
  signals();
  return 0;
}
