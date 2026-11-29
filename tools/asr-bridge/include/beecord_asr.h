#ifndef BEECORD_ASR_H
#define BEECORD_ASR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BeecordASR BeecordASR;

BeecordASR *beecord_asr_create(const char *encoder,
                               const char *decoder,
                               const char *tokens,
                               int32_t threads,
                               char *error,
                               size_t error_size);

int beecord_asr_decode_pcm16(BeecordASR *asr,
                             const int16_t *samples,
                             size_t sample_count,
                             char **text,
                             char *error,
                             size_t error_size);

void beecord_asr_free_text(char *text);
void beecord_asr_destroy(BeecordASR *asr);

#ifdef __cplusplus
}
#endif

#endif
