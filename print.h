#ifndef ZIRAN_LIBPQ_PRINT_H
#define ZIRAN_LIBPQ_PRINT_H
/* PostgreSQL 17.4 fe-print.c (PostgreSQL License, see LICENSE).
 * Revisit result cells instead of allocating a second copy of the row set. */
#include <stdio.h>

typedef char pqbool;

typedef struct _PQprintOpt {
  pqbool header, align, standard, html3, expanded, pager;
  char *fieldSep, *tableOpt, *caption, **fieldName;
} PQprintOpt;

static inline void pq_repeat(FILE *f, int c, size_t n) {
  while (n) {
    fputc(c, f);
    --n;
  }
}

static inline void pq_pad(FILE *f, const char *s, size_t width, int left) {
  size_t len = strlen(s), spaces = width > len ? width - len : 0;
  if (!left) {
    pq_repeat(f, ' ', spaces);
  }
  fputs(s, f);
  if (left) {
    pq_repeat(f, ' ', spaces);
  }
}

static inline void PQprintTuples(const PGresult *r, FILE *f, int names, int terse,
                                 int width) {
  int cols = PQnfields(r), rows = PQntuples(r);
  if (!cols) {
    return;
  }
  if (!terse) {
    pq_repeat(f, '-', (size_t)cols * 14);
    fputc('\n', f);
  }
  for (int i = names ? -1 : 0; i < rows; i++) {
    for (int j = 0; j < cols; j++) {
      fputs(terse ? " " : "| ", f);
      pq_pad(f, i < 0 ? PQfname(r, j) : PQgetvalue(r, i, j), width > 0 ? width : 0, 1);
    }
    if (!terse) {
      fputs("|\n", f);
      pq_repeat(f, '-', (size_t)cols * 14);
    }
    fputc('\n', f);
  }
}

static inline void PQdisplayTuples(const PGresult *r, FILE *f, int align,
                                   const char *sep, int header, int quiet) {
  int cols = PQnfields(r), rows = PQntuples(r);
  if (!f) {
    f = stdout;
  }
  if (!sep) {
    sep = " ";
  }
  size_t *width = NULL;
  if (align && cols) {
    width = calloc(cols, sizeof(size_t));
    if (!width) {
      fputs("out of memory\n", stderr);
      return;
    }
    for (int j = 0; j < cols; j++) {
      width[j] = strlen(PQfname(r, j)) + 1;
      for (int i = 0; i < rows; i++) {
        size_t len = (size_t)PQgetlength(r, i, j) + 1;
        if (len > width[j]) {
          width[j] = len;
        }
      }
    }
  }
  for (int i = header ? -2 : 0; i < rows; i++) {
    for (int j = 0; j < cols; j++) {
      size_t w = align ? width[j] : 0;
      if (i == -1) {
        pq_repeat(f, '-', w);
      } else {
        pq_pad(f, i == -2 ? PQfname(r, j) : PQgetvalue(r, i, j), w, 1);
      }
      fputs(sep, f);
    }
    fputc('\n', f);
  }
  if (!quiet) {
    fprintf(f, "\nQuery returned %d row%s.\n", rows, rows == 1 ? "" : "s");
  }
  fflush(f);
  free(width);
}

typedef struct {
  const char *name;
  size_t width, border;
  int text;
} pq_print_col;

/* libpq tests the printed bytes, not the SQL type or a numeric conversion. */
static inline int pq_print_text(const char *s) {
  if (*s == 'E' || *s == 'e') {
    return 1;
  }
  char c = 0;
  while (*s) {
    c = *s++;
    if ((c < '0' || c > '9') && c != '.' && c != 'E' && c != 'e' && c != ' ' &&
        c != '-') {
      return 1;
    }
  }
  return c < '0' || c > '9';
}

static inline void pq_print_border(FILE *f, const PQprintOpt *o, pq_print_col *cols,
                                   int n) {
  size_t len = strlen(o->fieldSep);
  if (o->standard) {
    pq_repeat(f, '+', len);
  }
  for (int j = 0; j < n; j++) {
    pq_repeat(f, '-', cols[j].border + (o->standard ? 2 : 0));
    if (o->standard || j + 1 < n) {
      pq_repeat(f, '+', len);
    }
  }
  fputc('\n', f);
}

static inline void pq_print_grid(FILE *f, const PGresult *r, const PQprintOpt *o,
                                 pq_print_col *cols) {
  int n = PQnfields(r), rows = PQntuples(r);
  if (o->html3) {
    fprintf(f, "<table %s>", o->tableOpt ? o->tableOpt : "");
    if (o->header) {
      fputs("<caption align=\"top\">", f);
      if (o->caption) {
        fputs(o->caption, f);
      } else {
        fprintf(f, "Retrieved %d rows * %d fields", rows, n);
      }
      fputs("</caption>\n", f);
    }
  } else if (o->header && o->standard) {
    pq_print_border(f, o, cols, n);
  }
  for (int i = o->header ? -1 : 0; i < rows; i++) {
    if (o->html3) {
      fputs("<tr>", f);
    }
    if (o->standard && (!o->html3 || i < 0)) {
      fputs(o->fieldSep, f);
    }
    for (int j = 0; j < n; j++) {
      pq_print_col *col = &cols[j];
      const char *s = i < 0 ? col->name : PQgetvalue(r, i, j);
      if (o->html3) {
        const char *tag = i < 0 ? "th" : "td";
        fprintf(f, "<%s align=\"%s\">%s</%s>", tag, col->text ? "left" : "right", s,
                tag);
      } else {
        /* Aligned text headings use the original name after border sizing. */
        if (i < 0) {
          s = PQfname(r, j);
          if (strlen(s) > col->width) {
            col->width = strlen(s);
          }
        }
        if (o->standard) {
          fputc(' ', f);
        }
        pq_pad(f, s, col->width, col->text);
        if (o->standard) {
          fputc(' ', f);
        }
        if (o->standard || j + 1 < n) {
          fputs(o->fieldSep, f);
        }
      }
    }
    if (o->html3) {
      fputs("</tr>\n", f);
    } else {
      fputc('\n', f);
      if (i < 0 || o->standard) {
        if (o->header) {
          pq_print_border(f, o, cols, n);
        } else {
          /* With no header, libpq formats a null border pointer as %s. */
          fputs("(null)\n", f);
        }
      }
    }
  }
  if (o->html3) {
    fputs("</table>\n", f);
  }
}

static inline void pq_print_pair(FILE *f, const PQprintOpt *o, const char *key,
                                 const char *value, size_t width) {
  pq_pad(f, key, o->align ? width : 0, 1);
  fputs(o->fieldSep, f);
  if (o->align) {
    fputc(' ', f);
  }
  fputs(value, f);
  fputc('\n', f);
}

static inline void PQprint(FILE *f, const PGresult *r, const PQprintOpt *o) {
  int n = PQnfields(r), rows = PQntuples(r);
  if (!n) {
    return;
  }
  if (!f) {
    f = stdout;
  }
  pq_print_col *cols = calloc(n, sizeof(pq_print_col));
  if (!cols) {
    fputs("out of memory\n", stderr);
    return;
  }
  size_t longest = 0, underline = 0;
  char **names = o->fieldName;
  for (int j = 0; j < n; j++) {
    const char *name = PQfname(r, j);
    if (names && *names) {
      if (**names) {
        name = *names;
      }
      names++;
    }
    cols[j].name = name;
    cols[j].width = strlen(name);
    if (cols[j].width > longest) {
      longest = cols[j].width;
    }
    underline += cols[j].width + (j ? strlen(o->fieldSep) : 0);
  }
  int grid = !o->expanded && (o->align || o->html3);
  if (o->expanded && o->html3) {
    fputs("<center><h2>", f);
    if (o->caption) {
      fputs(o->caption, f);
    } else {
      fprintf(f, "Query retrieved %d rows * %d fields", rows, n);
    }
    fputs("</h2></center>\n", f);
  } else if (!grid && o->header) {
    if (o->expanded) {
      pq_print_pair(f, o, "Field", "Value", longest);
    } else {
      for (int j = 0; j < n; j++) {
        if (j) {
          fputs(o->fieldSep, f);
        }
        fputs(cols[j].name, f);
      }
      fputc('\n', f);
      pq_repeat(f, '-', underline);
      fputc('\n', f);
    }
  }
  for (int i = 0; i < rows; i++) {
    if (o->expanded) {
      if (o->html3) {
        fprintf(f, "<table %s><caption align=\"top\">%d</caption>\n",
                o->tableOpt ? o->tableOpt : "", i);
      } else {
        fprintf(f, "-- RECORD %d --\n", i);
      }
    }
    for (int j = 0; j < n; j++) {
      const char *s = PQgetvalue(r, i, j);
      size_t len = PQgetlength(r, i, j);
      if (!len || !*s) {
        /* Unaligned HTML also emits these separators before its table. */
        if (!o->align && !o->expanded) {
          fputs(j + 1 < n ? o->fieldSep : "\n", f);
        }
        continue;
      }
      if (o->align && !cols[j].text) {
        cols[j].text = pq_print_text(s);
      }
      if (grid) {
        if (len > cols[j].width) {
          cols[j].width = len;
        }
      } else if (o->expanded) {
        if (o->html3) {
          fprintf(
              f, "<tr><td align=\"left\"><b>%s</b></td><td align=\"%s\">%s</td></tr>\n",
              cols[j].name, cols[j].text ? "left" : "right", s);
        } else {
          pq_print_pair(f, o, cols[j].name, s, longest);
        }
      } else {
        fputs(s, f);
        fputs(j + 1 < n ? o->fieldSep : "\n", f);
      }
    }
    if (o->expanded && o->html3) {
      fputs("</table>\n", f);
    }
  }
  if (grid) {
    for (int j = 0; j < n; j++) {
      cols[j].border = cols[j].width;
    }
    pq_print_grid(f, r, o, cols);
  }
  if (o->header && !o->html3) {
    fprintf(f, "(%d row%s)\n\n", rows, rows == 1 ? "" : "s");
  }
  free(cols);
}
#endif
