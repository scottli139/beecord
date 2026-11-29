#ifndef BEECORD_ARCHIVE_EXTRACT_H
#define BEECORD_ARCHIVE_EXTRACT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int beecord_extract_tar_bz2(const char *archive_path,
                            const char *destination_path,
                            char *error,
                            size_t error_size);

#ifdef __cplusplus
}
#endif

#endif
