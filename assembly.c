#include "preprocess.h"
#include <zx.h>

static Value assembly(Value context, Value args) {
  (void)context;
  Value input = zx_get(args, 0);
  if (!zxv_is_string(input)) {
    zxv_throw(zxv_type_error(zx("expected assembly source")));
  }
  char *text = zxv_utf8(input), *out = NULL;
  if (!text) {
    zxv_throw(zxv_error(zx("cannot read source")));
  }
  Context c = {0};
  char error[256] = {0};
  c.path = "<assembly>";
  c.line = 1;
  c.error = error;
  c.error_size = sizeof error;
  int rc = preprocess(&c, text, NULL, 0, &out);
  free(text);
  if (rc) {
    zxv_throw(zxv_error(zxv_string(error)));
  }
  Value result = zxv_string_from_utf8(out, c.out.len);
  free(out);
  return result;
}

static void zx_module_init(void) {
  zxv_type_source("export declare const preprocess: (source: string) => string;\n");
  zxv_export("preprocess", zxv_bind(assembly, zx_null()));
}
