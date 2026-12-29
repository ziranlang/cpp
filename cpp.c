#include "cpp.h"
#include "preprocess.h"
#include <errno.h>

static char *read_source(Context *c, FILE *file) {
  Buffer b = {0};
  char chunk[8192];
  for (;;) {
    size_t n = fread(chunk, 1, sizeof chunk, file);
    if (ferror(file)) {
      fail(c, "read failed", "");
      break;
    }
    if (memchr(chunk, 0, n)) {
      fail(c, "NUL in assembly source", "");
      break;
    }
    if (n > MAX_BYTES - c->bytes) {
      fail(c, "source size limit", "");
      break;
    }
    c->bytes += n;
    if (append(c, &b, chunk, n)) {
      break;
    }
    if (n < sizeof chunk) {
      fclose(file);
      return b.data;
    }
  }
  fclose(file);
  free(b.data);
  return NULL;
}

static int include_file(Context *c, const char *name, int local, int depth) {
  const char *parent = c->path;
  size_t line = c->line;
  for (size_t i = 0; i < c->dir_count + (size_t)local; i++) {
    const char *dir;
    size_t n;
    if (local && i == 0) {
      dir = parent;
      const char *slash = strrchr(dir, '/');
      n = slash ? (size_t)(slash + 1 - dir) : 0;
    } else {
      dir = c->dirs[i - local];
      n = strlen(dir);
    }
    Buffer path = {0};
    if (*name == '/') {
      n = 0;
    }
    if (append(c, &path, dir, n) ||
        (n && dir[n - 1] != '/' && append(c, &path, "/", 1)) ||
        append(c, &path, name, strlen(name))) {
      free(path.data);
      return -1;
    }
    FILE *f = fopen(path.data, "rb");
    if (!f) {
      int missing = errno == ENOENT || errno == ENOTDIR;
      if (!missing) {
        fail(c, "cannot open include: ", path.data);
      }
      free(path.data);
      if (!missing) {
        return -1;
      }
      continue;
    }
    c->path = path.data;
    c->line = 1;
    char *text = read_source(c, f);
    int rc = text ? process(c, text, depth) : -1;
    c->path = parent;
    c->line = line;
    free(text);
    free(path.data);
    return rc;
  }
  return fail(c, "include not found: ", name);
}

int zcpp_preprocess_file(const char *path, const char *const *defines,
                         size_t define_count, const char *const *include_dirs,
                         size_t dir_count, char **output, char *error,
                         size_t error_size) {
  Context c = {0};
  c.path = path ? path : "<input>";
  c.line = 1;
  c.error = error;
  c.error_size = error_size;
  if (error && error_size) {
    *error = 0;
  }
  if (output) {
    *output = NULL;
  }
  if (!output || !path || (define_count && !defines) || (dir_count && !include_dirs)) {
    return fail(&c, "invalid arguments", "");
  }
  for (size_t i = 0; i < dir_count; i++) {
    if (!include_dirs[i]) {
      return fail(&c, "invalid include directory", "");
    }
  }
  c.dirs = include_dirs;
  c.dir_count = dir_count;
  c.include = include_file;
  FILE *f = fopen(path, "rb");
  if (!f) {
    return fail(&c, "cannot open source: ", strerror(errno));
  }
  char *text = read_source(&c, f);
  if (!text) {
    return -1;
  }
  int rc = preprocess(&c, text, defines, define_count, output);
  free(text);
  return rc;
}
