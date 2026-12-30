#include "../preprocess.h"
#include <assert.h>

static int language(Context *c, const char *word, const char *end, const char *arg) {
  if (!matches(word, end, "value")) {
    return fail(c, "unknown directive ", word);
  }
  return define_macro(c, arg, 0);
}

int main(void) {
  Context c = {0};
  c.directive = language;
  c.path = "<memory>";
  char input[] = "#ifdef __ASSEMBLER__\n#error wrong mode\n#endif\n"
                 "#if 0\n#unknown\n#endif\n#value COUNT 3\nCOUNT\n";
  char *result = NULL;
  assert(!preprocess(&c, input, NULL, 0, &result));
  assert(!strcmp(result, "3\n"));
  free(result);
  return 0;
}
