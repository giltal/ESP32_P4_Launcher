#define ra_enc_open ra_enc_open_impl
#define ra_enc_write ra_enc_write_impl
#define ra_enc_close ra_enc_close_impl
#define calloc ra_co_calloc
#define free ra_co_free
#include "layer3.h"
#include "track.h"
#include <FLAC/stream_encoder.h>
#include <stdlib.h>
#include <string.h>
#include <vorbis/vorbisenc.h>
struct ra_enc {
  enum ra_format kind;
  FILE *out;
  FLAC__StreamEncoder *fl;
  shine_t mp;
  int used, step, vi_ok, vd_ok, vb_ok, os_ok;
  int16_t mb[1152 * 2];
  FLAC__int32 fbuf[2 * 588];
  vorbis_info vi;
  vorbis_dsp_state vd;
  vorbis_block vb;
  ogg_stream_state os;
};
static bool put(FILE *f, const void *p, size_t n) {
  return !n || fwrite(p, 1, n, f) == n;
}
static void le32(unsigned char *p, uint32_t v) {
  for (int i = 0; i < 4; i++)
    p[i] = v >> (8 * i);
}
static FLAC__StreamEncoderWriteStatus fw(const FLAC__StreamEncoder *e,
                                         const FLAC__byte b[], size_t n,
                                         uint32_t s, uint32_t i, void *o) {
  (void)e;
  (void)i;
  (void)s;
  return put(o, b, n) ? FLAC__STREAM_ENCODER_WRITE_STATUS_OK
                      : FLAC__STREAM_ENCODER_WRITE_STATUS_FATAL_ERROR;
}
static FLAC__StreamEncoderSeekStatus fs(const FLAC__StreamEncoder *e,
                                        FLAC__uint64 pos, void *o) {
  (void)e;
  return pos <= INT32_MAX && !fseek(o, (long)pos, SEEK_SET)
             ? FLAC__STREAM_ENCODER_SEEK_STATUS_OK
             : FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
}
static FLAC__StreamEncoderTellStatus ft(const FLAC__StreamEncoder *e,
                                        FLAC__uint64 *p, void *o) {
  (void)e;
  long n = ftell(o);
  if (n < 0)
    return FLAC__STREAM_ENCODER_TELL_STATUS_ERROR;
  *p = n;
  return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}
static bool pages(ra_enc *x, bool flush) {
  ogg_page pg;
  int n;
  while ((n = flush ? ogg_stream_flush(&x->os, &pg)
                    : ogg_stream_pageout(&x->os, &pg)) > 0) {
    if (!put(x->out, pg.header, pg.header_len) ||
        !put(x->out, pg.body, pg.body_len))
      return false;
  }
  return n == 0;
}
static bool drain(ra_enc *x) {
  int v;
  while ((v = vorbis_analysis_blockout(&x->vd, &x->vb)) == 1) {
    if (vorbis_analysis(&x->vb, NULL) || vorbis_bitrate_addblock(&x->vb))
      return false;
    ogg_packet p;
    int n;
    while ((n = vorbis_bitrate_flushpacket(&x->vd, &p)) == 1)
      if (ogg_stream_packetin(&x->os, &p) || !pages(x, false))
        return false;
    if (n < 0)
      return false;
  }
  return v == 0;
}
ra_enc *ra_enc_open(FILE *out, enum ra_format fmt, uint32_t samples) {
  ra_enc *x = calloc(1, sizeof *x);
  if (!x)
    return NULL;
  x->kind = fmt;
  x->out = out;
  if (fmt == RA_WAV) {
    unsigned char h[44] = {'R', 'I', 'F', 'F', 0,   0,   0,   0,   'W', 'A',
                           'V', 'E', 'f', 'm', 't', ' ', 16,  0,   0,   0,
                           1,   0,   2,   0,   0,   0,   0,   0,   0,   0,
                           0,   0,   4,   0,   16,  0,   'd', 'a', 't', 'a'};
    le32(h + 4, 36 + samples * 4);
    le32(h + 24, 44100);
    le32(h + 28, 176400);
    le32(h + 40, samples * 4);
    if (!put(out, h, 44))
      goto fail;
  } else if (fmt == RA_FLAC) {
    x->fl = FLAC__stream_encoder_new();
    if (!x->fl || !FLAC__stream_encoder_set_channels(x->fl, 2) ||
        !FLAC__stream_encoder_set_sample_rate(x->fl, 44100) ||
        !FLAC__stream_encoder_set_bits_per_sample(x->fl, 16) ||
        !FLAC__stream_encoder_set_compression_level(x->fl, 1) ||
        !FLAC__stream_encoder_set_total_samples_estimate(x->fl, samples) ||
        FLAC__stream_encoder_init_stream(x->fl, fw, fs, ft, NULL, out) !=
            FLAC__STREAM_ENCODER_INIT_STATUS_OK)
      goto fail;
  } else if (fmt == RA_MP3) {
    shine_config_t cfg = {0};
    shine_set_config_mpeg_defaults(&cfg.mpeg);
    cfg.wave.channels = PCM_STEREO;
    cfg.wave.samplerate = 44100;
    cfg.mpeg.bitr = 192;
    cfg.mpeg.mode = STEREO;
    x->mp = shine_initialise(&cfg);
    if (!x->mp)
      goto fail;
    x->step = shine_samples_per_pass(x->mp);
    if (x->step <= 0 || x->step > 1152)
      goto fail;
  } else if (fmt == RA_OGG) {
    vorbis_info_init(&x->vi);
    x->vi_ok = 1;
    if (vorbis_encode_init_vbr(&x->vi, 2, 44100, 0.4f) ||
        vorbis_analysis_init(&x->vd, &x->vi))
      goto fail;
    x->vd_ok = 1;
    if (vorbis_block_init(&x->vd, &x->vb))
      goto fail;
    x->vb_ok = 1;
    if (ogg_stream_init(&x->os, (int)(0x52430000u ^ samples)))
      goto fail;
    x->os_ok = 1;
    vorbis_comment vc;
    vorbis_comment_init(&vc);
    ogg_packet a, b, c;
    int r = vorbis_analysis_headerout(&x->vd, &vc, &a, &b, &c) ||
            ogg_stream_packetin(&x->os, &a) ||
            ogg_stream_packetin(&x->os, &b) || ogg_stream_packetin(&x->os, &c);
    vorbis_comment_clear(&vc);
    if (r || !pages(x, true))
      goto fail;
  } else
    goto fail;
  return x;
fail:
  ra_enc_close(x, false);
  return NULL;
}
static bool mpwrite(ra_enc *x) {
  int n = 0;
  unsigned char *b = shine_encode_buffer_interleaved(x->mp, x->mb, &n);
  x->used = 0;
  return n >= 0 && (!n || b) && put(x->out, b, n);
}
bool ra_enc_write(ra_enc *x, const int16_t *p, unsigned n) {
  if (x->kind == RA_WAV)
    return put(x->out, p, (size_t)n * 4);
  while (n) {
    unsigned k = n > 588 ? 588 : n;
    if (x->kind == RA_FLAC) {
      for (unsigned i = 0; i < 2 * k; i++)
        x->fbuf[i] = p[i];
      if (!FLAC__stream_encoder_process_interleaved(x->fl, x->fbuf, k))
        return false;
    } else if (x->kind == RA_MP3) {
      if (k > (unsigned)(x->step - x->used))
        k = x->step - x->used;
      memcpy(x->mb + 2 * x->used, p, k * 4);
      x->used += k;
      if (x->used == x->step && !mpwrite(x))
        return false;
    } else {
      float **buf = vorbis_analysis_buffer(&x->vd, k);
      if (!buf)
        return false;
      for (unsigned i = 0; i < k; i++) {
        buf[0][i] = p[2 * i] / 32768.f;
        buf[1][i] = p[2 * i + 1] / 32768.f;
      }
      if (vorbis_analysis_wrote(&x->vd, k) || !drain(x))
        return false;
    }
    n -= k;
    p += k * 2;
  }
  return true;
}
bool ra_enc_close(ra_enc *x, bool finish) {
  bool ok = true;
  if (x->fl) {
    if (finish)
      ok = FLAC__stream_encoder_finish(x->fl);
    FLAC__stream_encoder_delete(x->fl);
  }
  if (x->mp) {
    if (finish) {
      if (x->used) {
        memset(x->mb + 2 * x->used, 0, (x->step - x->used) * 4);
        ok = mpwrite(x);
      }
      /* Flush the analysis/filterbank delay. The last input samples would
       * otherwise disappear for tracks ending close to an MP3 frame edge. */
      memset(x->mb, 0, x->step * 4);
      if (ok)
        ok = mpwrite(x);
      int n = 0;
      unsigned char *b = shine_flush(x->mp, &n);
      ok = ok && n >= 0 && (!n || b) && put(x->out, b, n);
    }
    shine_close(x->mp);
  }
  if (x->kind == RA_OGG && finish)
    ok = !vorbis_analysis_wrote(&x->vd, 0) && drain(x) && pages(x, true);
  if (x->os_ok)
    ogg_stream_clear(&x->os);
  if (x->vb_ok)
    vorbis_block_clear(&x->vb);
  if (x->vd_ok)
    vorbis_dsp_clear(&x->vd);
  if (x->vi_ok)
    vorbis_info_clear(&x->vi);
  free(x);
  return ok;
}
