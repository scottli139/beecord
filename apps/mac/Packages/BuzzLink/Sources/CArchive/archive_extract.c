#include "archive_extract.h"

#include <bzlib.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TAR_BLOCK_SIZE 512

static void set_error(char *error, size_t error_size, const char *message) {
  if (error != NULL && error_size > 0) {
    snprintf(error, error_size, "%s", message);
  }
}

static int make_directories(const char *path, char *error, size_t error_size) {
  char buffer[4096];
  size_t length = strlen(path);
  if (length == 0 || length >= sizeof(buffer)) {
    set_error(error, error_size, "directory path is empty or too long");
    return -1;
  }
  memcpy(buffer, path, length + 1);
  for (size_t i = 1; i < length; ++i) {
    if (buffer[i] != '/') {
      continue;
    }
    buffer[i] = '\0';
    if (mkdir(buffer, 0755) != 0 && errno != EEXIST) {
      set_error(error, error_size, "cannot create directory");
      return -1;
    }
    buffer[i] = '/';
  }
  if (mkdir(buffer, 0755) != 0 && errno != EEXIST) {
    set_error(error, error_size, "cannot create directory");
    return -1;
  }
  return 0;
}

static int safe_relative_path(const char *input, char *output, size_t output_size) {
  while (input[0] == '.' && input[1] == '/') {
    input += 2;
  }
  if (input[0] == '\0' || input[0] == '/') {
    return -1;
  }
  const char *component = input;
  while (*component != '\0') {
    const char *slash = strchr(component, '/');
    size_t length = slash == NULL ? strlen(component) : (size_t)(slash - component);
    if (length == 2 && component[0] == '.' && component[1] == '.') {
      return -1;
    }
    if (slash == NULL) {
      break;
    }
    component = slash + 1;
  }
  if (strlen(input) >= output_size) {
    return -1;
  }
  strcpy(output, input);
  return 0;
}

static int read_exact(BZFILE *bz, void *buffer, size_t count) {
  size_t offset = 0;
  while (offset < count) {
    int read = BZ2_bzRead(&(int){0}, bz, (char *)buffer + offset, (int)(count - offset));
    if (read < 0) {
      return -1;
    }
    if (read == 0) {
      return offset == 0 ? 0 : -1;
    }
    offset += (size_t)read;
  }
  return 1;
}

static int skip_bytes(BZFILE *bz, unsigned long long count) {
  char buffer[8192];
  while (count > 0) {
    size_t chunk = count < sizeof(buffer) ? (size_t)count : sizeof(buffer);
    if (read_exact(bz, buffer, chunk) != 1) {
      return -1;
    }
    count -= chunk;
  }
  return 0;
}

static int parse_octal(const unsigned char *field, size_t length,
                       unsigned long long *value) {
  unsigned long long result = 0;
  size_t index = 0;
  while (index < length && (field[index] == ' ' || field[index] == '\0')) {
    ++index;
  }
  int digits = 0;
  while (index < length && field[index] >= '0' && field[index] <= '7') {
    result = (result << 3) + (unsigned long long)(field[index] - '0');
    ++index;
    ++digits;
  }
  while (index < length && (field[index] == ' ' || field[index] == '\0')) {
    ++index;
  }
  if (digits == 0 || index != length) {
    return -1;
  }
  *value = result;
  return 0;
}

static int validate_checksum(const unsigned char *header) {
  unsigned long long stored = 0;
  if (parse_octal(header + 148, 8, &stored) != 0) {
    return -1;
  }
  unsigned long long actual = 0;
  for (size_t i = 0; i < TAR_BLOCK_SIZE; ++i) {
    if (i >= 148 && i < 156) {
      actual += ' ';
    } else {
      actual += header[i];
    }
  }
  return stored == actual ? 0 : -1;
}

static int write_file(BZFILE *bz, const char *target, unsigned long long size,
                      char *error, size_t error_size) {
  int fd = open(target, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    set_error(error, error_size, "cannot create archive file");
    return -1;
  }
  const size_t buffer_size = 1024 * 1024;
  char *buffer = malloc(buffer_size);
  if (buffer == NULL) {
    close(fd);
    set_error(error, error_size, "cannot allocate extraction buffer");
    return -1;
  }
  int result = 0;
  while (size > 0) {
    size_t chunk = size < buffer_size ? (size_t)size : buffer_size;
    if (read_exact(bz, buffer, chunk) != 1) {
      set_error(error, error_size, "truncated archive file");
      result = -1;
      break;
    }
    char *cursor = buffer;
    size_t remaining = chunk;
    while (remaining > 0) {
      ssize_t written = write(fd, cursor, remaining);
      if (written < 0 && errno == EINTR) {
        continue;
      }
      if (written <= 0) {
        set_error(error, error_size, "cannot write archive file");
        result = -1;
        break;
      }
      cursor += written;
      remaining -= (size_t)written;
    }
    if (result != 0) {
      break;
    }
    size -= chunk;
  }
  if (close(fd) != 0 && result == 0) {
    set_error(error, error_size, "cannot close archive file");
    result = -1;
  }
  free(buffer);
  return result;
}

int beecord_extract_tar_bz2(const char *archive_path,
                            const char *destination_path,
                            char *error,
                            size_t error_size) {
  FILE *file = fopen(archive_path, "rb");
  if (file == NULL) {
    set_error(error, error_size, "cannot open archive");
    return -1;
  }
  int bz_error = 0;
  BZFILE *bz = BZ2_bzReadOpen(&bz_error, file, 0, 0, NULL, 0);
  if (bz == NULL) {
    set_error(error, error_size, "invalid bzip2 archive");
    fclose(file);
    return -1;
  }
  if (make_directories(destination_path, error, error_size) != 0) {
    BZ2_bzReadClose(&bz_error, bz);
    fclose(file);
    return -1;
  }

  unsigned char header[TAR_BLOCK_SIZE];
  int result = 0;
  int zero_blocks = 0;
  while (result == 0) {
    int status = read_exact(bz, header, sizeof(header));
    if (status == 0) {
      set_error(error, error_size, "archive ended before tar terminator");
      result = -1;
      break;
    }
    if (status < 0) {
      set_error(error, error_size, "cannot read tar header");
      result = -1;
      break;
    }
    int all_zero = 1;
    for (size_t i = 0; i < sizeof(header); ++i) {
      if (header[i] != 0) {
        all_zero = 0;
        break;
      }
    }
    if (all_zero) {
      zero_blocks += 1;
      if (zero_blocks >= 2) {
        result = 0;
        break;
      }
      continue;
    }
    zero_blocks = 0;
    if (memcmp(header + 257, "ustar", 5) != 0) {
      set_error(error, error_size, "unsupported tar format");
      result = -1;
      break;
    }
    if (validate_checksum(header) != 0) {
      set_error(error, error_size, "tar header checksum mismatch");
      result = -1;
      break;
    }

    char name[101];
    memcpy(name, header, 100);
    name[100] = '\0';
    char prefix[156];
    memcpy(prefix, header + 345, 155);
    prefix[155] = '\0';
    char combined[512];
    if (prefix[0] != '\0') {
      if (snprintf(combined, sizeof(combined), "%s/%s", prefix, name) >= (int)sizeof(combined)) {
        set_error(error, error_size, "tar path is too long");
        result = -1;
        break;
      }
    } else {
      strcpy(combined, name);
    }

    char relative[512];
    if (safe_relative_path(combined, relative, sizeof(relative)) != 0) {
      set_error(error, error_size, "archive contains an unsafe path");
      result = -1;
      break;
    }
    unsigned long long size = 0;
    if (parse_octal(header + 124, 12, &size) != 0) {
      set_error(error, error_size, "invalid tar file size");
      result = -1;
      break;
    }
    unsigned char type = header[156];
    if (type != '0' && type != '\0' && type != '5') {
      set_error(error, error_size, "archive contains a link or special file");
      result = -1;
      break;
    }

    char target[8192];
    int written = snprintf(target, sizeof(target), "%s/%s", destination_path, relative);
    if (written < 0 || (size_t)written >= sizeof(target)) {
      set_error(error, error_size, "archive path is too long");
      result = -1;
      break;
    }
    if (type == '5') {
      if (size != 0) {
        set_error(error, error_size, "tar directory has a non-zero size");
        result = -1;
        break;
      }
      if (make_directories(target, error, error_size) != 0) {
        result = -1;
        break;
      }
    } else {
      char parent[8192];
      strcpy(parent, target);
      char *slash = strrchr(parent, '/');
      if (slash == NULL) {
        set_error(error, error_size, "invalid tar file path");
        result = -1;
        break;
      }
      *slash = '\0';
      if (make_directories(parent, error, error_size) != 0 ||
          write_file(bz, target, size, error, error_size) != 0) {
        result = -1;
        break;
      }
    }
    unsigned long long padding = (TAR_BLOCK_SIZE - (size % TAR_BLOCK_SIZE)) % TAR_BLOCK_SIZE;
    if (skip_bytes(bz, padding) != 0) {
      set_error(error, error_size, "truncated tar padding");
      result = -1;
      break;
    }
  }

  BZ2_bzReadClose(&bz_error, bz);
  if (bz_error != BZ_OK && result == 0) {
    set_error(error, error_size, "bzip2 stream is incomplete or corrupt");
    result = -1;
  }
  fclose(file);
  return result;
}
