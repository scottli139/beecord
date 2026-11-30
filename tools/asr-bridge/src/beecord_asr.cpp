#include "beecord_asr.h"

#include <cstdio>
#include <cstring>
#include <limits.h>
#include <memory>
#include <string>
#include <vector>

#include "sherpa-onnx/c-api/c-api.h"

struct BeecordASR {
  const SherpaOnnxOfflineRecognizer *recognizer = nullptr;
};

struct BeecordVAD {
  const SherpaOnnxVoiceActivityDetector *vad = nullptr;
};

struct BeecordPunctuation {
  const SherpaOnnxOfflinePunctuation *punctuation = nullptr;
};

namespace {

void set_error(char *error, size_t error_size, const char *message) {
  if (error != nullptr && error_size > 0) {
    std::snprintf(error, error_size, "%s", message);
  }
}

}  // namespace

extern "C" BeecordASR *beecord_asr_create(const char *encoder,
                                          const char *decoder,
                                          const char *tokens,
                                          int32_t threads,
                                          char *error,
                                          size_t error_size) {
  if (encoder == nullptr || decoder == nullptr || tokens == nullptr || threads <= 0) {
    set_error(error, error_size, "invalid recognizer arguments");
    return nullptr;
  }
  SherpaOnnxOfflineRecognizerConfig config;
  std::memset(&config, 0, sizeof(config));
  config.feat_config.sample_rate = 16000;
  config.feat_config.feature_dim = 80;
  config.model_config.fire_red_asr.encoder = encoder;
  config.model_config.fire_red_asr.decoder = decoder;
  config.model_config.tokens = tokens;
  config.model_config.num_threads = threads;
  config.model_config.provider = "cpu";
  config.model_config.modeling_unit = "cjkchar";
  config.decoding_method = "greedy_search";
  const SherpaOnnxOfflineRecognizer *recognizer =
      SherpaOnnxCreateOfflineRecognizer(&config);
  if (recognizer == nullptr) {
    set_error(error, error_size, "failed to create FireRed recognizer");
    return nullptr;
  }
  return new BeecordASR{recognizer};
}

extern "C" int beecord_asr_decode_pcm16(BeecordASR *asr,
                                         const int16_t *samples,
                                         size_t sample_count,
                                         char **text,
                                         char *error,
                                         size_t error_size) {
  if (text == nullptr) {
    set_error(error, error_size, "text output pointer is null");
    return -1;
  }
  *text = nullptr;
  if (asr == nullptr || samples == nullptr || sample_count == 0) {
    set_error(error, error_size, "invalid decode arguments");
    return -1;
  }
  std::unique_ptr<float[]> converted(new float[sample_count]);
  for (size_t i = 0; i < sample_count; ++i) {
    converted[i] = static_cast<float>(samples[i]) / 32768.0f;
  }
  const SherpaOnnxOfflineStream *stream =
      SherpaOnnxCreateOfflineStream(asr->recognizer);
  if (stream == nullptr) {
    set_error(error, error_size, "failed to create offline stream");
    return -1;
  }
  SherpaOnnxAcceptWaveformOffline(stream, 16000, converted.get(),
                                  static_cast<int32_t>(sample_count));
  SherpaOnnxDecodeOfflineStream(asr->recognizer, stream);
  const SherpaOnnxOfflineRecognizerResult *result =
      SherpaOnnxGetOfflineStreamResult(stream);
  if (result == nullptr || result->text == nullptr) {
    set_error(error, error_size, "recognizer returned no result");
    SherpaOnnxDestroyOfflineRecognizerResult(result);
    SherpaOnnxDestroyOfflineStream(stream);
    return -1;
  }
  const size_t length = std::strlen(result->text);
  char *copy = new char[length + 1];
  std::memcpy(copy, result->text, length + 1);
  *text = copy;
  SherpaOnnxDestroyOfflineRecognizerResult(result);
  SherpaOnnxDestroyOfflineStream(stream);
  return 0;
}

extern "C" void beecord_asr_free_text(char *text) {
  delete[] text;
}

extern "C" void beecord_asr_destroy(BeecordASR *asr) {
  if (asr == nullptr) {
    return;
  }
  SherpaOnnxDestroyOfflineRecognizer(asr->recognizer);
  delete asr;
}

extern "C" BeecordPunctuation *beecord_punctuation_create(const char *model,
                                                          char *error,
                                                          size_t error_size) {
  if (model == nullptr) {
    set_error(error, error_size, "invalid punctuation model");
    return nullptr;
  }
  SherpaOnnxOfflinePunctuationConfig config;
  std::memset(&config, 0, sizeof(config));
  config.model.ct_transformer = model;
  config.model.num_threads = 1;
  config.model.provider = "cpu";
  const SherpaOnnxOfflinePunctuation *punctuation =
      SherpaOnnxCreateOfflinePunctuation(&config);
  if (punctuation == nullptr) {
    set_error(error, error_size, "failed to create punctuation processor");
    return nullptr;
  }
  return new BeecordPunctuation{punctuation};
}

extern "C" const char *beecord_punctuation_add(BeecordPunctuation *punctuation,
                                               const char *text,
                                               char *error,
                                               size_t error_size) {
  if (punctuation == nullptr || text == nullptr) {
    set_error(error, error_size, "invalid punctuation arguments");
    return nullptr;
  }
  const char *result = SherpaOfflinePunctuationAddPunct(punctuation->punctuation, text);
  if (result == nullptr) {
    set_error(error, error_size, "failed to add punctuation");
  }
  return result;
}

extern "C" void beecord_punctuation_free_text(const char *text) {
  if (text != nullptr) {
    SherpaOfflinePunctuationFreeText(text);
  }
}

extern "C" void beecord_punctuation_destroy(BeecordPunctuation *punctuation) {
  if (punctuation == nullptr) {
    return;
  }
  SherpaOnnxDestroyOfflinePunctuation(punctuation->punctuation);
  delete punctuation;
}

extern "C" BeecordVAD *beecord_vad_create(const char *model,
                                          int32_t threads,
                                          char *error,
                                          size_t error_size) {
  if (model == nullptr || threads <= 0) {
    set_error(error, error_size, "invalid VAD arguments");
    return nullptr;
  }
  SherpaOnnxVadModelConfig config;
  std::memset(&config, 0, sizeof(config));
  config.silero_vad.model = model;
  config.silero_vad.threshold = 0.5f;
  config.silero_vad.min_silence_duration = 0.5f;
  config.silero_vad.min_speech_duration = 0.25f;
  config.silero_vad.max_speech_duration = 20.0f;
  config.silero_vad.window_size = 512;
  config.sample_rate = 16000;
  config.num_threads = threads;
  config.provider = "cpu";
  const SherpaOnnxVoiceActivityDetector *vad =
      SherpaOnnxCreateVoiceActivityDetector(&config, 30.0f);
  if (vad == nullptr) {
    set_error(error, error_size, "failed to create Silero VAD");
    return nullptr;
  }
  return new BeecordVAD{vad};
}

extern "C" int beecord_vad_accept_pcm16(BeecordVAD *vad,
                                         const int16_t *samples,
                                         size_t sample_count,
                                         char *error,
                                         size_t error_size) {
  if (vad == nullptr || samples == nullptr || sample_count == 0 ||
      sample_count > (size_t)INT32_MAX) {
    set_error(error, error_size, "invalid VAD input");
    return -1;
  }
  std::unique_ptr<float[]> converted(new float[sample_count]);
  for (size_t i = 0; i < sample_count; ++i) {
    converted[i] = static_cast<float>(samples[i]) / 32768.0f;
  }
  SherpaOnnxVoiceActivityDetectorAcceptWaveform(
      vad->vad, converted.get(), static_cast<int32_t>(sample_count));
  return 0;
}

extern "C" int beecord_vad_next_segment(BeecordVAD *vad,
                                         float **samples,
                                         size_t *sample_count,
                                         int64_t *start_sample,
                                         char *error,
                                         size_t error_size) {
  if (vad == nullptr || samples == nullptr || sample_count == nullptr ||
      start_sample == nullptr) {
    set_error(error, error_size, "invalid VAD output pointers");
    return -1;
  }
  *samples = nullptr;
  *sample_count = 0;
  *start_sample = 0;
  if (SherpaOnnxVoiceActivityDetectorEmpty(vad->vad)) {
    return 1;
  }
  const SherpaOnnxSpeechSegment *segment =
      SherpaOnnxVoiceActivityDetectorFront(vad->vad);
  if (segment == nullptr || segment->start < 0 || segment->n <= 0) {
    set_error(error, error_size, "invalid VAD segment");
    SherpaOnnxDestroySpeechSegment(segment);
    SherpaOnnxVoiceActivityDetectorPop(vad->vad);
    return -1;
  }
  float *copy = new float[(size_t)segment->n];
  std::memcpy(copy, segment->samples, sizeof(float) * (size_t)segment->n);
  *samples = copy;
  *sample_count = (size_t)segment->n;
  *start_sample = segment->start;
  SherpaOnnxDestroySpeechSegment(segment);
  SherpaOnnxVoiceActivityDetectorPop(vad->vad);
  return 0;
}

extern "C" void beecord_vad_free_samples(float *samples) {
  delete[] samples;
}

extern "C" int beecord_vad_flush(BeecordVAD *vad,
                                 char *error,
                                 size_t error_size) {
  if (vad == nullptr) {
    set_error(error, error_size, "VAD is null");
    return -1;
  }
  SherpaOnnxVoiceActivityDetectorFlush(vad->vad);
  return 0;
}

extern "C" void beecord_vad_destroy(BeecordVAD *vad) {
  if (vad == nullptr) {
    return;
  }
  SherpaOnnxDestroyVoiceActivityDetector(vad->vad);
  delete vad;
}
