#include "morse.h"
#include "log.h"

#include <string.h>
#include <ctype.h>

typedef struct {
    char        ch;
    const char *pattern;
} morse_entry_t;

static const morse_entry_t MORSE_TABLE[] = {
    {'A', ".-"},    {'B', "-..."},  {'C', "-.-."},  {'D', "-.."},
    {'E', "."},     {'F', "..-."},  {'G', "--."},   {'H', "...."},
    {'I', ".."},    {'J', ".---"},  {'K', "-.-"},   {'L', ".-.."},
    {'M', "--"},    {'N', "-."},    {'O', "---"},   {'P', ".--."},
    {'Q', "--.-"},  {'R', ".-."},   {'S', "..."},   {'T', "-"},
    {'U', "..-"},   {'V', "...-"},  {'W', ".--"},   {'X', "-..-"},
    {'Y', "-.--"},  {'Z', "--.."},
    {'0', "-----"}, {'1', ".----"}, {'2', "..---"}, {'3', "...--"},
    {'4', "....-"}, {'5', "....."}, {'6', "-...."}, {'7', "--..."},
    {'8', "---.."}, {'9', "----."},
    {'.', ".-.-.-"}, {',', "--..--"}, {'?', "..--.."}, {'\'', ".----."},
    {'!', "-.-.--"}, {'/', "-..-."},  {'(', "-.--."},  {')', "-.--.-"},
    {'&', ".-..."},  {':', "---..."}, {';', "-.-.-."}, {'=', "-...-"},
    {'+', ".-.-."},  {'-', "-....-"}, {'_', "..--.-"}, {'"', ".-..-."},
    {'@', ".--.-."},
};
#define MORSE_TABLE_N (sizeof(MORSE_TABLE) / sizeof(MORSE_TABLE[0]))

static const char *lookup(char ch)
{
    for (size_t i = 0; i < MORSE_TABLE_N; i++)
        if (MORSE_TABLE[i].ch == ch)
            return MORSE_TABLE[i].pattern;
    return NULL;
}

int morse_has_code(char ch)
{
    return ch == ' ' || lookup((char)toupper((unsigned char)ch)) != NULL;
}

static void silence(playlist_t *l, double seconds)
{
    playlist_silence(l, (size_t)(seconds * AUDIO_RATE));
}

void morse_render(playlist_t *l, const char *text, int wpm, double pitch_hz, double level,
                  double ducked)
{
    if (wpm <= 0)
        return;

    double dit  = 1.2 / (double)wpm;   /* seconds */
    double dah  = dit * 3.0;
    double ele  = dit;
    double chr  = dit * 3.0;
    double word = dit * 7.0;
    size_t ndit = (size_t)AUDIO_MS((int)(dit * 1000.0));
    size_t ndah = (size_t)AUDIO_MS((int)(dah * 1000.0));
    bool   first_char_in_word = true;

    for (const char *p = text; *p; p++) {
        char ch = (char)toupper((unsigned char)*p);

        if (ch == ' ') {
            silence(l, word);
            first_char_in_word = true;
            continue;
        }

        const char *pattern = lookup(ch);
        if (!pattern) {
            LOGW("morse: no code for '%c' — skipped\n", ch);
            continue;
        }

        if (!first_char_in_word)
            silence(l, chr);
        first_char_in_word = false;

        for (int i = 0; pattern[i]; i++) {
            if (i > 0)
                silence(l, ele);
            playlist_ducking_tone(l, pitch_hz, pattern[i] == '-' ? ndah : ndit, level, ducked);
        }
    }
}
