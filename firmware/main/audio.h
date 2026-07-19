#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void audio_init(void);

// Records mono 16-bit PCM from the mic at SAMPLE_RATE_HZ for as long as
// keep_going() returns true (capped at MAX_RECORD_SEC), wraps it in a WAV
// container, and returns a malloc'd buffer (caller frees) via *out.
// Returns the number of PCM frames captured (0 on error).
size_t audio_record_wav(bool (*keep_going)(void), uint8_t **out, size_t *out_len);
