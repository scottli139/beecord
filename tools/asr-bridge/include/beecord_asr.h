#ifndef BEECORD_ASR_H
#define BEECORD_ASR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BeecordASR BeecordASR;
typedef struct BeecordVAD BeecordVAD;
typedef struct BeecordPunctuation BeecordPunctuation;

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

BeecordPunctuation *beecord_punctuation_create(const char *model,
                                               char *error,
                                               size_t error_size);

const char *beecord_punctuation_add(BeecordPunctuation *punctuation,
                                    const char *text,
                                    char *error,
                                    size_t error_size);

void beecord_punctuation_free_text(const char *text);
void beecord_punctuation_destroy(BeecordPunctuation *punctuation);

BeecordVAD *beecord_vad_create(const char *model,
                               int32_t threads,
                               char *error,
                               size_t error_size);

int beecord_vad_accept_pcm16(BeecordVAD *vad,
                             const int16_t *samples,
                             size_t sample_count,
                             char *error,
                             size_t error_size);

int beecord_vad_next_segment(BeecordVAD *vad,
                             float **samples,
                             size_t *sample_count,
                             int64_t *start_sample,
                             char *error,
                             size_t error_size);

void beecord_vad_free_samples(float *samples);
int beecord_vad_flush(BeecordVAD *vad, char *error, size_t error_size);
void beecord_vad_destroy(BeecordVAD *vad);

#ifdef __cplusplus
}
#endif

#endif
