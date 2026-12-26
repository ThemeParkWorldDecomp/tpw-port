// host_sound_mpeg_threads.cpp: two MPEG decoders (CMpegBase) at work on two threads at once, as in the game: a new sound's first
// pull runs on the game's thread while SDL's audio thread decodes the sounds already playing. The original keeps the work
// areas of layer I, layer II and dct64 at file level, which was right on the Mac (one decode at a time); shared by two threads
// they give wrong samples, or an allocation code from the other stream that leads to a step without a group table and a read
// through its null pointer (a crash report from a Linux player). The port's fix (mpegscratch) gives each decode its own.
//
// The streams are made up here (valid frame headers over random bits: every bit pattern is some allocation, scale factor and
// sample). Each is decoded alone first; then every pair of streams is decoded on two threads at once, many times, and each
// result must be the one decoded alone, sample for sample. After that, a table entry with a step that has no group table (0,
// and one no table has) is given to II_step_two and II_step_twoMMX: that band is silent, its bits are taken, and the band
// after it is right. The decoder's functions are the real ones (tests/host_sound_mpeg_threads_keep.cmake). Run by ctest
// ("sound_mpeg_threads") in a build with the port's fixes; a build without them makes the program, which fails. Exits nonzero
// on a failure.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#include "TbMpegBase.h"

namespace {

constexpr int kFrames = 12;       // of a stream
constexpr int kRounds = 150;      // of a pair of streams
constexpr int kTail = 8192;       // zero bytes after the last frame: random allocations may ask for more bits than a frame has
constexpr uint8_t kGuard = 0xa5;

struct Stream {
    const char* name;
    uint32_t header;
    std::vector<uint8_t> bytes;
    int size = 0;                 // without the tail
    std::vector<uint8_t> alone;   // the samples it gives when nothing else decodes
};

uint32_t gRandom = 0;

uint8_t RandomByte() {
    gRandom = gRandom * 1664525u + 1013904223u;
    return static_cast<uint8_t>(gRandom >> 24);
}

// The words of MPEG-2 (22050 Hz) and MPEG-1 (44100 Hz) frame headers, no CRC.
constexpr uint32_t Header(bool mpeg1, int layer, uint32_t bitRateIndex, bool mono) {
    return 0xfff10000u | (mpeg1 ? 0x80000u : 0u) | (static_cast<uint32_t>(4 - layer) << 17) | (bitRateIndex << 12) | (mono ? 0xc0u : 0u);
}

// The stream's bytes from its header word: kFrames frames of the size the decoder itself works out.
void Build(Stream& stream) {
    CMpegBase decoder;
    if (decoder.ProcessHeader(stream.header) != 0) return;
    const int frame = decoder.mFrameSize + 4;
    stream.size = frame * kFrames;
    stream.bytes.assign(static_cast<std::size_t>(stream.size + kTail), 0);
    for (int at = 0; at < stream.size; ++at) stream.bytes[at] = RandomByte();
    for (int at = 0; at < stream.size; at += frame)
        for (int byte = 0; byte < 4; ++byte) stream.bytes[at + byte] = static_cast<uint8_t>(stream.header >> (24 - 8 * byte));
}

int DecodedBytes(const Stream& stream) {
    CMpegBase decoder;
    decoder.ProcessHeader(stream.header);
    decoder.OpenLayer();
    return decoder.mFrameBytes * kFrames;
}

// Decodes the whole stream into out, in the 0x1200 byte pulls of the game's streams; false when it ends early.
bool DecodeAll(CMpegBase& decoder, const Stream& stream, std::vector<uint8_t>& out) {
    std::memset(out.data(), kGuard, out.size());
    if (decoder.Open(const_cast<uint8_t*>(stream.bytes.data()), stream.size) != 0) return false;
    int done = 0;
    const int all = static_cast<int>(out.size());
    while (done < all) {
        const int want = all - done < 0x1200 ? all - done : 0x1200;
        if (decoder.Read(out.data() + done, want) != want) return false;
        done += want;
    }
    decoder.Close();
    return true;
}

uint64_t Hash(const std::vector<uint8_t>& bytes) {
    uint64_t hash = 0xcbf29ce484222325ull;
    for (uint8_t byte : bytes) hash = (hash ^ byte) * 0x100000001b3ull;
    return hash;
}

// How many of the 2 x kRounds decodes gave other samples than the stream decoded alone.
int Together(const Stream& first, const Stream& second) {
    std::atomic<int> ready{0};
    std::atomic<int> wrong{0};
    auto run = [&](const Stream& stream) {
        auto decoder = std::make_unique<CMpegBase>();
        std::vector<uint8_t> out(stream.alone.size());
        for (int round = 0; round < kRounds; ++round) {
            ready.fetch_add(1);
            while (ready.load() < 2 * (round + 1)) std::this_thread::yield();   // both start each round together
            if (!DecodeAll(*decoder, stream, out) || out != stream.alone) wrong.fetch_add(1);
        }
    };
    std::thread audio([&] { run(second); });
    run(first);
    audio.join();
    return wrong.load();
}

int gFailures = 0;

void Expect(bool right, const char* what) {
    std::printf("%-66s %s\n", what, right ? "right" : "WRONG");
    std::fflush(stdout);
    if (!right) ++gFailures;
}

// Two bands of two channels: band 0's channel 0 is coded with the bad entry, channel 1 not at all; band 1 is coded with a good
// entry (4 bits, step -7) in both. The bits: 5 for the bad group, then 2 x 3 samples of 4.
void BadStep(int16_t step) {
    const al_table table[8] = {{2, 0}, {5, step}, {5, step}, {5, step}, {2, 0}, {4, -7}, {4, -7}, {4, -7}};
    const uint8_t bits[16] = {0xff, 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde};
    char balloc[4] = {1, 0, 1, 1};
    char scale[9] = {3, 3, 3, 6, 6, 6, 9, 9, 9};
    CMpegBase decoder;
    decoder.mData = bits;
    decoder.mChannels = 2;
    decoder.mSbLimit = 2;
    char what[80];

    auto sample = [&](int at) {   // the at-th 4 bit sample after the group's 5 bits
        const int bit = 5 + 4 * at;
        const uint32_t word = (static_cast<uint32_t>(bits[bit / 8]) << 8) | bits[bit / 8 + 1];
        return static_cast<int32_t>((word >> (12 - bit % 8)) & 0xf) - 7;
    };

    float fraction[3][2][32];
    for (auto& granule : fraction)
        for (auto& channel : granule)
            for (float& value : channel) value = 1.0f;
    decoder.mBitPos = 0;
    decoder.II_step_two(balloc, fraction, scale, 0, table);
    bool silent = true;
    bool after = true;
    for (int granule = 0; granule < 3; ++granule) {
        if (fraction[granule][0][0] != 0.0f || fraction[granule][1][0] != 0.0f) silent = false;
        if (fraction[granule][0][1] != MpegMultiplier(4, 6) * static_cast<float>(sample(granule))) after = false;
        if (fraction[granule][1][1] != MpegMultiplier(4, 9) * static_cast<float>(sample(3 + granule))) after = false;
    }
    std::snprintf(what, sizeof(what), "II_step_two, step %d: the band is silent", step);
    Expect(silent, what);
    std::snprintf(what, sizeof(what), "II_step_two, step %d: its bits are taken, the next band is right", step);
    Expect(after && decoder.mBitPos == 5 + 6 * 4, what);

    int32_t multipliers[27 * 64];
    for (int row = 0; row < 27; ++row)
        for (int at = 0; at < 64; ++at) multipliers[row * 64 + at] = row == 0 ? 0 : (row * 64 + at) << 12;
    int16_t shorts[3][2][32];
    for (auto& granule : shorts)
        for (auto& channel : granule)
            for (int16_t& value : channel) value = 1;
    decoder.mBitPos = 0;
    decoder.II_step_twoMMX(multipliers, balloc, shorts, scale, table);
    silent = after = true;
    for (int granule = 0; granule < 3; ++granule) {
        if (shorts[granule][0][0] != 0 || shorts[granule][1][0] != 0) silent = false;
        if (shorts[granule][0][1] != static_cast<int16_t>((4 * 64 + 6) * sample(granule))) after = false;
        if (shorts[granule][1][1] != static_cast<int16_t>((4 * 64 + 9) * sample(3 + granule))) after = false;
    }
    std::snprintf(what, sizeof(what), "II_step_twoMMX, step %d: the band is silent", step);
    Expect(silent, what);
    std::snprintf(what, sizeof(what), "II_step_twoMMX, step %d: its bits are taken, the next band is right", step);
    Expect(after && decoder.mBitPos == 5 + 6 * 4, what);
}

}  // namespace

int main() {
    Stream streams[] = {
        {"layer II stereo", Header(false, 2, 14, false), {}, 0, {}},
        {"layer II mono", Header(false, 2, 8, true), {}, 0, {}},
        {"layer II stereo 44100", Header(true, 2, 10, false), {}, 0, {}},
        {"layer I stereo", Header(false, 1, 14, false), {}, 0, {}},
        {"layer I mono", Header(false, 1, 8, true), {}, 0, {}},
    };
    constexpr int kStreams = sizeof(streams) / sizeof(streams[0]);
    for (Stream& stream : streams) {
        gRandom = stream.header;
        Build(stream);
        stream.alone.resize(static_cast<std::size_t>(DecodedBytes(stream)));
        auto decoder = std::make_unique<CMpegBase>();
        const bool whole = DecodeAll(*decoder, stream, stream.alone);
        std::vector<uint8_t> again(stream.alone.size());
        char what[80];
        std::snprintf(what, sizeof(what), "%s alone, %zu bytes, %016llx", stream.name, stream.alone.size(),
                      static_cast<unsigned long long>(Hash(stream.alone)));
        Expect(whole && !again.empty() && DecodeAll(*decoder, stream, again) && again == stream.alone, what);
    }
    for (int first = 0; first < kStreams; ++first) {
        for (int second = first; second < kStreams; ++second) {
            const int wrong = Together(streams[first], streams[second]);
            char what[80];
            std::snprintf(what, sizeof(what), "%s + %s: %d of %d wrong", streams[first].name, streams[second].name, wrong, 2 * kRounds);
            Expect(wrong == 0, what);
        }
    }
    BadStep(0);
    BadStep(7);
    if (gFailures != 0) {
        std::fprintf(stderr, "FAILED: %d checks\n", gFailures);
        return 1;
    }
    std::printf("sound mpeg threads: OK\n");
    return 0;
}
