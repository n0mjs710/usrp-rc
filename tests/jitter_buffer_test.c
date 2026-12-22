/* Standalone test for the arrival-order FIFO jitter buffer (jitter_buffer.c).
 * Covers the behavior that replaced the seq-windowed design after the
 * 2026-08-05 incident: no sequence-number filtering, a small prefill ramp,
 * and bounded overflow that drops oldest-not-newest. Run by `make check`. */

#include "test.h"
#include "../src/audio.h"
#include "../src/jitter_buffer.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static void make_frame(int16_t *out, int16_t fill)
{
    for (unsigned i = 0; i < AUDIO_FRAME; i++)
        out[i] = fill;
}

static void test_priming_then_flows(void)
{
    printf("\n[1] priming ramp: silence until prefill target reached, then real frames flow\n");
    jitter_buffer_t *jb;
    jitter_buffer_create(&jb, 40u); /* 2 frames */

    int16_t f1[AUDIO_FRAME], f2[AUDIO_FRAME], out[AUDIO_FRAME];
    make_frame(f1, 111);
    make_frame(f2, 222);

    jitter_buffer_push(jb, f1);
    bool real = jitter_buffer_pull(jb, out);
    check(!real, "pull with only 1/2 prefill frames buffered returns silence (still priming)");

    jitter_buffer_push(jb, f2);
    real = jitter_buffer_pull(jb, out);
    check(real, "pull once prefill target reached returns a real frame");
    check(out[0] == 111, "first real frame out is the first one pushed (arrival order, not seq order)");

    jitter_buffer_destroy(jb);
}

static void test_steady_state_order(void)
{
    printf("\n[2] steady-state: frames drain in strict arrival (push) order\n");
    jitter_buffer_t *jb;
    jitter_buffer_create(&jb, 20u); /* 1 frame prefill -- minimal ramp */

    int16_t out[AUDIO_FRAME];
    for (int16_t v = 0; v < 5; v++) {
        int16_t f[AUDIO_FRAME];
        make_frame(f, v);
        jitter_buffer_push(jb, f);
    }

    int ok = 1;
    for (int16_t v = 0; v < 5; v++) {
        bool real = jitter_buffer_pull(jb, out);
        if (!real || out[0] != v) ok = 0;
    }
    check(ok, "5 pushed frames drain in the exact order pushed");

    jitter_buffer_destroy(jb);
}

static void test_overflow_drops_oldest(void)
{
    printf("\n[3] overflow: pushing past capacity drops oldest, keeps freshest, counts it\n");
    jitter_buffer_t *jb;
    jitter_buffer_create(&jb, 40u);

    /* Capacity at the default 40 ms prefill is 16 frames. Push 20 without pulling. */
    for (int16_t v = 0; v < 20; v++) {
        int16_t f[AUDIO_FRAME];
        make_frame(f, v);
        jitter_buffer_push(jb, f);
    }

    uint64_t overflow = jitter_buffer_overflow_count(jb);
    check(overflow == 4, "4 pushes beyond the 16-frame capacity were counted as overflow");

    int16_t out[AUDIO_FRAME];
    bool real = jitter_buffer_pull(jb, out);
    check(real && out[0] == 4, "oldest surviving frame is #4 (0..3 were dropped to make room)");

    jitter_buffer_destroy(jb);
}

static void test_genuine_underrun(void)
{
    printf("\n[4] genuine underrun: buffer runs dry mid-stream after priming\n");
    jitter_buffer_t *jb;
    jitter_buffer_create(&jb, 20u); /* 1 frame prefill */

    int16_t f[AUDIO_FRAME], out[AUDIO_FRAME];
    make_frame(f, 42);
    jitter_buffer_push(jb, f);

    bool real = jitter_buffer_pull(jb, out);
    check(real, "prefill satisfied, first pull is real");

    real = jitter_buffer_pull(jb, out);
    check(!real, "pull with nothing buffered (post-priming) returns silence");
    int16_t all_zero = 0;
    for (unsigned i = 0; i < AUDIO_FRAME; i++) all_zero |= out[i];
    check(all_zero == 0, "underrun silence is actually zeroed, not stale data");

    uint64_t silence = jitter_buffer_silence_count(jb);
    check(silence == 1, "genuine underrun is counted as silence (unlike priming silence)");

    jitter_buffer_destroy(jb);
}

static void test_flush_rearms_priming(void)
{
    printf("\n[5] flush mid-stream drains pending audio and re-arms the prefill ramp\n");
    jitter_buffer_t *jb;
    jitter_buffer_create(&jb, 40u); /* 2 frame prefill */

    int16_t f[AUDIO_FRAME], out[AUDIO_FRAME];
    make_frame(f, 7);
    jitter_buffer_push(jb, f);
    jitter_buffer_push(jb, f);
    jitter_buffer_pull(jb, out); /* consumes prefill, now steady-state */

    jitter_buffer_flush(jb);

    make_frame(f, 9);
    jitter_buffer_push(jb, f);
    bool real = jitter_buffer_pull(jb, out);
    check(!real, "after flush, a single push is not enough -- priming ramp restarted");

    jitter_buffer_push(jb, f);
    real = jitter_buffer_pull(jb, out);
    check(real, "second push after flush satisfies the re-armed prefill target");

    jitter_buffer_destroy(jb);
}

/* Only VOICE and OPUS packets carry key state; a VOICE packet is the bare header
 * or the full 352 bytes. */
int main(void)
{
    test_priming_then_flows();
    test_steady_state_order();
    test_overflow_drops_oldest();
    test_genuine_underrun();
    test_flush_rearms_priming();

    return test_done("jitter_buffer_test");
}
