#pragma once

#include <stdint.h>

/* A non-blocking UDP socket bound to bind_addr:bind_port and connected to the peer,
 * or not connected if peer_addr is NULL. -1 on error, logged. */
int make_udp_socket(const char *bind_addr, uint16_t bind_port,
                    const char *peer_addr, uint16_t peer_port);

/* Logs a recv() error at most once each 5 s per socket. */
void log_recv_error(const char *label, uint64_t *last_logged_ms, uint64_t now);
