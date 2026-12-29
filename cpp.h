#ifndef ZIRAN_CPP_H
#define ZIRAN_CPP_H
#include <stddef.h>

/* NAME or NAME=value. __ASSEMBLER__ is predefined. Quoted includes search
 * beside the including file first, then the supplied target directories.
 * Success returns zero and a malloc-owned string. On failure *output is NULL. */
int zcpp_preprocess_file(const char *path, const char *const *defines,
                         size_t define_count, const char *const *include_dirs,
                         size_t dir_count, char **output, char *error,
                         size_t error_size);
#endif
