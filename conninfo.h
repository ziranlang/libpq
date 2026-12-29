#ifndef ZIRAN_LIBPQ_CONNINFO_H
#define ZIRAN_LIBPQ_CONNINFO_H
#include <stdio.h>
#include <pwd.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include "../bytes/ziran_bytes.h"

/* PostgreSQL 17.4 fe-connect.c, PostgreSQL License (see LICENSE).
 * Metadata is static. Only val belongs to an individual parse. */
typedef struct _PQconninfoOption {
  char *keyword, *envvar, *compiled, *val, *label, *dispchar;
  int dispsize;
} PQconninfoOption;

static inline void pq_option(PQconninfoOption *o, char *key, char *env, char *compiled,
                             char *label, char *display, int width) {
  o->keyword = key;
  o->envvar = env;
  o->compiled = compiled;
  o->label = label;
  o->dispchar = display;
  o->dispsize = width;
}

static inline PQconninfoOption *pq_options(void) {
  PQconninfoOption *options = calloc(41 + 1, sizeof(PQconninfoOption));
  if (!options) {
    return NULL;
  }
  pq_option(&options[0], "service", "PGSERVICE", NULL, "Database-Service", "", 20);
  pq_option(&options[1], "user", "PGUSER", NULL, "Database-User", "", 20);
  pq_option(&options[2], "password", "PGPASSWORD", NULL, "Database-Password", "*", 20);
  pq_option(&options[3], "passfile", "PGPASSFILE", NULL, "Database-Password-File", "",
            64);
  pq_option(&options[4], "channel_binding", "PGCHANNELBINDING", "disable",
            "Channel-Binding", "", 8);
  pq_option(&options[5], "connect_timeout", "PGCONNECT_TIMEOUT", NULL,
            "Connect-timeout", "", 10);
  pq_option(&options[6], "dbname", "PGDATABASE", NULL, "Database-Name", "", 20);
  pq_option(&options[7], "host", "PGHOST", NULL, "Database-Host", "", 40);
  pq_option(&options[8], "hostaddr", "PGHOSTADDR", NULL, "Database-Host-IP-Address", "",
            45);
  pq_option(&options[9], "port", "PGPORT", "5432", "Database-Port", "", 6);
  pq_option(&options[10], "client_encoding", "PGCLIENTENCODING", NULL,
            "Client-Encoding", "", 10);
  pq_option(&options[11], "options", "PGOPTIONS", "", "Backend-Options", "", 40);
  pq_option(&options[12], "application_name", "PGAPPNAME", NULL, "Application-Name", "",
            64);
  pq_option(&options[13], "fallback_application_name", NULL, NULL,
            "Fallback-Application-Name", "", 64);
  pq_option(&options[14], "keepalives", NULL, NULL, "TCP-Keepalives", "", 1);
  pq_option(&options[15], "keepalives_idle", NULL, NULL, "TCP-Keepalives-Idle", "", 10);
  pq_option(&options[16], "keepalives_interval", NULL, NULL, "TCP-Keepalives-Interval",
            "", 10);
  pq_option(&options[17], "keepalives_count", NULL, NULL, "TCP-Keepalives-Count", "",
            10);
  pq_option(&options[18], "tcp_user_timeout", NULL, NULL, "TCP-User-Timeout", "", 10);
  pq_option(&options[19], "sslmode", "PGSSLMODE", "disable", "SSL-Mode", "", 12);
  pq_option(&options[20], "sslnegotiation", "PGSSLNEGOTIATION", "postgres",
            "SSL-Negotiation", "", 9);
  pq_option(&options[21], "sslcompression", "PGSSLCOMPRESSION", "0", "SSL-Compression",
            "", 1);
  pq_option(&options[22], "sslcert", "PGSSLCERT", NULL, "SSL-Client-Cert", "", 64);
  pq_option(&options[23], "sslkey", "PGSSLKEY", NULL, "SSL-Client-Key", "", 64);
  pq_option(&options[24], "sslcertmode", "PGSSLCERTMODE", NULL, "SSL-Client-Cert-Mode",
            "", 8);
  pq_option(&options[25], "sslpassword", NULL, NULL, "SSL-Client-Key-Password", "*",
            20);
  pq_option(&options[26], "sslrootcert", "PGSSLROOTCERT", NULL, "SSL-Root-Certificate",
            "", 64);
  pq_option(&options[27], "sslcrl", "PGSSLCRL", NULL, "SSL-Revocation-List", "", 64);
  pq_option(&options[28], "sslcrldir", "PGSSLCRLDIR", NULL, "SSL-Revocation-List-Dir",
            "", 64);
  pq_option(&options[29], "sslsni", "PGSSLSNI", "1", "SSL-SNI", "", 1);
  pq_option(&options[30], "requirepeer", "PGREQUIREPEER", NULL, "Require-Peer", "", 10);
  pq_option(&options[31], "require_auth", "PGREQUIREAUTH", NULL, "Require-Auth", "",
            14);
  pq_option(&options[32], "ssl_min_protocol_version", "PGSSLMINPROTOCOLVERSION",
            "TLSv1.2", "SSL-Minimum-Protocol-Version", "", 8);
  pq_option(&options[33], "ssl_max_protocol_version", "PGSSLMAXPROTOCOLVERSION", NULL,
            "SSL-Maximum-Protocol-Version", "", 8);
  pq_option(&options[34], "gssencmode", "PGGSSENCMODE", "disable", "GSSENC-Mode", "",
            8);
  pq_option(&options[35], "krbsrvname", "PGKRBSRVNAME", "postgres",
            "Kerberos-service-name", "", 20);
  pq_option(&options[36], "gsslib", "PGGSSLIB", NULL, "GSS-library", "", 7);
  pq_option(&options[37], "gssdelegation", "PGGSSDELEGATION", "0", "GSS-delegation", "",
            1);
  pq_option(&options[38], "replication", NULL, NULL, "Replication", "D", 5);
  pq_option(&options[39], "target_session_attrs", "PGTARGETSESSIONATTRS", "any",
            "Target-Session-Attrs", "", 15);
  pq_option(&options[40], "load_balance_hosts", "PGLOADBALANCEHOSTS", "disable",
            "Load-Balance-Hosts", "", 8);
  return options;
}

static inline void PQconninfoFree(PQconninfoOption *options) {
  if (options) {
    for (int i = 0; options[i].keyword; i++) {
      free(options[i].val);
    }
    free(options);
  }
}

static inline int pq_info_error(char **err, const char *before, const char *detail,
                                const char *after) {
  if (err) {
    size_t a = strlen(before), b = strlen(detail), c = strlen(after);
    if (b > (size_t)-1 - a - c - 2) {
      return 0;
    }
    char *msg = malloc(a + b + c + 2);
    if (msg) {
      memcpy(msg, before, a);
      memcpy(msg + a, detail, b);
      memcpy(msg + a + b, after, c);
      msg[a + b + c] = '\n';
      msg[a + b + c + 1] = 0;
    }
    *err = msg;
  }
  return 0;
}

static inline int pq_info_oom(char **err) {
  return pq_info_error(err, "out of memory", "", "");
}

/* Decode after splitting delimiters. Keep the original token for diagnostics. */
static inline int pq_decode(char *out, const char *text, char **err) {
  const char *p = text;
  while (*p) {
    if (*p != '%') {
      *out++ = *p++;
      continue;
    }
    int hi = zx_hex_digit(p[1]);
    int lo = hi < 0 ? -1 : zx_hex_digit(p[2]);
    if (lo < 0) {
      return pq_info_error(err, "invalid percent-encoded token: \"", text, "\"");
    }
    if (!hi && !lo) {
      return pq_info_error(err, "forbidden value %00 in percent-encoded value: \"",
                           text, "\"");
    }
    *out++ = (char)(hi * 16 + lo);
    p += 3;
  }
  *out = 0;
  return 1;
}

static inline int pq_set_option(PQconninfoOption *option, const char *value,
                                char **err) {
  size_t n = strlen(value) + 1;
  char *copy = malloc(n);
  if (!copy) {
    return pq_info_oom(err);
  }
  memcpy(copy, value, n);
  free(option->val);
  option->val = copy;
  return 1;
}

static inline int pq_store(PQconninfoOption *opts, const char *key, const char *value,
                           char **err, int query) {
  if (!strcmp(key, "requiressl")) {
    key = "sslmode";
    value = value[0] == '1' ? "require" : "prefer";
  } else if (query && !strcmp(key, "ssl") && !strcmp(value, "true")) {
    key = "sslmode";
    value = "require";
  }
  for (int i = 0; opts[i].keyword; i++) {
    if (!strcmp(opts[i].keyword, key)) {
      return pq_set_option(&opts[i], value, err);
    }
  }
  return pq_info_error(
      err, query ? "invalid URI query parameter: \"" : "invalid connection option \"",
      key, "\"");
}

static inline int pq_space(char c) {
  return c == ' ' || (c >= '\t' && c <= '\r');
}

static inline int pq_keywords(PQconninfoOption *opts, char *p, char **err) {
  while (*p) {
    if (pq_space(*p)) {
      p++;
      continue;
    }
    char *key = p;
    while (*p && *p != '=' && !pq_space(*p)) {
      p++;
    }
    if (pq_space(*p)) {
      *p++ = 0;
      while (pq_space(*p)) {
        p++;
      }
    }
    if (*p != '=') {
      return pq_info_error(err, "missing \"=\" after \"", key,
                           "\" in connection info string");
    }
    *p++ = 0;
    while (pq_space(*p)) {
      p++;
    }
    char *value = p, *out = p;
    int quoted = *p == '\'';
    if (quoted) {
      p++;
    }
    while (*p && (quoted ? *p != '\'' : !pq_space(*p))) {
      if (*p == '\\') {
        p++;
        if (!*p) {
          break;
        }
      }
      *out++ = *p++;
    }
    if (quoted && !*p) {
      return pq_info_error(err, "unterminated quoted string in connection info string",
                           "", "");
    }
    if (*p) {
      p++;
    }
    *out = 0;
    if (!pq_store(opts, key, value, err, 0)) {
      return 0;
    }
  }
  return 1;
}

static inline int pq_params(PQconninfoOption *opts, char *p, char **err,
                            char *scratch) {
  while (*p) {
    char *key = p, *value = NULL;
    while (*p && *p != '&') {
      if (*p == '=') {
        if (value) {
          return pq_info_error(
              err, "extra key/value separator \"=\" in URI query parameter: \"", key,
              "\"");
        }
        *p = 0;
        value = p + 1;
      }
      p++;
    }
    if (*p) {
      *p++ = 0;
    }
    if (!value) {
      return pq_info_error(
          err, "missing key/value separator \"=\" in URI query parameter: \"", key,
          "\"");
    }
    char *decoded = scratch + strlen(key) + 1;
    if (!pq_decode(scratch, key, err) || !pq_decode(decoded, value, err) ||
        !pq_store(opts, scratch, decoded, err, 1)) {
      return 0;
    }
  }
  return 1;
}

static inline int pq_component(PQconninfoOption *opts, const char *key, char *text,
                               char **err, char *scratch) {
  return !*text ||
         (pq_decode(scratch, text, err) && pq_store(opts, key, scratch, err, 0));
}

static inline int pq_host_end(char c) {
  return !c || c == '/' || c == '?' || c == ',';
}

static inline int pq_uri(PQconninfoOption *opts, const char *uri, char *buf, int prefix,
                         char **err, char *hosts, char *ports, char *scratch) {
  char *p = buf + prefix, *at = p;
  while (*at && *at != '@' && *at != '/') {
    at++;
  }
  if (*at == '@') {
    *at = 0;
    char *sep = p;
    while (*sep && *sep != ':') {
      sep++;
    }
    if (*sep) {
      *sep++ = 0;
    }
    if (!pq_component(opts, "user", p, err, scratch) ||
        !pq_component(opts, "password", sep, err, scratch)) {
      return 0;
    }
    p = at + 1;
  }
  /* Preserve empty positions in both parallel lists before decoding. */
  char *h = hosts, *port = ports;
  for (;;) {
    if (*p == '[') {
      p++;
      if (*p == ']') {
        return pq_info_error(err, "IPv6 host address may not be empty in URI: \"", uri,
                             "\"");
      }
      while (*p && *p != ']') {
        *h++ = *p++;
      }
      if (!*p) {
        return pq_info_error(err,
                             "end of string reached when looking for matching \"]\" in "
                             "IPv6 host address in URI: \"",
                             uri, "\"");
      }
      p++;
      if (*p != ':' && !pq_host_end(*p)) {
        char msg[128];
        snprintf(msg, sizeof(msg),
                 "unexpected character \"%c\" at position %d in URI (expected \":\" or "
                 "\"/\"): \"",
                 *p, (int)(p - buf + 1));
        return pq_info_error(err, msg, uri, "\"");
      }
    } else {
      while (*p != ':' && !pq_host_end(*p)) {
        *h++ = *p++;
      }
    }
    if (*p == ':') {
      p++;
      while (!pq_host_end(*p)) {
        *port++ = *p++;
      }
    }
    if (*p != ',') {
      break;
    }
    p++;
    *h++ = ',';
    *port++ = ',';
  }
  *h = 0;
  *port = 0;
  if (!pq_component(opts, "host", hosts, err, scratch) ||
      !pq_component(opts, "port", ports, err, scratch)) {
    return 0;
  }
  if (*p == '/') {
    char *db = ++p;
    while (*p && *p != '?') {
      p++;
    }
    int query = *p != 0;
    *p = 0;
    if (!pq_component(opts, "dbname", db, err, scratch)) {
      return 0;
    }
    if (!query) {
      return 1;
    }
  } else if (!*p) {
    return 1;
  }
  return pq_params(opts, p + 1, err, scratch);
}

static inline PQconninfoOption *PQconninfoParse(const char *conninfo, char **errmsg) {
  if (errmsg) {
    *errmsg = NULL;
  }
  if (!conninfo) {
    return NULL;
  }
  size_t n = strlen(conninfo) + 1;
  int prefix = !strncmp(conninfo, "postgresql://", 13) ? 13
               : !strncmp(conninfo, "postgres://", 11) ? 11
                                                       : 0;
  size_t count = prefix ? 4 : 1;
  char *buf = n <= (size_t)-1 / count ? malloc(n * count) : NULL;
  PQconninfoOption *options = pq_options();
  if (!buf || !options) {
    free(buf);
    PQconninfoFree(options);
    pq_info_oom(errmsg);
    return NULL;
  }
  memcpy(buf, conninfo, n);
  int ok = prefix ? pq_uri(options, conninfo, buf, prefix, errmsg, buf + n, buf + 2 * n,
                           buf + 3 * n)
                  : pq_keywords(options, buf, errmsg);
  free(buf);
  if (!ok) {
    PQconninfoFree(options);
    return NULL;
  }
  return options;
}

/* PQconndefaults has no diagnostic channel. A missing or malformed service
 * stops the search but retains values already read from that section. */
static inline int pq_service_file(PQconninfoOption *opts, const char *path,
                                  const char *service) {
  FILE *file = fopen(path, "r");
  if (!file) {
    return 1;
  }
  char buf[1024];
  size_t n = strlen(service);
  int found = 0;
  while (fgets(buf, sizeof(buf), file)) {
    size_t len = strlen(buf);
    if (len >= sizeof(buf) - 1) {
      found = 1;
      break;
    }
    while (len && pq_space(buf[len - 1])) {
      buf[--len] = 0;
    }
    char *line = buf;
    while (pq_space(*line)) {
      line++;
    }
    if (!*line || *line == '#') {
      continue;
    }
    if (*line == '[') {
      if (found) {
        break;
      }
      found = !strncmp(line + 1, service, n) && line[n + 1] == ']';
      continue;
    }
    if (!found) {
      continue;
    }
    char *value = strchr(line, '=');
    if (!value) {
      break;
    }
    *value++ = 0;
    if (!strcmp(line, "service")) {
      break;
    }
    PQconninfoOption *o = opts;
    while (o->keyword && strcmp(o->keyword, line)) {
      o++;
    }
    if (!o->keyword) {
      break;
    }
    if (!o->val && !pq_set_option(o, value, NULL)) {
      fclose(file);
      return -1;
    }
  }
  fclose(file);
  return found;
}

static inline int pq_service_defaults(PQconninfoOption *opts, const char *service) {
  char path[1024];
  struct stat info;
  const char *file = getenv("PGSERVICEFILE");
  if (file) {
    snprintf(path, sizeof(path), "%s", file);
  } else {
    const char *home = getenv("HOME");
    if (!home || !*home) {
      struct passwd *pw = getpwuid(geteuid());
      home = pw ? pw->pw_dir : NULL;
    }
    if (home) {
      snprintf(path, sizeof(path), "%s/.pg_service.conf", home);
      if (!stat(path, &info)) {
        file = path;
      }
    }
  }
  if (file) {
    int status = pq_service_file(opts, path, service);
    if (status) {
      return status;
    }
  }
  const char *dir = getenv("PGSYSCONFDIR");
  snprintf(path, sizeof(path), "%s/pg_service.conf",
           dir ? dir : "/usr/local/pgsql/etc");
  return pq_service_file(opts, path, service);
}

static inline PQconninfoOption *PQconndefaults(void) {
  PQconninfoOption *opts = pq_options();
  if (!opts) {
    return NULL;
  }
  const char *service = getenv("PGSERVICE");
  if (service && pq_service_defaults(opts, service) < 0) {
    PQconninfoFree(opts);
    return NULL;
  }
  PQconninfoOption *default_mode = NULL;
  const char *root = NULL;
  for (PQconninfoOption *o = opts; o->keyword; o++) {
    if (!o->val) {
      const char *value = o->envvar ? getenv(o->envvar) : NULL;
      if (!value && !strcmp(o->keyword, "sslmode")) {
        const char *legacy = getenv("PGREQUIRESSL");
        if (legacy && *legacy == '1') {
          value = "require";
        } else {
          default_mode = o;
        }
      }
      if (!value) {
        value = o->compiled;
      }
      if (!value && !strcmp(o->keyword, "user")) {
        struct passwd *pw = getpwuid(geteuid());
        if (pw) {
          value = pw->pw_name;
        }
      }
      if (value && !pq_set_option(o, value, NULL)) {
        PQconninfoFree(opts);
        return NULL;
      }
    }
    if (!strcmp(o->keyword, "sslrootcert")) {
      root = o->val;
    }
  }
  if (default_mode && root && !strcmp(root, "system") &&
      !pq_set_option(default_mode, "verify-full", NULL)) {
    PQconninfoFree(opts);
    return NULL;
  }
  return opts;
}
#endif
