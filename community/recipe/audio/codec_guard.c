/* Xiph/Vorbis and Shine assume some allocations succeed; convert failures into
 * a track abort and free the whole per-encoder heap. Never let an SD partial
 * become final. */
#include "track.h"
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef struct area {
  struct area *prev, *next;
  size_t size;
  max_align_t align;
} area;
static area *head;
static size_t bytes;
static bool busy, poisoned;
static jmp_buf handler;
#define CODEC_BUDGET (8u * 1024u * 1024u)
void *ra_co_malloc(size_t n) {
  if (!busy)
    return NULL;
  if (n > CODEC_BUDGET - bytes || n > SIZE_MAX - sizeof(area))
    longjmp(handler, 1);
  area *a = malloc(sizeof *a + n);
  if (!a)
    longjmp(handler, 1);
  a->prev = NULL;
  a->next = head;
  if (head)
    head->prev = a;
  a->size = n;
  head = a;
  bytes += n;
  return a + 1;
}
void ra_co_free(void *p) {
  if (!p)
    return;
  area *a = ((area *)p) - 1;
  if (a->prev)
    a->prev->next = a->next;
  else
    head = a->next;
  if (a->next)
    a->next->prev = a->prev;
  bytes -= a->size;
  free(a);
}
void *ra_co_calloc(size_t n, size_t m) {
  if (m && n > SIZE_MAX / m)
    longjmp(handler, 1);
  void *p = ra_co_malloc(n * m);
  memset(p, 0, n * m);
  return p;
}
void *ra_co_realloc(void *p, size_t n) {
  if (!p)
    return ra_co_malloc(n);
  if (!n) {
    ra_co_free(p);
    return NULL;
  }
  area *a = (area *)p - 1;
  void *q = ra_co_malloc(n);
  memcpy(q, p, a->size < n ? a->size : n);
  ra_co_free(p);
  return q;
}
char *ra_co_strdup(const char *s) {
  size_t n = strlen(s) + 1;
  char *p = ra_co_malloc(n);
  memcpy(p, s, n);
  return p;
}
static void cleanup(void) {
  while (head)
    ra_co_free(head + 1);
  busy = poisoned = false;
}
extern ra_enc *ra_enc_open_impl(FILE *, enum ra_format, uint32_t);
extern bool ra_enc_write_impl(ra_enc *, const int16_t *, unsigned);
extern bool ra_enc_close_impl(ra_enc *, bool);
ra_enc *ra_enc_open(FILE *f, enum ra_format fmt, uint32_t frames) {
  if (busy)
    return NULL;
  busy = true;
  if (setjmp(handler)) {
    cleanup();
    return NULL;
  }
  ra_enc *x = ra_enc_open_impl(f, fmt, frames);
  if (!x)
    cleanup();
  return x;
}
bool ra_enc_write(ra_enc *x, const int16_t *p, unsigned n) {
  if (!busy || poisoned)
    return false;
  if (setjmp(handler)) {
    poisoned = true;
    return false;
  }
  return ra_enc_write_impl(x, p, n);
}
bool ra_enc_close(ra_enc *x, bool finish) {
  if (!busy)
    return false;
  if (poisoned) {
    cleanup();
    return false;
  }
  if (setjmp(handler)) {
    cleanup();
    return false;
  }
  bool ok = ra_enc_close_impl(x, finish);
  cleanup();
  return ok;
}
