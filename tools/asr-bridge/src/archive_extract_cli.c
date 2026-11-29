#include "archive_extract.h"

#include <stdio.h>

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: %s <archive.tar.bz2> <destination>\n", argv[0]);
    return 2;
  }
  char error[1024] = {0};
  if (beecord_extract_tar_bz2(argv[1], argv[2], error, sizeof(error)) != 0) {
    fprintf(stderr, "%s\n", error);
    return 1;
  }
  return 0;
}
