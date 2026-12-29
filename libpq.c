#include "libpq-fe.h"
#include <zx.h>

static Value escape(Value ctx, Value args) {
  (void)ctx;
  Value input = zx_get(args, 0);
  if (!zxv_is_array(input) && !zxv_is_bytes(input)) {
    return zx_null();
  }
  int n = zx_length(input);
  unsigned char *bytes = malloc(n ? n : 1);
  if (!bytes) {
    return zx_null();
  }
  for (int i = 0; i < n; ++i) {
    Value item = zx_get(input, i);
    double x = zxv_is_number(item) ? zxv_as_number(item) : -1;
    if (!(x >= 0 && x <= 255 && x == (int)x)) {
      free(bytes);
      return zx_null();
    }
    bytes[i] = (unsigned char)x;
  }
  size_t length;
  unsigned char *escaped = PQescapeBytea(bytes, n, &length);
  free(bytes);
  if (!escaped) {
    return zx_null();
  }
  Value result = zxv_string((const char *)escaped);
  PQfreemem(escaped);
  return result;
}

static Value unescape(Value ctx, Value args) {
  (void)ctx;
  Value text = zx_get(args, 0);
  if (!zxv_is_string(text)) {
    return zx_null();
  }
  char *src = zxv_utf8(text);
  size_t n;
  unsigned char *bytes = PQunescapeBytea((const unsigned char *)src, &n);
  free(src);
  if (!bytes) {
    return zx_null();
  }
  Value result = zxv_array();
  for (size_t i = 0; i < n; ++i) {
    zxv_set(result, zxv_number(i), zxv_number(bytes[i]));
  }
  PQfreemem(bytes);
  return result;
}

static int encoding_id(Value value, int *id) {
  if (!zxv_is_number(value)) {
    return 0;
  }
  double x = zxv_as_number(value);
  if (!(x >= -2147483648.0 && x <= 2147483647.0 && x == (int)x)) {
    return 0;
  }
  *id = (int)x;
  return 1;
}

static Value by_id(Value validate, Value args) {
  int id;
  if (!encoding_id(zx_get(args, 0), &id)) {
    return zx_null();
  }
  if (zxv_truth(validate)) {
    return zxv_number(pg_valid_server_encoding_id(id));
  }
  return zxv_string(pg_encoding_to_char(id));
}

static Value by_name(Value server, Value args) {
  Value name = zx_get(args, 0);
  if (!zxv_is_string(name)) {
    return zx_null();
  }
  char *s = zxv_utf8(name);
  if (!s) {
    return zx_null();
  }
  int id = zxv_truth(server) ? pg_valid_server_encoding(s) : pg_char_to_encoding(s);
  free(s);
  return zxv_number(id);
}

static Value environment(Value ctx, Value args) {
  (void)ctx;
  (void)args;
  return zxv_number(PQenv2encoding());
}

static Value escape_string(Value ctx, Value args) {
  (void)ctx;
  Value text = zx_get(args, 0);
  if (!zxv_is_string(text)) {
    return zx_null();
  }
  char *s = zxv_utf8(text);
  if (!s) {
    return zx_null();
  }
  size_t n = strlen(s);
  char *out = n <= ((size_t)-1 - 1) / 2 ? malloc(2 * n + 1) : NULL;
  if (out) {
    PQescapeString(out, s, n);
  }
  free(s);
  if (!out) {
    return zx_null();
  }
  Value result = zxv_string(out);
  free(out);
  return result;
}

static Value width(Value mode, Value args) {
  Value text = zx_get(args, 0);
  int id;
  if (!zxv_is_string(text) || !encoding_id(zx_get(args, 1), &id)) {
    return zx_null();
  }
  char *src = zxv_utf8(text);
  if (!src) {
    return zx_null();
  }
  int op = (int)zxv_as_number(mode);
  int n = op == 2   ? PQdsplen(src, id)
          : op == 1 ? PQmblenBounded(src, id)
                    : PQmblen(src, id);
  free(src);
  return zxv_number(n);
}

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const PQenv2encoding: () => number;\n"
      "export declare const pg_valid_server_encoding_id: (id: number) => number | "
      "null;\n"
      "export declare const pg_encoding_to_char: (id: number) => string | null;\n"
      "export declare const pg_valid_server_encoding: (name: string) => number | "
      "null;\n"
      "export declare const pg_char_to_encoding: (name: string) => number | null;\n"
      "export declare const PQescapeString: (text: string) => string | null;\n"
      "export declare const PQdsplen: (text: string, encoding: number) => number | "
      "null;\n"
      "export declare const PQescapeBytea: (bytes: number[]) => string | null;\n"
      "export declare const PQunescapeBytea: (text: string) => number[] | null;\n"
      "export declare const PQmblen: (text: string, encoding: number) => number | "
      "null;\n"
      "export declare const PQmblenBounded: (text: string, encoding: number) => number "
      "| null;\n");
  zxv_export("PQescapeBytea", zxv_bind(escape, zx_null()));
  zxv_export("PQunescapeBytea", zxv_bind(unescape, zx_null()));
  zxv_export("PQmblen", zxv_bind(width, zxv_number(0)));
  zxv_export("PQmblenBounded", zxv_bind(width, zxv_number(1)));
  zxv_export("PQdsplen", zxv_bind(width, zxv_number(2)));
  zxv_export("PQescapeString", zxv_bind(escape_string, zx_null()));
  zxv_export("pg_char_to_encoding", zxv_bind(by_name, zx_bool(0)));
  zxv_export("pg_valid_server_encoding", zxv_bind(by_name, zx_bool(1)));
  zxv_export("pg_encoding_to_char", zxv_bind(by_id, zx_bool(0)));
  zxv_export("pg_valid_server_encoding_id", zxv_bind(by_id, zx_bool(1)));
  zxv_export("PQenv2encoding", zxv_bind(environment, zx_null()));
}
