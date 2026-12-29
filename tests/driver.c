#include "../cpp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
  char *text = NULL, error[512];
  const char *defines[64], *dirs[64];
  size_t n = 0, d = 0;
  if (argc < 2 || argc > 65) {
    return 2;
  }
  for (int i = 2; i < argc; i++) {
    if (!strncmp(argv[i], "-D", 2)) {
      defines[n++] = argv[i] + 2;
    } else if (!strncmp(argv[i], "-I", 2)) {
      dirs[d++] = argv[i] + 2;
    } else {
      return 2;
    }
  }
  if (zcpp_preprocess_file(argv[1], defines, n, dirs, d, &text, error, sizeof error)) {
    if (text || !*error) {
      return 2;
    }
    fprintf(stderr, "%s\n", error);
    return 1;
  }
  fputs(text, stdout);
  free(text);
  return 0;
}
