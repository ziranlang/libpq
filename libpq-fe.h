#ifndef ZIRAN_LIBPQ_FE_H
#define ZIRAN_LIBPQ_FE_H
#include <stdlib.h>
#include <string.h>
#include "../bytes/ziran_bytes.h"

/* Connection-free libpq uses octal and doubles SQL backslashes. */
static inline unsigned char *PQescapeBytea(const unsigned char *src, size_t n,
                                           size_t *length) {
  size_t size = 1;
  for (size_t i = 0; i < n; ++i) {
    unsigned c = src[i];
    size_t add = c < 32 || c > 126 ? 5 : c == '\\' ? 4 : c == '\'' ? 2 : 1;
    if (size > (size_t)-1 - add) {
      return NULL;
    }
    size += add;
  }
  *length = size;
  unsigned char *out = malloc(size);
  if (!out) {
    return NULL;
  }
  size_t j = 0;
  for (size_t i = 0; i < n; ++i) {
    unsigned c = src[i];
    if (c < 32 || c > 126) {
      out[j++] = '\\';
      out[j++] = '\\';
      out[j++] = '0' + (c >> 6);
      out[j++] = '0' + ((c >> 3) & 7);
      out[j++] = '0' + (c & 7);
    } else {
      if (c == '\\') {
        out[j++] = c;
        out[j++] = c;
        out[j++] = c;
      }
      if (c == '\'') {
        out[j++] = c;
      }
      out[j++] = c;
    }
  }
  out[j] = 0;
  return out;
}

static inline unsigned char *PQunescapeBytea(const unsigned char *s, size_t *length) {
  if (!s) {
    return NULL;
  }
  int hex = s[0] == '\\' && s[1] == 'x';
  size_t n = strlen((const char *)s);
  unsigned char *out = malloc((hex ? (n - 2) / 2 : n) + 1);
  if (!out) {
    return NULL;
  }
  size_t j = 0;
  if (hex) {
    s += 2;
    while (*s) {
      int hi = zx_hex_digit(*s++);
      if (hi >= 0 && *s) {
        int lo = zx_hex_digit(*s++);
        if (lo >= 0) {
          out[j++] = hi * 16 + lo;
        }
      }
    }
  } else {
    while (*s) {
      if (*s != '\\') {
        out[j++] = *s++;
        continue;
      }
      ++s;
      if (*s == '\\') {
        out[j++] = *s++;
      } else if (s[0] >= '0' && s[0] <= '3' && s[1] >= '0' && s[1] <= '7' &&
                 s[2] >= '0' && s[2] <= '7') {
        out[j++] = (s[0] - '0') * 64 + (s[1] - '0') * 8 + s[2] - '0';
        s += 3;
      }
    }
  }
  *length = j;
  return out;
}

static inline void PQfreemem(void *ptr) {
  free(ptr);
}

/* PostgreSQL encoding IDs. Width prediction does not validate sequences. */
static inline int PQmblen(const char *s, int encoding) {
  unsigned c = (unsigned char)s[0];
  if (c < 128) {
    return 1;
  }
  switch (encoding) {
  case 4: /* EUC_TW */
    if (c == 0x8e) {
      return 4;
    }
    /* fall through */
  case 1:
  case 3:
  case 5:
  case 40: /* EUC_JP, EUC_KR, EUC_JIS_2004, JOHAB */
    return c == 0x8f ? 3 : 2;
  case 6: /* UTF8 */
    return c < 0xc0 || c >= 0xf8 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
  case 7: /* MULE_INTERNAL */
    if (c >= 0x81 && c <= 0x8d) {
      return 2;
    }
    if (c >= 0x90 && c <= 0x9b) {
      return 3;
    }
    return c == 0x9c || c == 0x9d ? 4 : 1;
  case 35:
  case 41: /* SJIS, SHIFT_JIS_2004 */
    return c >= 0xa1 && c <= 0xdf ? 1 : 2;
  case 39: /* GB18030 */
    return s[1] >= '0' && s[1] <= '9' ? 4 : 2;
  case 2:
  case 36:
  case 37:
  case 38: /* EUC_CN, BIG5, GBK, UHC */
    return 2;
  default:
    return 1;
  }
}

static inline int PQmblenBounded(const char *s, int encoding) {
  int n = PQmblen(s, encoding), i = 0;
  while (i < n && s[i]) {
    ++i;
  }
  return i;
}
#endif
