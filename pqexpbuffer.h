#ifndef PQEXPBUFFER_H
#define PQEXPBUFFER_H
/* Adapted from PostgreSQL 17.4 pqexpbuffer.c and pqexpbuffer.h.
 * PostgreSQL License, see LICENSE. */
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct PQExpBufferData {
  char *data;
  size_t len;
  size_t maxlen;
} PQExpBufferData;

typedef PQExpBufferData *PQExpBuffer;

#define INITIAL_EXPBUFFER_SIZE 256
#define PQExpBufferBroken(str) ((str) == NULL || (str)->maxlen == 0)
#define PQExpBufferDataBroken(buf) ((buf).maxlen == 0)

/* Zero capacity identifies the non-owned empty string even when callers
 * initialize and release a buffer in different translation units. */
static inline void termPQExpBuffer(PQExpBuffer str) {
  if (str->maxlen) {
    free(str->data);
  }
  str->data = "";
  str->len = 0;
  str->maxlen = 0;
}

static inline void initPQExpBuffer(PQExpBuffer str) {
  str->data = malloc(INITIAL_EXPBUFFER_SIZE);
  str->len = 0;
  if (str->data) {
    str->maxlen = INITIAL_EXPBUFFER_SIZE;
    str->data[0] = 0;
  } else {
    str->data = "";
    str->maxlen = 0;
  }
}

static inline PQExpBuffer createPQExpBuffer(void) {
  PQExpBuffer str = malloc(sizeof(PQExpBufferData));
  if (str) {
    initPQExpBuffer(str);
  }
  return str;
}

static inline void destroyPQExpBuffer(PQExpBuffer str) {
  if (str) {
    termPQExpBuffer(str);
    free(str);
  }
}

static inline void resetPQExpBuffer(PQExpBuffer str) {
  if (!str) {
    return;
  }
  if (!str->maxlen) {
    initPQExpBuffer(str);
  } else {
    str->len = 0;
    str->data[0] = 0;
  }
}

static inline int enlargePQExpBuffer(PQExpBuffer str, size_t needed) {
  if (PQExpBufferBroken(str)) {
    return 0;
  }
  if (needed >= (size_t)INT_MAX - str->len) {
    termPQExpBuffer(str);
    return 0;
  }
  size_t total = str->len + needed + 1;
  if (total <= str->maxlen) {
    return 1;
  }
  size_t capacity = str->maxlen;
  while (capacity < total) {
    capacity = capacity > INT_MAX / 2 ? INT_MAX : capacity * 2;
  }
  char *data = realloc(str->data, capacity);
  if (!data) {
    termPQExpBuffer(str);
    return 0;
  }
  str->data = data;
  str->maxlen = capacity;
  return 1;
}

static inline void appendBinaryPQExpBuffer(PQExpBuffer str, const char *data,
                                           size_t len) {
  if (enlargePQExpBuffer(str, len)) {
    if (len) {
      memcpy(str->data + str->len, data, len);
    }
    str->len += len;
    str->data[str->len] = 0;
  }
}

static inline void appendPQExpBufferStr(PQExpBuffer str, const char *data) {
  appendBinaryPQExpBuffer(str, data, strlen(data));
}

static inline void appendPQExpBufferChar(PQExpBuffer str, char ch) {
  if (enlargePQExpBuffer(str, 1)) {
    str->data[str->len++] = ch;
    str->data[str->len] = 0;
  }
}

/* PostgreSQL rejects unknown conversions (including %n) and substitutes
 * the entry-time error message for %m without consuming an argument.
 * Escape percent signs in that message before handing it to vsnprintf. */
static inline int pq_buffer_vsnprintf(char *dst, size_t size, const char *fmt,
                                      va_list args) {
  int saved = errno;
  PQExpBufferData expanded = {0};
  const char *start = fmt;
  const char *p = fmt;
  while (*p) {
    if (*p++ != '%') {
      continue;
    }
    const char *spec = p - 1;
    while (*p && strchr("-+0123456789.*$lhz'", *p)) {
      ++p;
    }
    if (!*p || !strchr("diouxXcspeEfgGm%", *p)) {
      termPQExpBuffer(&expanded);
      errno = EINVAL;
      return -1;
    }
    if (*p++ != 'm') {
      continue;
    }
    if (!expanded.data) {
      initPQExpBuffer(&expanded);
    }
    appendBinaryPQExpBuffer(&expanded, start, (size_t)(spec - start));
    const char *msg = strerror(saved);
    while (*msg) {
      if (*msg == '%') {
        appendPQExpBufferChar(&expanded, '%');
      }
      appendPQExpBufferChar(&expanded, *msg++);
    }
    start = p;
  }
  if (!expanded.data) {
    return vsnprintf(dst, size, fmt, args);
  }
  appendPQExpBufferStr(&expanded, start);
  int result =
      PQExpBufferDataBroken(expanded) ? -1 : vsnprintf(dst, size, expanded.data, args);
  termPQExpBuffer(&expanded);
  return result;
}

/* One attempt consumes args. False asks the caller to retry with fresh args.
 * True covers both successful output and a permanently failed append. */
static inline bool appendPQExpBufferVA(PQExpBuffer str, const char *fmt, va_list args) {
  if (PQExpBufferBroken(str)) {
    return true;
  }
  size_t available = str->maxlen - str->len;
  size_t needed = 32;
  if (available > 16) {
    int count = pq_buffer_vsnprintf(str->data + str->len, available, fmt, args);
    if (count < 0 || count == INT_MAX) {
      termPQExpBuffer(str);
      return true;
    }
    if ((size_t)count < available) {
      str->len += count;
      return true;
    }
    needed = (size_t)count + 1;
  }
  return !enlargePQExpBuffer(str, needed);
}

static inline void pq_format_buffer(PQExpBuffer str, const char *fmt, va_list args,
                                    int saved) {
  bool done;
  do {
    va_list attempt;
    va_copy(attempt, args);
    errno = saved;
    done = appendPQExpBufferVA(str, fmt, attempt);
    va_end(attempt);
  } while (!done);
}

static inline void printfPQExpBuffer(PQExpBuffer str, const char *fmt, ...) {
  int saved = errno;
  resetPQExpBuffer(str);
  if (!PQExpBufferBroken(str)) {
    va_list args;
    va_start(args, fmt);
    pq_format_buffer(str, fmt, args, saved);
    va_end(args);
  }
}

static inline void appendPQExpBuffer(PQExpBuffer str, const char *fmt, ...) {
  if (!PQExpBufferBroken(str)) {
    va_list args;
    va_start(args, fmt);
    pq_format_buffer(str, fmt, args, errno);
    va_end(args);
  }
}
#endif
