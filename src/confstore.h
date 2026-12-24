#pragma once

#include "confedit.h"

/* The configuration file and its earlier versions, for the editor. Each save puts the file
 * it replaces in versions/ next to it, by the time it was written. */

#define CONFSTORE_VERSIONS 20

typedef struct {
    char path[400];     /* the file itself, links followed */
    char dir[400];
    char base[100];
} confstore_t;

int   confstore_open(confstore_t *s, const char *path);   /* -1: no such file, errno set */
/* Can this user replace the file? If not, why has the reason. */
bool  confstore_writable(const confstore_t *s, char *why, size_t n);
char *confstore_read(const confstore_t *s, char *why, size_t n);
bool  confstore_save(const confstore_t *s, const char *text, char *why, size_t n);
bool  confstore_version(const confstore_t *s, int i, ce_version_t *out);
char *confstore_version_text(const confstore_t *s, int i);
