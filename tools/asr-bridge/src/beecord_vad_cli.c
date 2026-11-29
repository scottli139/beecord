#include "beecord_asr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static int16_t *read_pcm16(const char *path, size_t *count) {
  FILE *file = fopen(path, "rb");
  if (file == NULL) {
    return NULL;
  }
  fseek(file, 0, SEEK_END);
  long length = ftell(file);
  rewind(file);
  if (length <= 0 || length % sizeof(int16_t) != 0) {
    fclose(file);
    return NULL;
  }
  int16_t *samples = malloc((size_t)length);
  if (samples == NULL) {
    fclose(file);
    return NULL;
  }
  if (fread(samples, 1, (size_t)length, file) != (size_t)length) {
    free(samples);
    fclose(file);
    return NULL;
  }
  fclose(file);
  *count = (size_t)length / sizeof(int16_t);
  return samples;
}

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: %s <silero_vad.onnx> <audio-s16le-16k-mono.pcm>\n", argv[0]);
    return 2;
  }
  size_t count = 0;
  int16_t *samples = read_pcm16(argv[2], &count);
  if (samples == NULL) {
    fprintf(stderr, "cannot read PCM file\n");
    return 1;
  }
  char error[1024] = {0};
  BeecordVAD *vad = beecord_vad_create(argv[1], 1, error, sizeof(error));
  if (vad == NULL) {
    fprintf(stderr, "%s\n", error);
    free(samples);
    return 1;
  }
  if (beecord_vad_accept_pcm16(vad, samples, count, error, sizeof(error)) != 0 ||
      beecord_vad_flush(vad, error, sizeof(error)) != 0) {
    fprintf(stderr, "%s\n", error);
    beecord_vad_destroy(vad);
    free(samples);
    return 1;
  }
  free(samples);
  size_t segments = 0;
  while (1) {
    float *segment_samples = NULL;
    size_t segment_count = 0;
    int64_t start_sample = 0;
    int status = beecord_vad_next_segment(
        vad, &segment_samples, &segment_count, &start_sample, error, sizeof(error));
    if (status == 1) {
      break;
    }
    if (status != 0) {
      fprintf(stderr, "%s\n", error);
      beecord_vad_destroy(vad);
      return 1;
    }
    beecord_vad_free_samples(segment_samples);
    segments += 1;
  }
  beecord_vad_destroy(vad);
  printf("segments=%zu\n", segments);
  return segments > 0 ? 0 : 1;
}
