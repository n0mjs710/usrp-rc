#include "words.h"

#define WORD(name, peak, ...) static const uint8_t w_##name[] = {__VA_ARGS__};
#include "words.inc"
#undef WORD

const word_t WORDS[] = {
#define WORD(name, peak, ...) {#name, w_##name, sizeof(w_##name), peak},
#include "words.inc"
#undef WORD
};

const int WORDS_N = (int)(sizeof(WORDS) / sizeof(WORDS[0]));
