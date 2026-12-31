// Compare the live reader's packed output byte for byte, including seeks.
// The two source descriptors have distinct cache keys and decoder state.
#include "decoder.hpp"
#include <iostream>
int main(int argc, char **argv) {
  if (argc != 3)
    return 2;
  try {
    tracing = true;
    Source actual(argv[1]), reference(argv[1]);
    reference.cpuOnly = true;
    Description m(actual.fd);
    require(m.frames >= 2, "need at least two frames");
    Session candidate(actual, m), cpu(reference, m);
    Bytes a(m.frameSize), b(m.frameSize);
    auto compare = [&](unsigned i) {
      uint64_t offset = m.videoStart + uint64_t(i) * m.frameSize;
      require(candidate.read(reinterpret_cast<char *>(a.data()), a.size(), offset) == int(a.size()),
              "short read");
      require(cpu.read(reinterpret_cast<char *>(b.data()), b.size(), offset) == int(b.size()),
              "short reference");
      if (a != b)
        throw std::runtime_error("frame mismatch at " + std::to_string(i));
    };
    // Keep the decoder open but evict decoded and packed frames so even a
    // tiny clip exercises backwards seeks with pending reordered frames.
    for (unsigned i : {m.frames - 1, 0U, m.frames / 2, m.frames / 4, m.frames - 2, 0U}) {
      pool.table.clear();
      pool.queue.clear();
      pool.used = 0;
      candidate.lane(i).recent.clear();
      cpu.lane(i).recent.clear();
      compare(i);
    }
    for (unsigned i = 0; i < m.frames; i++)
      compare(i);
    auto &d = candidate.lane(0).vd;
    const bool nv = d && d->gpu && !actual.cpuOnly;
    if (std::string(argv[2]) == "nvdec")
      require(nv, "NVDEC did not run");
    else if (std::string(argv[2]) == "cpu")
      require(!nv, "unexpected NVDEC");
    else if (std::string(argv[2]) == "retry")
      require(actual.cpuOnly && !nv, "failed hardware decode was not retried");
    else
      require(std::string(argv[2]) == "auto", "unknown test mode");
    std::cout << avcodec_get_name(m.codec) << " " << m.frames << " frames + seeks match via "
              << (nv ? "NVDEC" : "CPU") << "\n";
  } catch (const std::exception &ex) {
    std::cerr << ex.what() << "\n";
    return 1;
  }
}
