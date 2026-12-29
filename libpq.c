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

static Value width(Value bounded, Value args) {
  Value text = zx_get(args, 0), id = zx_get(args, 1);
  if (!zxv_is_string(text) || !zxv_is_number(id)) {
    return zx_null();
  }
  double x = zxv_as_number(id);
  if (!(x >= -2147483648.0 && x <= 2147483647.0 && x == (int)x)) {
    return zx_null();
  }
  char *src = zxv_utf8(text);
  if (!src) {
    return zx_null();
  }
  int n = zxv_truth(bounded) ? PQmblenBounded(src, (int)x) : PQmblen(src, (int)x);
  free(src);
  return zxv_number(n);
}

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const PQescapeBytea: (bytes: number[]) => string | null;\n"
      "export declare const PQunescapeBytea: (text: string) => number[] | null;\n"
      "export declare const PQmblen: (text: string, encoding: number) => number | "
      "null;\n"
      "export declare const PQmblenBounded: (text: string, encoding: number) => number "
      "| null;\n");
  zxv_export("PQescapeBytea", zxv_bind(escape, zx_null()));
  zxv_export("PQunescapeBytea", zxv_bind(unescape, zx_null()));
  zxv_export("PQmblen", zxv_bind(width, zx_bool(0)));
  zxv_export("PQmblenBounded", zxv_bind(width, zx_bool(1)));
}
