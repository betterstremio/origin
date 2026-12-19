/* A replaceable library. FFmpeg has no network or file protocols. The caller owns all input and the RGB output. */
#include "core/seekpreview.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/intreadwrite.h>
#include <math.h>
#include <string.h>

typedef struct {
  SpRead read;
  void *ctx;
  int64_t pos, size;
} Input;

static int read_bytes(void *opaque, uint8_t *dst, int len) {
  Input *in = opaque;
  if (in->size >= 0 && in->pos >= in->size)
    return AVERROR_EOF;
  int n = in->read(in->ctx, in->pos, dst, len, &in->size);
  if (n <= 0 || n > len || in->size < n || in->pos > in->size - n)
    return AVERROR_EXIT;
  in->pos += n;
  return n;
}
static int64_t seek_bytes(void *opaque, int64_t offset, int mode) {
  Input *in = opaque;
  mode &= ~AVSEEK_FORCE;
  if (mode == AVSEEK_SIZE)
    return in->size;
  if (mode != SEEK_SET || offset < 0 || offset > in->size)
    return AVERROR(EINVAL);
  return in->pos = offset;
}

static unsigned char clamp8(int x) {
  return x < 0 ? 0 : x > 255 ? 255 : x;
}
static int sample(const AVFrame *f, int p, int x, int y, int ten) {
  const uint8_t *row = f->data[p] + (ptrdiff_t)y * f->linesize[p];
  return ten ? AV_RL16(row + 2 * x) >> 2 : row[x];
}
/* Read only the pixels needed for a small, letterboxed thumbnail. */
static int scale_frame(const AVFrame *f, unsigned char *rgb) {
  int ten = f->format == AV_PIX_FMT_YUV420P10LE;
  if ((!ten && f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P) || f->width <= 0 ||
      f->height <= 0 || f->width > 4096 || f->height > 4096)
    return 0;
  double scale = fmin((double)SP_WIDTH / f->width, (double)SP_HEIGHT / f->height);
  int w = (int)(f->width * scale + .5), h = (int)(f->height * scale + .5);
  if (!w || !h)
    return 0;
  memset(rgb, 0, SP_BYTES);
  for (int y = 0; y < h; ++y) {
    unsigned char *p = rgb + 3 * ((y + (SP_HEIGHT - h) / 2) * SP_WIDTH + (SP_WIDTH - w) / 2);
    for (int x = 0; x < w; ++x) {
      int sx = x * f->width / w, sy = y * f->height / h;
      int l = 298 * (sample(f, 0, sx, sy, ten) - 16) + 128;
      int u = sample(f, 1, sx / 2, sy / 2, ten) - 128, v = sample(f, 2, sx / 2, sy / 2, ten) - 128;
      *p++ = clamp8((l + 459 * v) >> 8);
      *p++ = clamp8((l - 55 * u - 136 * v) >> 8);
      *p++ = clamp8((l + 541 * u) >> 8);
    }
  }
  return 1;
}

__attribute__((visibility("default"))) int sp_decode_v1(SpRead read, void *ctx, double seconds, unsigned char *rgb) {
  if (!isfinite(seconds) || seconds < 0 || seconds > 86400)
    return 0;
  /* The plugin links its own hidden FFmpeg. Bound individual allocations from container metadata. */
  av_max_alloc(24 * 1024 * 1024);
  av_log_set_level(AV_LOG_QUIET);
  Input in = { read, ctx, 0, -1 };
  int ok = 0, vi = -1;
  AVFormatContext *fmt = avformat_alloc_context();
  AVCodecContext *dec = NULL;
  AVFrame *frame = av_frame_alloc();
  AVPacket *pkt = av_packet_alloc();
  int len = 128 * 1024;
  unsigned char *buf = av_malloc(len);
  AVIOContext *io = buf ? avio_alloc_context(buf, len, 0, &in, read_bytes, NULL, seek_bytes) : NULL;
  if (!io) {
    av_free(buf);
    goto done;
  }
  if (!fmt || !frame || !pkt)
    goto done;
  fmt->pb = io;
  fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
  fmt->max_streams = 64;
  fmt->max_index_size = 2 << 20;
  fmt->format_probesize = len;
  if (avformat_open_input(&fmt, NULL, NULL, NULL) < 0)
    goto done;
  for (unsigned i = 0; i < fmt->nb_streams; i++) {
    AVStream *s = fmt->streams[i];
    if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !(s->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
      vi = (int)i;
      break;
    }
  }
  if (vi < 0)
    goto done;
  AVStream *s = fmt->streams[vi];
  const AVCodecParameters *par = s->codecpar;
  if ((par->codec_id != AV_CODEC_ID_H264 && par->codec_id != AV_CODEC_ID_HEVC) || par->width <= 0 || par->height <= 0 ||
      (int64_t)par->width * par->height > 4096 * 2160)
    goto done;
  const AVCodec *codec = avcodec_find_decoder(par->codec_id);
  if (!codec || !(dec = avcodec_alloc_context3(codec)) || avcodec_parameters_to_context(dec, par) < 0)
    goto done;
  dec->max_pixels = 4096 * 2304;
  dec->thread_count = 1;
  dec->skip_frame = AVDISCARD_NONKEY;
  dec->skip_loop_filter = AVDISCARD_ALL;
  if (avcodec_open2(dec, codec, NULL) < 0)
    goto done;
  int64_t ts = av_rescale_q((int64_t)(seconds * 1000), (AVRational){ 1, 1000 }, s->time_base);
  if (av_seek_frame(fmt, vi, ts, AVSEEK_FLAG_BACKWARD) < 0)
    goto done;
  for (int i = 0; i < 128 && av_read_frame(fmt, pkt) >= 0; i++) {
    if (pkt->stream_index == vi && (pkt->flags & AV_PKT_FLAG_KEY)) {
      if (pkt->pts == AV_NOPTS_VALUE || fabs(pkt->pts * av_q2d(s->time_base) - seconds) > 15)
        break;
      if (avcodec_send_packet(dec, pkt) >= 0) {
        avcodec_send_packet(dec, NULL);
        if (avcodec_receive_frame(dec, frame) >= 0)
          ok = scale_frame(frame, rgb);
      }
      break;
    }
    av_packet_unref(pkt);
  }
done:
  av_packet_free(&pkt);
  av_frame_free(&frame);
  avcodec_free_context(&dec);
  avformat_close_input(&fmt);
  if (io)
    av_freep(&io->buffer);
  avio_context_free(&io);
  return ok;
}
