#include "beecord_asr.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char *argv[]) {
  if (argc != 6 && argc != 7) {
    std::fprintf(stderr,
                 "usage: %s <encoder.onnx> <decoder.onnx> <tokens.txt> "
                 "<threads> <audio-s16le-16k-mono.pcm> [punctuation.onnx]\n",
                 argv[0]);
    return 2;
  }
  const int32_t threads = std::atoi(argv[4]);
  std::ifstream input(argv[5], std::ios::binary);
  if (!input) {
    std::fprintf(stderr, "cannot open PCM file\n");
    return 1;
  }
  std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
  if (bytes.empty() || bytes.size() % sizeof(int16_t) != 0) {
    std::fprintf(stderr, "PCM file must contain complete int16 samples\n");
    return 1;
  }
  std::vector<int16_t> samples(bytes.size() / sizeof(int16_t));
  std::memcpy(samples.data(), bytes.data(), bytes.size());

  char error[1024] = {0};
  BeecordASR *asr = beecord_asr_create(argv[1], argv[2], argv[3], threads,
                                       error, sizeof(error));
  if (asr == nullptr) {
    std::fprintf(stderr, "%s\n", error);
    return 1;
  }
  char *text = nullptr;
  const int status = beecord_asr_decode_pcm16(
      asr, samples.data(), samples.size(), &text, error, sizeof(error));
  if (status != 0) {
    std::fprintf(stderr, "%s\n", error);
    beecord_asr_destroy(asr);
    return 1;
  }
  if (argc == 7) {
    BeecordPunctuation *punctuation =
        beecord_punctuation_create(argv[6], error, sizeof(error));
    if (punctuation == nullptr) {
      std::fprintf(stderr, "%s\n", error);
      beecord_asr_free_text(text);
      beecord_asr_destroy(asr);
      return 1;
    }
    const char *punctuated =
        beecord_punctuation_add(punctuation, text, error, sizeof(error));
    if (punctuated == nullptr) {
      std::fprintf(stderr, "%s\n", error);
      beecord_punctuation_destroy(punctuation);
      beecord_asr_free_text(text);
      beecord_asr_destroy(asr);
      return 1;
    }
    std::printf("%s\n", punctuated);
    beecord_punctuation_free_text(punctuated);
    beecord_punctuation_destroy(punctuation);
  } else {
    std::printf("%s\n", text);
  }
  beecord_asr_free_text(text);
  beecord_asr_destroy(asr);
  return 0;
}
