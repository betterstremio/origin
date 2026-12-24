#pragma once
#include <stddef.h>

/* Xtream puts the login in the path. Only show the HTTP(S) scheme, host and port. */
const char *log_url(const char *url, char *buf, size_t n);

/* A player error or a JSON reply can repeat a whole address. */
const char *log_player_message(const char *text);
