// host_file_handles_threads.cpp: the game's file calls from two threads (platform/file_handles.cpp). The game thread opens and
// closes files while SDL's audio thread, or the device's watcher thread, pulls sound data out of a bank's file that stays open:
// an MPEG sample by the file's reference number (tpw::ReadFileReference, which walks every open handle), a WAV sample by its
// handle (SetFilePointer and ReadFile, which look the handle up). The set of open handles had no lock, so a walk or a lookup
// could meet a change of it half done: a file not found, a read of freed memory, a walk without end. A handle is also kept now
// until a call that is using it has returned, so a file closed during a read is closed after it.
//
// The file calls are the real ones, from that file; the paths, the temp folder and the count of bytes read are the test's. Two
// parts: (1) a "game" thread opens and closes batches of files while a "sound" thread reads two files that stay open, and
// every read must return the whole of the asked piece with the right bytes; (2) the game thread closes the very file the sound
// thread is reading, and every read must return either the right bytes or "no such file". Run by ctest
// ("file_handles_threads"). Exits nonzero on a failure.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "handoff.h"
#include "platform.h"
#include "platform/macdoze.h"
#include "platform/macdoze_system.h"

namespace fs = std::filesystem;
using NS_MacDoze::InternalHandle;

namespace {
fs::path gFolder;                      // the test's own, in the system's temp folder
std::atomic<uint64_t> gCounted{0};     // bytes given to CountStartupRead
}  // namespace

// What platform/file_handles.cpp takes from the rest of the platform layer.
namespace tpw {
fs::path FindHostPath(const std::string& name) {
    const fs::path path = gFolder / name;
    std::error_code ec;
    return fs::exists(path, ec) ? path : fs::path();
}
fs::path HostPathForWriting(const std::string& name) { return gFolder / name; }
void CountStartupRead(uint64_t bytes) { gCounted += bytes; }
}  // namespace tpw

namespace NS_MacDoze {
uint32_t GetTempPath(uint32_t, char* path) {
    *path = 0;
    return 0;
}
}  // namespace NS_MacDoze

#ifdef _WIN32
bool tpw_win_narrow_path(const wchar_t*, std::string&) { return false; }   // for the game's own fopen: not called here
#endif

namespace {

constexpr uint32_t kPiece = 0x2000;         // what the MPEG player asks for at a time (PBReadAsync, src/sound/LbMpeg.cpp)
constexpr uint32_t kBankSize = 5 * kPiece + 1234;
constexpr int kBatch = 48;                  // files open at once (a process may have 256 on the Mac)
constexpr int kBatches = 150;               // 7200 files: under 0x7fff, past which the reference numbers repeat in 16 bits
constexpr int kSweep = 500;                 // part 2: closes, each a step later in the read than the one before
constexpr int kCloses = 6 * kSweep;         // and all of them, unless the time is up first
constexpr auto kTime = std::chrono::seconds(2);
constexpr int kReadsOfOne = 8;              // and the most reads of one of its files

int gFailures = 0;

void Check(bool good, const std::string& what) {
    std::printf("%s: %s\n", good ? "ok" : "FAILED", what.c_str());
    std::fflush(stdout);
    if (!good) ++gFailures;
}

// The byte at `offset` of file `seed`: a sequence that differs between the files and between the pieces of one.
uint8_t ByteAt(uint32_t seed, uint32_t offset) {
    return static_cast<uint8_t>((offset * 31u) ^ (offset >> 8) * 7u ^ seed * 101u);
}

void MakeFile(const char* name, uint32_t seed, uint32_t size) {
    std::vector<char> bytes(size);
    for (uint32_t i = 0; i < size; ++i) bytes[i] = static_cast<char>(ByteAt(seed, i));
    std::ofstream(gFolder / name, std::ios::binary).write(bytes.data(), size);
}

InternalHandle* Open(const char* name) {
    InternalHandle* file = NS_MacDoze::CreateFile(name, 0x80000000u, 1, nullptr, 3, 0, nullptr);
    return file == reinterpret_cast<InternalHandle*>(static_cast<intptr_t>(-1)) ? nullptr : file;
}

bool Right(const std::vector<uint8_t>& got, uint32_t seed, uint32_t offset, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i)
        if (got[i] != ByteAt(seed, offset + i)) return false;
    return true;
}

// Part 1: the set of open handles changes all the time while the sound's files stay open.
void OpenAndCloseWhileReading() {
    InternalHandle* mpeg = Open("mpeg.sdt");
    InternalHandle* wav = Open("wav.sdt");
    Check(mpeg != nullptr && wav != nullptr, "the two banks open");
    if (mpeg == nullptr || wav == nullptr) return;
    const int32_t reference = NS_MacDoze::GetMacFileReference(mpeg);

    std::atomic<bool> reading{false}, done{false};
    long reads = 0, badReference = 0, badHandle = 0;
    uint64_t bytes = 0;
    std::thread sound([&] {
        std::vector<uint8_t> buffer(kPiece);
        for (uint32_t offset = 0; !done.load(); offset = offset + kPiece < kBankSize ? offset + kPiece : 0) {
            const uint32_t count = std::min(kPiece, kBankSize - offset);
            const int32_t got = tpw::ReadFileReference(reference, offset, buffer.data(), count);
            if (got != static_cast<int32_t>(count) || !Right(buffer, 1, offset, count)) ++badReference;
            if (got > 0) bytes += static_cast<uint32_t>(got);
            uint32_t read = 0;
            if (NS_MacDoze::SetFilePointer(wav, static_cast<int32_t>(offset), nullptr, 0) != offset ||
                NS_MacDoze::ReadFile(wav, buffer.data(), count, &read, nullptr) != 1 || read != count ||
                !Right(buffer, 2, offset, count))
                ++badHandle;
            bytes += read;
            ++reads;
            reading = true;
        }
    });

    // The game: batches, so that the set grows and shrinks, and a mapping now and then, as an archive's.
    while (!reading.load()) std::this_thread::yield();
    long badOpen = 0, badClose = 0, badMapping = 0;
    uint64_t mapped = 0;
    std::vector<InternalHandle*> open;
    for (int batch = 0; batch < kBatches; ++batch) {
        for (int i = 0; i < kBatch; ++i) {
            InternalHandle* file = Open("small.dat");
            if (file == nullptr) ++badOpen; else open.push_back(file);
        }
        if (!open.empty()) {
            InternalHandle* mapping = NS_MacDoze::CreateFileMapping(open.front(), nullptr, 2, 0, 0, nullptr);
            const void* view = mapping != nullptr ? NS_MacDoze::MapViewOfFileEx(mapping, 4, 0, 0, 0, nullptr) : nullptr;
            if (view == nullptr || static_cast<const uint8_t*>(view)[17] != ByteAt(3, 17)) ++badMapping; else mapped += 100;
            if (NS_MacDoze::CloseHandle(mapping) != 1) ++badMapping;
        }
        for (InternalHandle* file : open)
            if (NS_MacDoze::CloseHandle(file) != 1) ++badClose;
        open.clear();
    }
    done = true;
    sound.join();

    std::printf("    %ld rounds of reads during %d opens and closes\n", reads, kBatch * kBatches);
    Check(badReference == 0, "every read by reference number has the right bytes (" + std::to_string(badReference) + " wrong)");
    Check(badHandle == 0, "every read by handle has the right bytes (" + std::to_string(badHandle) + " wrong)");
    Check(badOpen == 0 && badClose == 0 && badMapping == 0,
          "every open, close and mapping works (" + std::to_string(badOpen) + ", " + std::to_string(badClose) + ", " +
              std::to_string(badMapping) + " wrong)");
    Check(gCounted.load() == bytes + mapped, "the bytes read are counted once each");
    Check(NS_MacDoze::CloseHandle(mpeg) == 1 && NS_MacDoze::CloseHandle(wav) == 1 && NS_MacDoze::CloseHandle(wav) == 0,
          "the banks close, once");
}

// Part 2: the file is closed while it is read. The sound reads each file until it is closed, kReadsOfOne times at most, and
// the close comes a little later in the read each time, from its start to past its end, so that every step of a read has met
// it. Each file is handed from one thread to the other, which takes milliseconds when the two have to share a busy
// processor (all of them took an Intel Mac runner 16 seconds), so after one sweep the part also ends when its time is up.
void CloseWhileReading() {
    std::atomic<int32_t> current{0};
    std::atomic<int32_t> begun{0};
    std::atomic<bool> done{false};
    long whole = 0, gone = 0, bad = 0;
    std::thread sound([&] {
        std::vector<uint8_t> buffer(kPiece);
        for (int32_t last = 0; !done.load();) {
            const int32_t reference = current.load();
            if (reference == last) {
                std::this_thread::yield();
                continue;
            }
            last = reference;
            bool open = true;
            begun = reference;
            for (uint32_t i = 0; open && i < kReadsOfOne; ++i) {
                const uint32_t offset = i % 4 * kPiece;
                const int32_t got = tpw::ReadFileReference(reference, offset, buffer.data(), kPiece);
                if (got == -1) open = false, ++gone;
                else if (got == static_cast<int32_t>(kPiece) && Right(buffer, 1, offset, kPiece)) ++whole;
                else ++bad;
            }
        }
    });
    long badOpen = 0, badClose = 0, notGone = 0;
    const auto start = std::chrono::steady_clock::now();
    int closes = 0;
    for (; closes < kCloses && (closes < kSweep || std::chrono::steady_clock::now() - start < kTime); ++closes) {
        InternalHandle* file = Open("mpeg.sdt");
        if (file == nullptr) {
            ++badOpen;
            continue;
        }
        const int32_t reference = NS_MacDoze::GetMacFileReference(file);
        current = reference;
        while (begun.load() != reference) std::this_thread::yield();   // the sound is at it
        for (int spin = closes % kSweep; spin > 0; --spin) begun.load();
        if (NS_MacDoze::CloseHandle(file) != 1) ++badClose;
        char byte = 0;
        if (tpw::ReadFileReference(reference, 0, &byte, 1) != -1) ++notGone;
    }
    done = true;
    sound.join();
    std::printf("    %ld whole reads and %ld that found the file closed, during %d closes\n", whole, gone, closes);
    Check(bad == 0 && whole > 0, "a read of a file being closed has the right bytes or finds no file (" + std::to_string(bad) + " wrong)");
    Check(badOpen == 0 && badClose == 0 && notGone == 0, "a closed file's reference number is unknown at once");
}

}  // namespace

int main() {
    gFolder = fs::temp_directory_path() / ("tpw_file_handles_threads_" + std::to_string(std::random_device{}()));
    fs::create_directories(gFolder);
    MakeFile("mpeg.sdt", 1, kBankSize);
    MakeFile("wav.sdt", 2, kBankSize);
    MakeFile("small.dat", 3, 100);
    OpenAndCloseWhileReading();
    CloseWhileReading();
    // Windows deletes no open file, so this also says there that every closed file is really closed.
    std::error_code ec;
    fs::remove_all(gFolder, ec);
    Check(!ec, "the test's folder is removed");
    std::printf(gFailures == 0 ? "file handles from two threads: all passed\n" : "file handles from two threads: %d FAILED\n",
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
