/* Shared assembly preprocessing. The caller supplies the include reader. */
#ifndef ZIRAN_ASSEMBLY_PREPROCESS_H
#define ZIRAN_ASSEMBLY_PREPROCESS_H
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_ARGS = 16, MAX_NEST = 64, MAX_BYTES = 64 * 1024 * 1024 };

typedef struct {
  char *data;
  size_t len, cap;
} Buffer;
typedef struct Macro Macro;

struct Macro {
  Macro *next;
  char *name, *body, *params[MAX_ARGS];
  int nargs, busy;
};
typedef struct Context Context;

struct Context {
  Macro *macros[256];
  Buffer out;
  const char *path;
  size_t line, bytes, expansions;
  char *error;
  size_t error_size;
  const char *const *dirs;
  size_t dir_count;
  int (*include)(Context *, const char *, int, int);
  /* Other source languages supply their own predefined macros and handle
   * active language directives. Return zero on success or -1 on failure. */
  int (*directive)(Context *, const char *, const char *, const char *);
};

static int fail(Context *c, const char *reason, const char *detail) {
  if (c->error && c->error_size && !*c->error) {
    snprintf(c->error, c->error_size, "%s:%lu: %s%s", c->path, (unsigned long)c->line,
             reason, detail);
  }
  return -1;
}

static int append(Context *c, Buffer *b, const char *s, size_t n) {
  if (n > MAX_BYTES - b->len) {
    return fail(c, "preprocessor size limit", "");
  }
  if (b->len + n + 1 > b->cap) {
    size_t cap = (b->len + n + 1) * 2 + 32;
    char *data = realloc(b->data, cap);
    if (!data) {
      return fail(c, "out of memory", "");
    }
    b->data = data;
    b->cap = cap;
  }
  memcpy(b->data + b->len, s, n);
  b->len += n;
  b->data[b->len] = 0;
  return 0;
}

static const char *skip_space(const char *s) {
  while (isspace((unsigned char)*s)) {
    s++;
  }
  return s;
}

static int ident(int ch) {
  return ch == '_' || isalpha((unsigned char)ch);
}

static const char *word_end(const char *s) {
  while (ident(*s) || isdigit((unsigned char)*s)) {
    s++;
  }
  return s;
}

static int matches(const char *start, const char *end, const char *word) {
  return strlen(word) == (size_t)(end - start) && !memcmp(start, word, end - start);
}

static const char *quoted_end(const char *s) {
  char quote = *s++;
  while (*s) {
    if (*s == '\\' && s[1]) {
      s += 2;
    } else if (*s++ == quote) {
      break;
    }
  }
  return s;
}

static char *span(const char *s, const char *end) {
  char *p = malloc(end - s + 1);
  if (p) {
    memcpy(p, s, end - s);
    p[end - s] = 0;
  }
  return p;
}

/* FNV-1a from ziran-compiler/frontends/c99/preproc.c, on a token span. */
static Macro **lookup(Context *c, const char *name, const char *end) {
  uint64_t hash = 14695981039346656037ULL;
  for (const char *p = name; p < end; p++) {
    hash = (hash ^ (unsigned char)*p) * 1099511628211ULL;
  }
  Macro **link = &c->macros[hash & 255];
  while (*link && !matches(name, end, (*link)->name)) {
    link = &(*link)->next;
  }
  return link;
}

static void remove_macro(Macro **link) {
  Macro *m = *link;
  if (!m) {
    return;
  }
  *link = m->next;
  free(m->name);
  free(m->body);
  for (int i = 0; i < m->nargs; i++) {
    free(m->params[i]);
  }
  free(m);
}

static int define_macro(Context *c, const char *s, int command) {
  if (!ident(*s)) {
    return fail(c, "expected macro name: ", s);
  }
  const char *p = word_end(s);
  Macro **link = lookup(c, s, p);
  remove_macro(link);
  Macro *m = calloc(1, sizeof *m);
  if (!m) {
    return fail(c, "out of memory", "");
  }
  m->next = *link;
  *link = m;
  m->nargs = -1;
  m->name = span(s, p);
  if (!m->name) {
    return fail(c, "out of memory", "");
  }
  if (command) {
    if (*p && *p != '=') {
      return fail(c, "invalid define: ", s);
    }
    p = *p ? p + 1 : "1";
  } else if (*p == '(') {
    m->nargs = 0;
    p = skip_space(p + 1);
    if (*p != ')') {
      for (;;) {
        if (!ident(*p) || m->nargs == MAX_ARGS) {
          return fail(c, "invalid macro parameters: ", s);
        }
        const char *end = word_end(p);
        char *param = span(p, end);
        if (!param) {
          return fail(c, "out of memory", "");
        }
        m->params[m->nargs++] = param;
        p = skip_space(end);
        if (*p == ')') {
          break;
        }
        if (*p != ',') {
          return fail(c, "expected comma in macro: ", s);
        }
        p = skip_space(p + 1);
      }
    }
    p++;
  }
  p = skip_space(p);
  const char *end = p + strlen(p);
  while (end > p && isspace((unsigned char)end[-1])) {
    end--;
  }
  m->body = span(p, end);
  return m->body ? 0 : fail(c, "out of memory", "");
}

typedef struct {
  const char *start, *end;
} Arg;

static int substitute(Context *c, Macro *m, const char **input, Buffer *out) {
  Arg args[MAX_ARGS];
  const char *p = skip_space(*input) + 1;
  for (int i = 0; i < m->nargs; i++) {
    p = skip_space(p);
    args[i].start = p;
    int level = 0;
    while (*p) {
      if (*p == '\'' || *p == '"') {
        p = quoted_end(p);
        continue;
      }
      if (!level && (*p == ',' || *p == ')')) {
        break;
      }
      if (*p == '(') {
        level++;
      }
      if (*p == ')') {
        level--;
      }
      p++;
    }
    args[i].end = p;
    while (args[i].end > args[i].start && isspace((unsigned char)args[i].end[-1])) {
      args[i].end--;
    }
    if (i + 1 < m->nargs) {
      if (*p != ',') {
        return fail(c, "missing argument to ", m->name);
      }
      p++;
    }
  }
  p = skip_space(p);
  if (*p != ')') {
    return fail(c, "invalid arguments to ", m->name);
  }
  *input = p + 1;
  if (append(c, out, "", 0)) {
    return -1;
  }
  for (p = m->body; *p;) {
    if (p[0] == '#' && p[1] == '#') {
      while (out->len && isspace((unsigned char)out->data[out->len - 1])) {
        out->len--;
      }
      out->data[out->len] = 0;
      p = skip_space(p + 2);
      continue;
    }
    if (*p == '#') {
      return fail(c, "unsupported stringification in ", m->name);
    }
    const char *start = p;
    if (*p == '\'' || *p == '"') {
      p = quoted_end(p);
    } else if (ident(*p)) {
      p = word_end(p);
    } else {
      p++;
    }
    const char *end = p;
    for (int i = 0; i < m->nargs; i++) {
      if (matches(start, end, m->params[i])) {
        start = args[i].start;
        end = args[i].end;
        break;
      }
    }
    if (append(c, out, start, end - start)) {
      return -1;
    }
  }
  return 0;
}

static int expand(Context *c, const char *p, Buffer *out, int condition, int depth) {
  if (depth > MAX_NEST) {
    return fail(c, "macro nesting limit", "");
  }
  while (*p) {
    const char *start = p;
    if (*p == '\'' || *p == '"') {
      p = quoted_end(p);
    } else if (ident(*p)) {
      p = word_end(p);
      if (condition && matches(start, p, "defined")) {
        p = skip_space(p);
        int paren = *p == '(';
        if (paren) {
          p = skip_space(p + 1);
        }
        if (!ident(*p)) {
          return fail(c, "expected name after defined", "");
        }
        const char *end = word_end(p);
        int found = *lookup(c, p, end) != NULL;
        p = end;
        if (paren) {
          p = skip_space(p);
          if (*p != ')') {
            return fail(c, "missing ) after defined", "");
          }
          p++;
        }
        if (append(c, out, found ? "1" : "0", 1)) {
          return -1;
        }
        continue;
      }
      Macro *m = *lookup(c, start, p);
      if (m && !m->busy && (m->nargs < 0 || *skip_space(p) == '(')) {
        if (++c->expansions > 1000000) {
          return fail(c, "macro expansion limit", "");
        }
        Buffer body = {0};
        int rc = 0;
        if (m->nargs >= 0) {
          rc = substitute(c, m, &p, &body);
        }
        m->busy = 1;
        if (!rc) {
          rc = expand(c, body.data ? body.data : m->body, out, condition, depth + 1);
        }
        m->busy = 0;
        free(body.data);
        if (rc) {
          return -1;
        }
        continue;
      }
    } else if (isdigit((unsigned char)*p)) {
      p = word_end(p);
    } else {
      p++;
    }
    if (append(c, out, start, p - start)) {
      return -1;
    }
  }
  return 0;
}

/* Precedence climbing as in the Ziran C99 frontend. Parse both branches,
 * evaluating only the selected side of &&, || and ?:. */
typedef struct {
  const char *p;
  const char *error;
} Expr;

static int64_t expression(Expr *e, int min, int active, int depth) {
  if (depth > MAX_NEST) {
    e->error = "expression nesting limit";
    return 0;
  }
  const char *p = skip_space(e->p);
  int64_t lhs = 0;
  if (*p == '(') {
    e->p = p + 1;
    lhs = expression(e, 0, active, depth + 1);
    p = skip_space(e->p);
    if (*p != ')') {
      e->error = "expected )";
      return 0;
    }
    e->p = p + 1;
  } else if (*p == '!' || *p == '~' || *p == '-' || *p == '+') {
    e->p = p + 1;
    lhs = expression(e, 11, active, depth + 1);
    if (*p == '!') {
      lhs = !lhs;
    }
    if (*p == '~') {
      lhs = ~lhs;
    }
    if (*p == '-') {
      lhs = (int64_t)(0 - (uint64_t)lhs);
    }
  } else if (ident(*p)) {
    e->p = word_end(p);
  } else if (isdigit((unsigned char)*p)) {
    char *end;
    lhs = strtoll(p, &end, 0);
    while (*end == 'u' || *end == 'U' || *end == 'l' || *end == 'L') {
      end++;
    }
    e->p = end;
  } else {
    e->error = "expected operand";
    return 0;
  }
  while (!e->error) {
    p = skip_space(e->p);
    if (!min && *p == '?') {
      e->p = p + 1;
      int64_t yes = expression(e, 0, active && lhs, depth + 1);
      p = skip_space(e->p);
      if (*p != ':') {
        e->error = "expected :";
        return 0;
      }
      e->p = p + 1;
      int64_t no = expression(e, 0, active && !lhs, depth + 1);
      return lhs ? yes : no;
    }
    /* Longer operators precede their single-character prefixes. */
    static const char *const ops[] = {
        "||", "&&", "==", "!=", "<=", ">=", "<<", ">>", "|",
        "^",  "&",  "<",  ">",  "+",  "-",  "*",  "/",  "%"};
    static const int rank[] = {1, 2, 6, 6, 7, 7, 8, 8, 3, 4, 5, 7, 7, 9, 9, 10, 10, 10};
    size_t op = 0;
    while (op < sizeof rank / sizeof rank[0] && strncmp(p, ops[op], strlen(ops[op]))) {
      op++;
    }
    if (op == sizeof rank / sizeof rank[0] || rank[op] < min) {
      break;
    }
    e->p = p + strlen(ops[op]);
    int eval = active && !(op == 0 && lhs) && !(op == 1 && !lhs);
    int64_t rhs = expression(e, rank[op] + 1, eval, depth + 1);
    if (!active || e->error) {
      continue;
    }
    switch (op) {
    case 0:
      lhs = lhs || rhs;
      break;
    case 1:
      lhs = lhs && rhs;
      break;
    case 2:
      lhs = lhs == rhs;
      break;
    case 3:
      lhs = lhs != rhs;
      break;
    case 4:
      lhs = lhs <= rhs;
      break;
    case 5:
      lhs = lhs >= rhs;
      break;
    case 6:
    case 7:
      if (rhs < 0 || rhs >= 64) {
        e->error = "invalid shift";
      } else {
        lhs = op == 6 ? (int64_t)((uint64_t)lhs << rhs) : lhs >> rhs;
      }
      break;
    case 8:
      lhs |= rhs;
      break;
    case 9:
      lhs ^= rhs;
      break;
    case 10:
      lhs &= rhs;
      break;
    case 11:
      lhs = lhs < rhs;
      break;
    case 12:
      lhs = lhs > rhs;
      break;
    case 13:
      lhs = (int64_t)((uint64_t)lhs + rhs);
      break;
    case 14:
      lhs = (int64_t)((uint64_t)lhs - rhs);
      break;
    case 15:
      lhs = (int64_t)((uint64_t)lhs * rhs);
      break;
    case 16:
    case 17:
      if (!rhs) {
        e->error = "division by zero";
      } else if (lhs == INT64_MIN && rhs == -1) {
        e->error = "division overflow";
      } else {
        lhs = op == 16 ? lhs / rhs : lhs % rhs;
      }
      break;
    }
  }
  return lhs;
}

static int condition_value(Context *c, const char *p) {
  Buffer b = {0};
  int result = -1;
  if (!expand(c, p, &b, 1, 0)) {
    Expr e = {b.data ? b.data : "", NULL};
    int64_t value = expression(&e, 0, 1, 0);
    if (e.error || *skip_space(e.p)) {
      fail(c, "bad #if: ", e.error ? e.error : e.p);
    } else {
      result = value != 0;
    }
  }
  free(b.data);
  return result;
}

typedef struct {
  int active, taken, seen_else;
} Branch;

static int directive(Context *c, const char *p, Branch *stack, int *level, int depth) {
  const char *word = skip_space(p + 1), *end = word_end(word);
  p = skip_space(end);
  Branch *b = &stack[*level];
  if (matches(word, end, "if") || matches(word, end, "ifdef") ||
      matches(word, end, "ifndef")) {
    if (*level == MAX_NEST) {
      return fail(c, "conditional nesting limit", "");
    }
    int take = 0;
    if (b->active) {
      if (matches(word, end, "if")) {
        take = condition_value(c, p);
      } else {
        if (!ident(*p) || *skip_space(word_end(p))) {
          return fail(c, "expected one macro name: ", p);
        }
        take = *lookup(c, p, word_end(p)) != NULL;
        if (matches(word, end, "ifndef")) {
          take = !take;
        }
      }
      if (take < 0) {
        return -1;
      }
    }
    (*level)++;
    b++;
    b->active = b->taken = take;
    b->seen_else = 0;
  } else if (matches(word, end, "endif")) {
    if (!*level || *p) {
      return fail(c, "invalid #endif", "");
    }
    (*level)--;
  } else if (matches(word, end, "elif") || matches(word, end, "else")) {
    if (!*level || b->seen_else) {
      return fail(c, "unexpected #", word);
    }
    b->active = b[-1].active && !b->taken;
    if (matches(word, end, "else")) {
      if (*p) {
        return fail(c, "extra text after #else: ", p);
      }
      b->seen_else = 1;
    } else if (b->active) {
      b->active = condition_value(c, p);
      if (b->active < 0) {
        return -1;
      }
    }
    b->taken |= b->active;
  } else if (!b->active) {
    return 0;
  } else if (matches(word, end, "define")) {
    return define_macro(c, p, 0);
  } else if (matches(word, end, "undef")) {
    if (!ident(*p) || *skip_space(word_end(p))) {
      return fail(c, "expected name after #undef", "");
    }
    remove_macro(lookup(c, p, word_end(p)));
  } else if (matches(word, end, "error")) {
    return fail(c, "#error ", p);
  } else if (matches(word, end, "include")) {
    int local = *p == '"';
    if (!local && *p != '<') {
      return fail(c, "expected header name: ", p);
    }
    const char *close = strchr(p + 1, local ? '"' : '>');
    if (!close || close == p + 1 || *skip_space(close + 1)) {
      return fail(c, "invalid include: ", p);
    }
    if (!c->include) {
      return fail(c, "include requires a file reader: ", p);
    }
    if (depth >= MAX_NEST) {
      return fail(c, "include nesting limit: ", p);
    }
    char *name = span(p + 1, close);
    if (!name) {
      return fail(c, "out of memory", "");
    }
    int rc = c->include(c, name, local, depth + 1);
    free(name);
    return rc;
  } else if (c->directive) {
    return c->directive(c, word, end, p);
  } else if (*word && word == end && !isspace((unsigned char)word[0])) {
    return fail(c, "invalid directive: ", word);
  } else if (*word && *(word - 1) == '#') {
    return fail(c, "unknown directive: ", word);
  }
  /* A leading '# ' followed by prose is also a GNU assembly comment. */
  return 0;
}

/* Splice physical lines before recognizing comments and quoted literals. */
static char *logical_line(char *start, size_t *line) {
  char *p = start, *w = start;
  for (;;) {
    while (*p && *p != '\r' && *p != '\n') {
      *w++ = *p++;
    }
    if (!*p) {
      break;
    }
    if (*p++ == '\r' && *p == '\n') {
      p++;
    }
    (*line)++;
    if (w == start || w[-1] != '\\') {
      break;
    }
    w--;
  }
  *w = 0;
  return p;
}

static int process(Context *c, char *source, int depth) {
  Branch stack[MAX_NEST + 1];
  int level = 0;
  stack[0].active = 1;
  size_t line = 1;
  char *p = source;
  while (*p) {
    c->line = line;
    char *start = p;
    p = logical_line(p, &line);
    char *r = start, *w = start;
    while (*r) {
      if (*r == '\'' || *r == '"') {
        const char *end = quoted_end(r);
        while (r < end) {
          *w++ = *r++;
        }
      } else if (*r == '/' && r[1] == '/') {
        break;
      } else if (*r == '/' && r[1] == '*') {
        *w++ = ' ';
        r += 2;
        while (!(r[0] == '*' && r[1] == '/')) {
          if (!*r) {
            if (!*p) {
              return fail(c, "unterminated block comment", "");
            }
            r = p;
            p = logical_line(p, &line);
          } else {
            r++;
          }
        }
        r += 2;
      } else {
        *w++ = *r++;
      }
    }
    *w = 0;
    const char *first = skip_space(start);
    if (*first == '#') {
      if (directive(c, first, stack, &level, depth)) {
        return -1;
      }
    } else if (*first && stack[level].active) {
      if (expand(c, start, &c->out, 0, 0) || append(c, &c->out, "\n", 1)) {
        return -1;
      }
    }
  }
  if (level) {
    return fail(c, "unterminated conditional", "");
  }
  return 0;
}

static int preprocess(Context *c, char *source, const char *const *defines,
                      size_t count, char **output) {
  int rc = c->directive ? 0 : define_macro(c, "__ASSEMBLER__", 1);
  for (size_t i = 0; i < count && !rc; i++) {
    rc = define_macro(c, defines[i] ? defines[i] : "", 1);
  }
  if (!rc) {
    rc = process(c, source, 0);
  }
  for (int i = 0; i < 256; i++) {
    while (c->macros[i]) {
      remove_macro(&c->macros[i]);
    }
  }
  if (!rc) {
    rc = append(c, &c->out, "", 0);
  }
  if (rc) {
    free(c->out.data);
  } else {
    *output = c->out.data;
  }
  return rc;
}
#endif
