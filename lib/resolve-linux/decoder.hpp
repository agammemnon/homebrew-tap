#pragma once
#include "movie.hpp"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/hwcontext.h>
}
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <linux/openat2.h>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
static bool tracing = false;
static void check(int err, const char *op) {
  if (err >= 0)
    return;
  char msg[AV_ERROR_MAX_STRING_SIZE];
  av_strerror(err, msg, sizeof msg);
  throw std::runtime_error(std::string(op) + ": " + msg);
}
// We open only local, regular, seekable MOV/MP4 files. All decoder reads
// use a descriptor to the same inode that was checked when the view opened.
struct Source {
  static inline std::atomic<uint64_t> serial{0};
  const uint64_t id = ++serial;
  std::atomic<bool> cpuOnly{false};
  int fd = -1;
  struct stat st{};
  explicit Source(const char *path, bool canonical = false) {
    constexpr int flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
    if (canonical) {
      struct open_how how{};
      how.flags = flags;
      how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
      fd = syscall(SYS_openat2, AT_FDCWD, path, &how, sizeof(how));
    } else
      fd = open(path, flags);
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) {
      if (fd >= 0)
        close(fd);
      throw std::runtime_error("not a readable regular file");
    }
  }
  Source(const Source &) = delete;
  ~Source() { close(fd); }
  bool unchanged() const {
    struct stat now{};
    return !fstat(fd, &now) && now.st_size == st.st_size && now.st_mtim.tv_sec == st.st_mtim.tv_sec &&
           now.st_mtim.tv_nsec == st.st_mtim.tv_nsec;
  }
};
struct Input {
  AVFormatContext *ctx = nullptr;
  explicit Input(int fd) {
    std::string path = "/proc/self/fd/" + std::to_string(fd);
    AVDictionary *opts = nullptr;
    av_dict_set(&opts, "protocol_whitelist", "file", 0);
    av_dict_set(&opts, "enable_drefs", "0", 0);
    int rc = avformat_open_input(&ctx, path.c_str(), av_find_input_format("mov"), &opts);
    av_dict_free(&opts);
    check(rc, "open movie");
  }
  Input(const Input &) = delete;
  ~Input() { avformat_close_input(&ctx); }
};
struct Description : Movie {
  int video = -1, audio = -1;
  AVCodecID codec = AV_CODEC_ID_NONE;
  int fmt = 0;
  std::vector<int64_t> keys;
  explicit Description(int fd) {
    Input in(fd);
    auto *c = in.ctx;
    check(avformat_find_stream_info(c, nullptr), "inspect tracks");
    for (unsigned i = 0; i < c->nb_streams; i++) {
      auto *s = c->streams[i];
      auto *p = s->codecpar;
      if (p->codec_type == AVMEDIA_TYPE_VIDEO && !(s->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
        require(video < 0, "multiple video tracks");
        video = i;
      } else if (p->codec_type == AVMEDIA_TYPE_AUDIO) {
        require(audio < 0, "multiple audio tracks");
        audio = i;
      } else
        require(false, "extra tracks or embedded art");
    }
    require(video >= 0, "no video");
    auto *s = c->streams[video];
    auto *p = s->codecpar;
    require(p->codec_id == AV_CODEC_ID_H264 || p->codec_id == AV_CODEC_ID_HEVC, "other codec");
    codec = p->codec_id;
    require(s->start_time == 0 && s->nb_frames > 0 && s->duration > 0,
            "unknown frame count or track offset");
    auto fps = s->avg_frame_rate;
    require(fps.num > 0 && fps.den > 0 && av_cmp_q(fps, s->r_frame_rate) == 0 && av_q2d(fps) <= 240 &&
                s->nb_frames <= UINT32_MAX / fps.den &&
                std::abs(av_q2d(s->time_base) * s->duration * av_q2d(fps) - s->nb_frames) < 0.01,
            "variable or unsupported frame rate");
    fpsN = fps.num;
    fpsD = fps.den;
    frames = s->nb_frames;
    // Use demuxer keyframe positions to spread unrelated requests over
    // up to three decoders without contending on one timeline seek lock.
    const int entries = avformat_index_get_entries_count(s);
    if (entries > 0 && entries <= 2000000) {
      for (int i = 0; i < entries; i++) {
        const auto *e = avformat_index_get_entry(s, i);
        if (e && (e->flags & AVINDEX_KEYFRAME)) {
          auto k = av_rescale_q(e->timestamp, s->time_base, av_inv_q(fps));
          keys.push_back(std::max<int64_t>(0, k));
        }
      }
    }
    w = p->width;
    h = p->height;
    fmt = p->format;
    require(w > 0 && h > 0 && w <= 8192 && h <= 8192 && !(w % 2) && !(h % 2), "unsupported dimensions");
    require(fmt == AV_PIX_FMT_YUV420P || fmt == AV_PIX_FMT_YUV420P10LE || fmt == AV_PIX_FMT_YUV422P ||
                fmt == AV_PIX_FMT_YUV422P10LE,
            "expected 8/10-bit 4:2:0 or 4:2:2");
    require(p->color_range != AVCOL_RANGE_JPEG, "full range unsupported");
    require(p->field_order == AV_FIELD_PROGRESSIVE || p->field_order == AV_FIELD_UNKNOWN, "interlaced");
    require(!s->sample_aspect_ratio.num || s->sample_aspect_ratio.num == s->sample_aspect_ratio.den,
            "non-square pixels");
    auto *rot =
        av_packet_side_data_get(p->coded_side_data, p->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    require(!rot, "display transform");
    require(p->color_trc != AVCOL_TRC_SMPTE2084 && p->color_trc != AVCOL_TRC_ARIB_STD_B67,
            "HDR not handled");
    prim = p->color_primaries;
    trc = p->color_trc;
    space = p->color_space;
    if (audio >= 0) {
      s = c->streams[audio];
      p = s->codecpar;
      require(p->codec_id == AV_CODEC_ID_AAC && s->start_time == 0 && s->duration > 0,
              "expected AAC starting at zero");
      rate = p->sample_rate;
      channels = p->ch_layout.nb_channels;
      require((channels == 1 || channels == 2) && rate >= 8000 && rate <= 65535,
              "unsupported audio configuration");
      int64_t n = av_rescale_q(s->duration, s->time_base, {1, int(rate)});
      require(n > 0 && n < UINT32_MAX && double(n) * fpsN / rate < UINT32_MAX, "audio duration");
      samples = n;
      // AAC edit lists can declare a longer duration than the final packet.
      // Use the coded endpoint if it is known, within one second of the duration.
      int64_t idx = avformat_index_get_entries_count(s);
      auto *last = idx > 0 ? avformat_index_get_entry(s, idx - 1) : nullptr;
      int64_t finalPTS = last ? last->timestamp : 0;
      if (finalPTS > 0 && av_seek_frame(c, audio, finalPTS, AVSEEK_FLAG_BACKWARD) >= 0) {
        AVPacket *pkt = av_packet_alloc();
        require(pkt, "alloc");
        for (int j = 0; j < 256 && av_read_frame(c, pkt) >= 0; j++) {
          if (pkt->stream_index == audio && pkt->pts == finalPTS && pkt->duration > 0) {
            int64_t end = av_rescale_q(pkt->pts + pkt->duration, s->time_base, {1, int(rate)});
            if (end > 0 && end <= n && n - end < rate)
              samples = end;
            break;
          }
          av_packet_unref(pkt);
        }
        av_packet_free(&pkt);
      }
    }
    build();
  }
};
// One CUDA context per reader, created lazily. Software-only machines never
// need a CUDA toolkit or a linked NVIDIA library. Keep hardware surfaces out
// of the shared frame cache and limit concurrent decoder allocations.
struct NvDevice {
  AVBufferRef *device = nullptr;
  NvDevice() {
    if (av_hwdevice_ctx_create(&device, AV_HWDEVICE_TYPE_CUDA, nullptr, nullptr, 0) < 0)
      device = nullptr;
  }
  ~NvDevice() { av_buffer_unref(&device); }
};
static AVBufferRef *nvDevice(const Description &m) {
  if (m.fmt != AV_PIX_FMT_YUV420P &&
      !(m.codec == AV_CODEC_ID_HEVC && m.fmt == AV_PIX_FMT_YUV420P10LE))
    return nullptr;
  static const bool disabled = [] {
    const char *flag = getenv("DAKOTA_RESOLVE_CPU");
    return (flag && !strcmp(flag, "1")) || access("/dev/nvidiactl", R_OK | W_OK) != 0;
  }();
  if (disabled)
    return nullptr;
  static NvDevice nv;
  return nv.device;
}
struct NvLease {
  static inline std::atomic<unsigned> used{0};
  unsigned units = 0;
  bool acquire(unsigned width, unsigned height, bool ten) {
    // Reserve units of two megapixels. A 4K Main10 stream costs eight.
    unsigned cost = ((width * height + 2097151) >> 21) * (ten ? 2 : 1);
    unsigned count = used.load();
    do {
      if (count + cost > 12)
        return false;
    } while (!used.compare_exchange_weak(count, count + cost));
    units = cost;
    return true;
  }
  ~NvLease() { used.fetch_sub(units); }
};
struct Decoder {
  Input input;
  NvLease lease;
  AVCodecContext *ctx = nullptr;
  AVFrame *frame = nullptr;
  AVFrame *gpu = nullptr;
  AVPacket *packet = nullptr;
  AVStream *stream = nullptr;
  bool draining = false;
  int64_t pos = -1;
  explicit Decoder(int fd, int index, AVBufferRef *device = nullptr, const Description *m = nullptr)
      : input(fd) {
    auto *c = input.ctx;
    require(index >= 0 && unsigned(index) < c->nb_streams, "invalid stream");
    stream = c->streams[index];
    const AVCodec *dec = avcodec_find_decoder(stream->codecpar->codec_id);
    require(dec, "decoder unavailable");
    try {
      ctx = avcodec_alloc_context3(dec);
      packet = av_packet_alloc();
      frame = av_frame_alloc();
      require(ctx && packet && frame, "allocation");
      check(avcodec_parameters_to_context(ctx, stream->codecpar), "initialize");
      ctx->thread_count = 4;
      if (device && m && lease.acquire(m->w, m->h, m->fmt == AV_PIX_FMT_YUV420P10LE)) {
        gpu = av_frame_alloc();
        ctx->hw_device_ctx = av_buffer_ref(device);
        require(gpu && ctx->hw_device_ctx, "NVDEC allocation");
        ctx->thread_count = 1;
        ctx->get_format = [](AVCodecContext *, const AVPixelFormat *formats) {
          for (; *formats != AV_PIX_FMT_NONE; ++formats)
            if (*formats == AV_PIX_FMT_CUDA)
              return *formats;
          return AV_PIX_FMT_NONE;
        };
      }
      ctx->pkt_timebase = stream->time_base;
      check(avcodec_open2(ctx, dec, nullptr), "open decoder");
    } catch (...) {
      release();
      throw;
    }
  }
  void release() {
    av_frame_free(&gpu);
    avcodec_free_context(&ctx);
    av_packet_free(&packet);
    av_frame_free(&frame);
  }
  ~Decoder() { release(); }
  void seek(int64_t requested, AVRational unit) {
    int64_t stamp = av_rescale_q_rnd(requested, unit, stream->time_base, AV_ROUND_DOWN);
    check(av_seek_frame(input.ctx, stream->index, stamp, AVSEEK_FLAG_BACKWARD), "seek");
    avcodec_flush_buffers(ctx);
    draining = false;
    pos = -1;
  }
  bool next() {
    while (true) {
      int rc = avcodec_receive_frame(ctx, gpu ? gpu : frame);
      if (rc == 0) {
        if (gpu) {
          require(gpu->format == AV_PIX_FMT_CUDA && gpu->hw_frames_ctx &&
                      !(gpu->flags & AV_FRAME_FLAG_CORRUPT) && !gpu->decode_error_flags,
                  "invalid NVDEC frame");
          av_frame_unref(frame);
          // FFmpeg 9 can allocate CUDA-pinned transfer buffers by default.
          // The LRU outlives decoder sessions, so supply ordinary host RAM.
          auto *hw = reinterpret_cast<AVHWFramesContext *>(gpu->hw_frames_ctx->data);
          frame->format = hw->sw_format;
          frame->width = hw->width;
          frame->height = hw->height;
          check(av_frame_get_buffer(frame, 32), "allocate NVDEC host buffer");
          check(av_hwframe_transfer_data(frame, gpu, 0), "download NVDEC frame");
          frame->width = gpu->width;
          frame->height = gpu->height;
          frame->best_effort_timestamp = gpu->best_effort_timestamp;
          av_frame_unref(gpu);
        }
        return true;
      }
      if (rc == AVERROR_EOF)
        return false;
      if (rc != AVERROR(EAGAIN))
        check(rc, "decode");
      if (draining)
        return false;
      while (true) {
        av_packet_unref(packet);
        rc = av_read_frame(input.ctx, packet);
        if (rc == AVERROR_EOF) {
          draining = true;
          check(avcodec_send_packet(ctx, nullptr), "drain");
          break;
        }
        check(rc, "read");
        if (packet->stream_index == stream->index) {
          check(avcodec_send_packet(ctx, packet), "submit packet");
          break;
        }
      }
    }
  }
  int64_t number(AVRational unit) {
    require(frame->best_effort_timestamp != AV_NOPTS_VALUE, "missing timestamps");
    return av_rescale_q(frame->best_effort_timestamp, stream->time_base, unit);
  }
};
static bool compatibleFrame(const Description &m, const AVFrame *f) {
  return unsigned(f->width) == m.w && unsigned(f->height) == m.h &&
         (f->format == m.fmt || (m.fmt == AV_PIX_FMT_YUV420P && f->format == AV_PIX_FMT_NV12) ||
          (m.fmt == AV_PIX_FMT_YUV420P10LE && f->format == AV_PIX_FMT_P010LE));
}
static void packVideo(const Description &m, const AVFrame *f, Bytes &dest) {
  require(compatibleFrame(m, f), "format changed");
  // Duplicate each 4:2:0 chroma row into 4:2:2, preserving the original codes.
  // 8-bit samples become 10-bit by exact left shift. All v210 lines are padded.
  const bool ten = m.fmt == AV_PIX_FMT_YUV420P10LE || m.fmt == AV_PIX_FMT_YUV422P10LE;
  const bool sub = m.fmt == AV_PIX_FMT_YUV420P10LE || m.fmt == AV_PIX_FMT_YUV420P;
  const bool interleaved = f->format == AV_PIX_FMT_NV12 || f->format == AV_PIX_FMT_P010LE;
  dest.resize(m.frameSize);
  for (unsigned y = 0; y < m.h; y++) {
    const auto *l = f->data[0] + y * f->linesize[0];
    const auto *u = f->data[1] + (y >> sub) * f->linesize[1];
    const auto *v = interleaved ? u + (ten ? 2 : 1) : f->data[2] + (y >> sub) * f->linesize[2];
    uint32_t *d = reinterpret_cast<uint32_t *>(dest.data() + size_t(y) * (m.frameSize / m.h));
    auto code = [&](const uint8_t *base, unsigned i) {
      return ten ? uint32_t(reinterpret_cast<const uint16_t *>(base)[i]) >> (interleaved ? 6 : 0)
                 : uint32_t(base[i]) << 2;
    };
    for (unsigned x = 0; x < m.w; x += 6) {
      auto Y = [&](unsigned k) { return x + k < m.w ? code(l, x + k) : 0; };
      auto C = [&](const uint8_t *p, unsigned k) {
        return x + 2 * k < m.w ? code(p, (x / 2 + k) << interleaved) : 0;
      };
      *d++ = C(u, 0) | (Y(0) << 10) | (C(v, 0) << 20);
      *d++ = Y(1) | (C(u, 1) << 10) | (Y(2) << 20);
      *d++ = C(v, 1) | (Y(3) << 10) | (C(u, 2) << 20);
      *d++ = Y(4) | (C(v, 2) << 10) | (Y(5) << 20);
    }
  }
}
// Share a byte-limited LRU across clips. A jump into a long GOP has already
// decoded its predecessors. Keep their native 4:2:0 frames for reverse scrubs.
struct FramePool {
  using Frame = std::shared_ptr<AVFrame>;
  using Key = std::pair<uint64_t, int64_t>;
  struct Cell {
    Frame f;
    size_t bytes;
    std::list<Key>::iterator age;
  };
  std::map<Key, Cell> table;
  std::list<Key> queue;
  std::mutex lock;
  size_t used = 0;
  static constexpr size_t maxBytes = 640ul << 20;
  Frame get(Key k) {
    std::lock_guard l(lock);
    auto it = table.find(k);
    if (it == table.end())
      return {};
    queue.splice(queue.begin(), queue, it->second.age);
    return it->second.f;
  }
  void keep(Key k, const AVFrame *f) {
    size_t bytes = 0;
    for (auto *buf : f->buf)
      if (buf)
        bytes += buf->size;
    if (!bytes || bytes > maxBytes / 4)
      return;
    std::lock_guard l(lock);
    if (table.contains(k))
      return;
    Frame clone(av_frame_clone(f), [](AVFrame *p) { av_frame_free(&p); });
    if (!clone)
      return;
    while (used + bytes > maxBytes && !queue.empty()) {
      auto it = table.find(queue.back());
      used -= it->second.bytes;
      table.erase(it);
      queue.pop_back();
    }
    queue.push_front(k);
    used += bytes;
    table.emplace(k, Cell{clone, bytes, queue.begin()});
  }
};
static FramePool pool;
struct Session {
  Source &source;
  const Description &m;
  std::mutex videoLock, audioLock, laneLock;
  std::unique_ptr<Session> extra[2];
  int64_t region(int64_t n) const {
    return std::upper_bound(m.keys.begin(), m.keys.end(), n) - m.keys.begin();
  }
  Session &lane(int64_t n) {
    if (!source.cpuOnly && nvDevice(m))
      return *this;
    auto index = region(n) % 3;
    if (!index || m.frameSize > (16U << 20))
      return *this;
    std::lock_guard lock(laneLock);
    auto &ls = extra[index - 1];
    if (!ls)
      ls = std::make_unique<Session>(source, m);
    return *ls;
  }
  std::unique_ptr<Decoder> vd, ad;
  std::list<std::pair<int64_t, Bytes>> recent;
  Bytes pcm, shortAudio;
  Session(Source &s, const Description &desc) : source(s), m(desc) {}
  const AVFrame *decode(int64_t n, AVBufferRef *device, bool retrySeek = true) {
    if (!vd)
      vd = std::make_unique<Decoder>(source.fd, m.video, device, &m);
    auto &d = *vd;
    AVRational tb{int(m.fpsD), int(m.fpsN)};
    const bool seeking = n <= d.pos || (n - d.pos > 32 && (m.keys.empty() || region(n) != region(d.pos)));
    if (seeking)
      d.seek(std::max<int64_t>(0, n - std::max(4, d.ctx->has_b_frames + 1)), tb);
    int tries = 0;
    while (d.next()) {
      d.pos = d.number(tb);
      // A flushed decoder can still return a delayed B-frame from before
      // the seek. Retry with a clean decoder once, before caching anything.
      if (d.pos > n && seeking && retrySeek) {
        vd.reset();
        return decode(n, device, false);
      }
      require(compatibleFrame(m, d.frame), "unexpected decoded format");
      require(d.pos <= n && ++tries <= 5000, "non-uniform timestamps or excessively long GOP");
      pool.keep({source.id, d.pos}, d.frame);
      if (d.pos == n) {
        if (tracing && !reported) {
          fprintf(stderr, "Resolve decode %s %s %ux%u\n", avcodec_get_name(m.codec),
                  d.gpu ? "NVDEC" : "CPU", m.w, m.h);
          reported = true;
        }
        return d.frame;
      }
    }
    throw std::runtime_error("unexpected end of video");
  }
  bool reported = false;
  const Bytes &video(int64_t n) {
    for (auto i = recent.begin(); i != recent.end(); ++i)
      if (i->first == n) {
        recent.splice(recent.begin(), recent, i);
        return recent.front().second;
      }
    auto cached = pool.get({source.id, n});
    const AVFrame *decoded = cached.get();
    if (!decoded) {
      auto *device = source.cpuOnly ? nullptr : nvDevice(m);
      try {
        decoded = decode(n, device);
      } catch (const std::exception &err) {
        if (!device || (vd && !vd->gpu))
          throw;
        // Reopen the same inode and retry this exact frame in software.
        // Subsequent seeks on the clip must not retry a broken device.
        fprintf(stderr, "Resolve NVDEC failed (%s), switching clip to CPU\n", err.what());
        source.cpuOnly = true;
        vd.reset();
        reported = false;
        decoded = decode(n, nullptr);
      }
    }
    size_t limit = std::clamp<size_t>((12ULL << 20) / m.frameSize, 1, 8);
    Bytes v;
    if (recent.size() >= limit) {
      v.swap(recent.back().second);
      recent.pop_back();
    }
    packVideo(m, decoded, v);
    recent.emplace_front(n, std::move(v));
    return recent.front().second;
  }
  void audio(char *dest, uint64_t off, size_t amount) {
    std::lock_guard lock(audioLock);
    if (m.samples * uint64_t(m.sampleSize()) <= (16ULL << 20)) {
      if (shortAudio.empty()) {
        Bytes out(size_t(m.samples) * m.sampleSize());
        readPcm(reinterpret_cast<char *>(out.data()), 0, out.size());
        shortAudio.swap(out);
        ad.reset();
        pcm.clear();
      }
      require(off + amount <= shortAudio.size(), "audio read beyond end");
      memcpy(dest, shortAudio.data() + off, amount);
      return;
    }
    readPcm(dest, off, amount);
  }
  void readPcm(char *dest, uint64_t off, size_t amount) {
    if (!ad)
      ad = std::make_unique<Decoder>(source.fd, m.audio);
    const int stride = m.sampleSize();
    AVRational tb{1, int(m.rate)};
    int64_t target = off / stride;
    if ((ad->pos >= 0 && target < ad->pos) || target > ad->pos + int64_t(2 * m.rate)) {
      if (target <= int64_t(m.rate))
        ad = std::make_unique<Decoder>(source.fd, m.audio);
      else
        ad->seek(target - m.rate, tb);
      pcm.clear();
    }
    auto &decoder = *ad;
    while (amount) {
      if (decoder.pos < 0 || int64_t(off) >= decoder.pos * stride + int64_t(pcm.size())) {
        require(decoder.next(), "unexpected end of audio");
        auto *f = decoder.frame;
        decoder.pos = decoder.number(tb);
        require(decoder.pos >= 0 && f->format == AV_SAMPLE_FMT_FLTP &&
                    unsigned(f->sample_rate) == m.rate &&
                    unsigned(f->ch_layout.nb_channels) == m.channels,
                "unexpected audio format");
        pcm.resize(size_t(f->nb_samples) * stride);
        auto *p = pcm.data();
        for (int i = 0; i < f->nb_samples; i++)
          for (unsigned ch = 0; ch < m.channels; ch++) {
            float x = reinterpret_cast<float *>(f->extended_data[ch])[i];
            // Match FFmpeg's signed 32-bit conversion and top-24-bit packing.
            long sample = lrintf(std::clamp(x, -1.f, 1.f) * 2147483648.f);
            int val = int(std::clamp(sample, -2147483648L, 2147483647L) >> 8);
            *p++ = val >> 16;
            *p++ = val >> 8;
            *p++ = val;
          }
        continue;
      }
      require(int64_t(off) >= decoder.pos * stride, "audio timestamp gap");
      size_t start = off - decoder.pos * stride;
      auto n = std::min(amount, pcm.size() - start);
      memcpy(dest, pcm.data() + start, n);
      dest += n;
      amount -= n;
      off += n;
    }
  }
  int read(char *out, size_t n, uint64_t off) {
    if (off >= m.size)
      return 0;
    const size_t total = std::min<uint64_t>(n, m.size - off);
    n = total;
    if (off < m.videoStart) {
      size_t k = std::min<uint64_t>(n, m.videoStart - off);
      memcpy(out, m.head.data() + off, k);
      n -= k;
      off += k;
      out += k;
    }
    if (n && off < m.audioStart) {
      while (n && off < m.audioStart) {
        uint64_t skip = off - m.videoStart;
        auto frame = skip / m.frameSize;
        auto &target = lane(frame);
        std::lock_guard lock(target.videoLock);
        auto &data = target.video(frame);
        size_t start = skip % m.frameSize, k = std::min(n, data.size() - start);
        memcpy(out, data.data() + start, k);
        n -= k;
        off += k;
        out += k;
      }
    }
    if (n)
      audio(out, off - m.audioStart, n);
    return total;
  }
};
