#pragma once

/* The link: USRP over UDP to a reflector, ASL or another USRP peer, PCM or Opus. The
 * socket, the packets, keying, receive, the jitter buffer and reflector registration.
 * What goes to the link and when, regen, auto-off and the link mode are main.c's: this
 * is the transport, as radio.h is for the radio. */

#include "audio.h"
#include "config.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    /* A link transmission began. */
    void (*rx_start)(void *arg, uint64_t now);
    /* It ended: the peer unkeyed (`why` NULL), the watchdog ran out, or link_rx_end(). */
    void (*rx_end)(void *arg, uint64_t now, const char *why);
    /* The reflector names the repeater that keyed the link. */
    void (*rx_source)(void *arg, const char *name);
    /* A frame of traffic, either way: link.auto_off_min in idle mode starts again. */
    void (*traffic)(void *arg);
    /* Is the link on at all? Off, packets are read and dropped. */
    bool (*listening)(void *arg);
    /* Is link audio being repeated now? Audio that isn't is not kept: it would play late. */
    bool (*wanted)(void *arg);
    void *arg;
} link_events_t;

typedef struct link link_t;

/* *out is NULL with link.enabled false. -1 on an error, logged. */
int  link_create(link_t **out, const config_t *cfg, int epfd, const link_events_t *ev);
void link_destroy(link_t *l);

/* An epoll event: false if `fd` isn't the link's. */
bool link_handle(link_t *l, int fd);

/* Key or unkey the link toward the peer. True if that changed it. Unkeying pads out any
 * partial Opus frame first. */
bool link_key(link_t *l, bool on);
bool link_keyed(const link_t *l);

/* One frame of local audio to the link, keyed. */
void link_send(link_t *l, const int16_t frame[AUDIO_FRAME]);

/* The next frame of link audio to transmit. False: silence, the buffer filling or dry. */
bool link_pull(link_t *l, int16_t frame[AUDIO_FRAME]);

/* End a link transmission that is being received, as an unkey would: the link turned off,
 * or the repeater down. `why` NULL is not a warning. */
void link_rx_end(link_t *l, uint64_t now, const char *why);

/* For the line at the end of a transmission: its codec, and the jitter buffer's overflows
 * and silences in it. */
void link_rx_report(link_t *l, const char **codec, uint64_t *overflow, uint64_t *silence);

/* The watchdog and the registration PING. 0 = none. */
uint64_t link_next_deadline(const link_t *l);
void     link_tick(link_t *l, uint64_t now);
