#include "beecord_asr.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "sherpa-onnx/c-api/c-api.h"

struct BeecordASR {
  const SherpaOnnxOfflineRecognizer *recognizer = nullptr;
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
