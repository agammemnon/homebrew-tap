// Build the index for a seekable uncompressed QuickTime view. No media is written.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
using Bytes = std::vector<uint8_t>;
static void require(bool ok, const char *why) {
  if (!ok)
    throw std::runtime_error(why);
}
struct Box : Bytes {
  void u8(uint8_t x) { push_back(x); }
  void u16(uint16_t x) {
    u8(x >> 8);
    u8(x);
  }
  void u32(uint32_t x) {
    u16(x >> 16);
    u16(x);
  }
  void u64(uint64_t x) {
    u32(x >> 32);
    u32(x);
  }
  void zero(int n) { resize(size() + n); }
  void tag(const char *s) { insert(end(), s, s + 4); }
  template <class F> void box(const char *s, F run) {
    size_t p = size();
    u32(0);
    tag(s);
    run();
    uint32_t len = size() - p;
    for (int i = 0; i < 4; i++)
      (*this)[p + i] = len >> (24 - 8 * i);
  }
  void matrix() {
    u32(0x10000);
    zero(12);
    u32(0x10000);
    zero(12);
    u32(0x40000000);
  }
};
struct Movie {
  uint32_t w = 0, h = 0, fpsN = 0, fpsD = 0, frames = 0, rate = 0, channels = 0, samples = 0;
  uint16_t prim = 1, trc = 1, space = 1;
  uint32_t frameSize = 0;
  uint64_t videoStart = 0, audioStart = 0, size = 0;
  Box head;
  uint32_t sampleSize() const { return 3 * channels; }
  void build() {
    frameSize = ((w + 47) / 48) * 128 * h;
    uint64_t vBytes = uint64_t(frames) * frameSize, aBytes = uint64_t(samples) * sampleSize();
    uint32_t movieScale = fpsN;
    uint32_t vd = fpsD * frames,
             ad = rate ? uint32_t((uint64_t(samples) * movieScale + rate - 1) / rate) : 0;
    auto &b = head;
    auto track = [&](bool video) {
      uint32_t count = video ? frames : samples;
      uint32_t unit = video ? fpsD : 1;
      b.box("trak", [&] {
        b.box("tkhd", [&] {
          b.u32(3);
          b.zero(8);
          b.u32(video ? 1 : 2);
          b.u32(0);
          b.u32(video ? vd : ad);
          b.zero(12);
          b.u16(video ? 0 : 256);
          b.u16(0);
          b.matrix();
          b.u32(video ? w << 16 : 0);
          b.u32(video ? h << 16 : 0);
        });
        b.box("mdia", [&] {
          b.box("mdhd", [&] {
            b.zero(12);
            b.u32(video ? fpsN : rate);
            b.u32(count * unit);
            b.u16(0);
            b.u16(0);
          });
          auto handler = [&](const char *cls, const char *subtype) {
            b.box("hdlr", [&] {
              b.u32(0);
              b.tag(cls);
              b.tag(subtype);
              b.zero(13);
            });
          };
          handler("mhlr", video ? "vide" : "soun");
          b.box("minf", [&] {
            if (video)
              b.box("vmhd", [&] {
                b.u32(1);
                b.zero(8);
              });
            else
              b.box("smhd", [&] { b.zero(8); });
            handler("dhlr", "alis");
            b.box("dinf", [&] {
              b.box("dref", [&] {
                b.u32(0);
                b.u32(1);
                b.box("alis", [&] { b.u32(1); });
              });
            });
            b.box("stbl", [&] {
              b.box("stsd", [&] {
                b.u32(0);
                b.u32(1);
                if (video)
                  b.box("v210", [&] {
                    b.zero(6);
                    b.u16(1);
                    b.u32(0);
                    b.tag("appl");
                    b.u32(0);
                    b.u32(1023);
                    b.u16(w);
                    b.u16(h);
                    b.u32(72 << 16);
                    b.u32(72 << 16);
                    b.u32(0);
                    b.u16(1);
                    b.u8(4);
                    b.tag("v210");
                    b.zero(27);
                    b.u16(24);
                    b.u16(65535);
                    b.box("colr", [&] {
                      b.tag("nclc");
                      b.u16(prim);
                      b.u16(trc);
                      b.u16(space);
                    });
                    b.box("fiel", [&] {
                      b.u8(1);
                      b.u8(0);
                    });
                  });
                else
                  b.box("in24", [&] {
                    b.zero(6);
                    b.u16(1);
                    b.u16(1);
                    b.u16(0);
                    b.u32(0);
                    b.u16(channels);
                    b.u16(16);
                    b.u16(0);
                    b.u16(0);
                    b.u32(rate << 16);
                    b.u32(1);
                    b.u32(3);
                    b.u32(sampleSize());
                    b.u32(3);
                    b.box("wave", [&] {
                      b.box("frma", [&] { b.tag("in24"); });
                      b.box("enda", [&] { b.u16(0); });
                      b.u32(8);
                      b.u32(0);
                    });
                  });
              });
              b.box("stts", [&] {
                b.u32(0);
                b.u32(1);
                b.u32(count);
                b.u32(unit);
              });
              b.box("stsc", [&] {
                b.u32(0);
                b.u32(1);
                b.u32(1);
                b.u32(count);
                b.u32(1);
              });
              b.box("stsz", [&] {
                b.u32(0);
                b.u32(video ? frameSize : sampleSize());
                b.u32(count);
              });
              b.box("co64", [&] {
                b.u32(0);
                b.u32(1);
                b.u64(video ? videoStart : audioStart);
              });
            });
          });
        });
      });
    };
    for (int pass = 0; pass < 2; pass++) {
      b.clear();
      b.box("ftyp", [&] {
        b.tag("qt  ");
        b.u32(0x200);
        b.tag("qt  ");
      });
      b.box("moov", [&] {
        b.box("mvhd", [&] {
          b.zero(12);
          b.u32(movieScale);
          b.u32(std::max(vd, ad));
          b.u32(65536);
          b.u16(256);
          b.zero(10);
          b.matrix();
          b.zero(24);
          b.u32(3);
        });
        track(true);
        if (rate)
          track(false);
      });
      b.u32(1);
      b.tag("mdat");
      b.u64(16 + vBytes + aBytes);
      videoStart = b.size();
      audioStart = videoStart + vBytes;
      size = audioStart + aBytes;
    }
  }
};
