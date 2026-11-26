// The C library calls the trx64u library uses beyond string.h, and the character classes it uses. Base 4.0 (MultiCore T239.3 D58): the library is linked
// into the app, so the calls are the app's C library (newlib, linked with the base); a copy of our own would replace the base's printf family in the whole
// image. The character classes stay inline (no locale table is read).
#ifndef TRX64U_LIBC_EXTRA_H
#define TRX64U_LIBC_EXTRA_H

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>      // snprintf, vsnprintf
#include <stdlib.h>     // atoi
#include <string.h>     // strspn
#include <strings.h>    // strcasecmp, strncasecmp

static inline int lc_isdigit(int c) { return c >= '0' && c <= '9'; }
static inline int lc_isalpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static inline int lc_isxdigit(int c) { return lc_isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
static inline int lc_toupper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static inline int lc_tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

#endif
