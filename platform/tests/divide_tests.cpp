// divide_tests.cpp: integer division as the Mac's processors do it, on every system and processor (platform/divide.h).
//
// 1. Divisions written in C++, in every width, signed and not: quotient and remainder by zero and of INT_MIN / -1. The
//    expected values are the same everywhere, so on an Apple chip this checks them against the processor itself, and on
//    x86-64 (Windows, Linux, an Intel Mac) that the trap is answered with them.
// 2. On x86-64, the div and idiv instructions themselves: each width with the divisor in each register and in memory in each
//    way an instruction names it, the thread's own block included, in a long loop and on several threads at once.
// 3. On x86-64, processes that must end or go elsewhere: without DivideLikeTheMac a division by zero ends the program, and
//    with it a trap that is not one of these two goes to whoever handled it before, or ends the program.
// 4. The decoder (platform/divide_decode.h) on a list of instructions as the assembler writes them, on every processor.
#include <atomic>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#ifdef _WIN32
#include <windows.h>

#include <process.h>
#else
#include <pthread.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#endif

#include "divide.h"
#include "divide_decode.h"

namespace {

std::atomic<int> gChecks{0};
std::atomic<int> gFailures{0};

void Check(bool good, const char* what, const char* detail, int line) {
    ++gChecks;
    if (good) return;
    ++gFailures;
    std::printf("FAILED line %d: %s (%s)\n", line, what, detail);
}
#define CHECK(condition, detail) Check((condition), #condition, (detail), __LINE__)

// ---- 1. Divisions in C++ ---------------------------------------------------------------------------------------------

// Each number goes through a volatile: the compiler may otherwise answer without dividing.
template <typename T>
__attribute__((noinline)) T Quotient(T dividend, T divisor) {
    volatile T a = dividend, b = divisor;
    volatile T result = static_cast<T>(a / b);
    return result;
}

template <typename T>
__attribute__((noinline)) T Remainder(T dividend, T divisor) {
    volatile T a = dividend, b = divisor;
    volatile T result = static_cast<T>(a % b);
    return result;
}

template <typename T>
void TestType(const char* name) {
    constexpr T smallest = std::numeric_limits<T>::min(), largest = std::numeric_limits<T>::max();
    for (const T dividend : {T(0), T(1), T(99), T(-50), T(0x5A5A5A5A5A5A5A5A), smallest, largest}) {
        CHECK(Quotient<T>(dividend, 0) == 0, name);
        CHECK(Remainder<T>(dividend, 0) == dividend, name);
    }
    if (std::is_signed<T>::value) {
        CHECK(Quotient<T>(smallest, T(-1)) == smallest, name);
        CHECK(Remainder<T>(smallest, T(-1)) == 0, name);
        CHECK(Quotient<T>(static_cast<T>(smallest + 1), T(-1)) == largest, name);
        CHECK(Remainder<T>(static_cast<T>(smallest + 1), T(-1)) == 0, name);
        CHECK(Quotient<T>(T(-100), T(7)) == T(-14), name);
        CHECK(Remainder<T>(T(-100), T(7)) == T(-2), name);
    }
    CHECK(Quotient<T>(T(100), T(7)) == T(14), name);
    CHECK(Remainder<T>(T(100), T(7)) == T(2), name);
    CHECK(Quotient<T>(largest, T(1)) == largest, name);
}

void TestTypes() {
    TestType<int8_t>("int8_t");
    TestType<uint8_t>("uint8_t");
    TestType<int16_t>("int16_t");
    TestType<uint16_t>("uint16_t");
    TestType<int32_t>("int32_t");
    TestType<uint32_t>("uint32_t");
    TestType<int64_t>("int64_t");
    TestType<uint64_t>("uint64_t");
}

// Many in a row, with numbers that carry from one to the next: a trap answered a little wrong shows up in the sum.
void TestLoop(int32_t seed, int count, const char* name) {
    int64_t sum = 0, expected = 0;
    for (int32_t i = 0; i < count; ++i) {
        const int32_t number = seed + i * 7;
        const int32_t divisor = i % 3 == 2 ? 5 : 0;   // two that trap, one that does not
        sum += Quotient<int32_t>(number, divisor) * int64_t(3) + Remainder<int32_t>(number, divisor);
        expected += divisor == 0 ? number : int64_t(number / 5) * 3 + number % 5;
        sum += Quotient<int64_t>(INT64_MIN + (i & 1), -1) == ((i & 1) != 0 ? INT64_MAX : INT64_MIN) ? 1 : 0;
        expected += 1;
        sum += static_cast<int64_t>(Remainder<uint64_t>(~uint64_t(0) - static_cast<uint64_t>(number), 0) + static_cast<uint64_t>(number) + 1);
    }
    CHECK(sum == expected, name);
}

void TestThreads() {
    TestLoop(1000, 30000, "a loop on the first thread");
    std::thread([] { TestTypes(); }).join();
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back([i] { TestLoop(100000 * i, 5000, "a loop on one of four threads"); });
    for (std::thread& thread : threads) thread.join();
}

// ---- 2. The instructions, on x86-64 ----------------------------------------------------------------------------------

#if defined(__x86_64__)

struct Pair {
    uint64_t rax, rdx;
};

// What the instruction leaves in rax and rdx for these two traps: only the part of a register it writes changes, but for
// the 32-bit ones, which clear the upper half. Written as bytes, not with the masks of divide_decode.h.
Pair Expected(Pair in, int size, bool overflow) {
    const Pair before = in;
    const uint64_t zero = 0;
    auto* rax = reinterpret_cast<uint8_t*>(&in.rax);
    uint8_t* remainder = size == 1 ? rax + 1 : reinterpret_cast<uint8_t*>(&in.rdx);
    if (size == 4) in = {0, 0};
    std::memcpy(rax, overflow ? &before.rax : &zero, static_cast<size_t>(size));
    std::memcpy(remainder, overflow ? &zero : &before.rax, static_cast<size_t>(size));
    return in;
}

// The dividend INT_MIN of a width, in the two halves the instruction reads it from, with other bits above them.
Pair Smallest(int size) {
    switch (size) {
        case 1: return {0xABCDEF012345FF80, 0x1122334455667788};
        case 2: return {0xABCDEF0123458000, 0x112233445566FFFF};
        case 4: return {0xABCDEF0180000000, 0x11223344FFFFFFFF};
        default: return {0x8000000000000000, 0xFFFFFFFFFFFFFFFF};
    }
}

struct Case {
    const char* name;
    int size;
    bool isSigned;
    Pair (*run)(Pair in, uint64_t& divisor);   // the divisor goes into the register, or its address does
};

// The divisor in a register: it changes places with what was there for the one instruction (so a register the compiler
// keeps for itself, rbp or rbx, can be used too).
#define IN_REGISTER(op, size, isSigned, full, part)                                                                  \
    Case{op " %" part, size, isSigned, [](Pair in, uint64_t& divisor) {                                              \
             __asm__ volatile("xchgq %%" full ", %[d]\n\t" op " %%" part "\n\txchgq %%" full ", %[d]"                \
                              : "+a"(in.rax), "+d"(in.rdx), [d] "+r"(divisor) : : "cc");                             \
             return in;                                                                                              \
         }}
#define IN_MEMORY(op, size, isSigned, full, displacement)                                                            \
    Case{op " " #displacement "(%" full ")", size, isSigned, [](Pair in, uint64_t& divisor) {                        \
             uint64_t address = reinterpret_cast<uint64_t>(&divisor) - static_cast<uint64_t>(displacement);          \
             __asm__ volatile("xchgq %%" full ", %[p]\n\t" op " " #displacement "(%%" full ")\n\txchgq %%" full ", %[p]" \
                              : "+a"(in.rax), "+d"(in.rdx), [p] "+r"(address) : : "cc", "memory");                   \
             return in;                                                                                              \
         }}
#define EACH_WIDTH(KIND, full, a8, a16, a32, a64)                                                                    \
    KIND("divb", 1, false, full, a8), KIND("idivb", 1, true, full, a8), KIND("divw", 2, false, full, a16),           \
        KIND("idivw", 2, true, full, a16), KIND("divl", 4, false, full, a32), KIND("idivl", 4, true, full, a32),     \
        KIND("divq", 8, false, full, a64), KIND("idivq", 8, true, full, a64)
#define REGISTER(full, a8, a16, a32)                                                                                 \
    EACH_WIDTH(IN_REGISTER, full, a8, a16, a32, full), EACH_WIDTH(IN_MEMORY, full, 0, 0, 0, 0),                      \
        EACH_WIDTH(IN_MEMORY, full, 16, -2, -128, 127), EACH_WIDTH(IN_MEMORY, full, 128, -129, 0x12345, -0x12345)

const Case kCases[] = {
    REGISTER("rbx", "bl", "bx", "ebx"),     REGISTER("rcx", "cl", "cx", "ecx"),     REGISTER("rsi", "sil", "si", "esi"),
    REGISTER("rdi", "dil", "di", "edi"),    REGISTER("rbp", "bpl", "bp", "ebp"),    REGISTER("r8", "r8b", "r8w", "r8d"),
    REGISTER("r9", "r9b", "r9w", "r9d"),    REGISTER("r10", "r10b", "r10w", "r10d"), REGISTER("r11", "r11b", "r11w", "r11d"),
    REGISTER("r12", "r12b", "r12w", "r12d"), REGISTER("r13", "r13b", "r13w", "r13d"), REGISTER("r14", "r14b", "r14w", "r14d"),
    REGISTER("r15", "r15b", "r15w", "r15d"),
};

void CheckTrap(const Case& c, Pair in, uint64_t divisor, bool overflow) {
    const uint64_t before = divisor;
    const Pair out = c.run(in, divisor), expected = Expected(in, c.size, overflow);
    char detail[200];
    std::snprintf(detail, sizeof detail, "%s, %s: rax %" PRIx64 " rdx %" PRIx64 ", expected %" PRIx64 " %" PRIx64, c.name,
                  overflow ? "the smallest / -1" : "by zero", out.rax, out.rdx, expected.rax, expected.rdx);
    CHECK(out.rax == expected.rax && out.rdx == expected.rdx, detail);
    CHECK(divisor == before, detail);
}

void TestInstructions() {
    for (const Case& c : kCases) {
        // Around a divisor of 0 (or -1), other bits that are not part of it.
        const uint64_t mask = c.size == 8 ? ~uint64_t(0) : (uint64_t(1) << (c.size * 8)) - 1;
        CheckTrap(c, {0x0123456789ABCDEF, 0xFEDCBA9876543210}, 0xA5A5A5A5A5A5A5A5 & ~mask, false);
        CheckTrap(c, {0, 0}, 0, false);
        if (c.isSigned) CheckTrap(c, Smallest(c.size), (0x5A5A5A5A5A5A5A5A & ~mask) | mask, true);
        // One that does not trap: 100 / 7.
        uint64_t divisor = 7;
        const Pair out = c.run({100, 0}, divisor);
        CHECK(c.size == 1 ? out.rax == (14 | 2 << 8) && out.rdx == 0 : out.rax == 14 && out.rdx == 2, c.name);
    }
}

// The divisors a macro above cannot name: the high bytes, rax and rdx themselves, an index, the instruction's own address,
// the stack, and the thread's block.
uint32_t gZero[3] = {7, 0, 7};
int64_t gMinusOne = -1;

void TestOtherForms() {
    const Pair in = {0x0123456789AB00EF, 0xFEDCBA9876540010};
    const auto check = [](Pair out, Pair before, int size, bool overflow, const char* name) {
        const Pair expected = Expected(before, size, overflow);
        CHECK(out.rax == expected.rax && out.rdx == expected.rdx, name);
    };
    Pair out = in;
    __asm__ volatile("divb %%ah" : "+a"(out.rax), "+d"(out.rdx) : : "cc");
    check(out, in, 1, false, "divb %ah");
    out = in;
    __asm__ volatile("idivb %%dh" : "+a"(out.rax), "+d"(out.rdx) : : "cc");
    check(out, in, 1, false, "idivb %dh");
    out = in;
    __asm__ volatile("divb %%ch" : "+a"(out.rax), "+d"(out.rdx) : "c"(uint64_t(0xFFFF00FF)) : "cc");
    check(out, in, 1, false, "divb %ch");
    out = Smallest(1);
    __asm__ volatile("idivb %%ch" : "+a"(out.rax), "+d"(out.rdx) : "c"(uint64_t(0xFF00)) : "cc");
    check(out, Smallest(1), 1, true, "idivb %ch");
    out = in;
    __asm__ volatile("divb %%bh" : "+a"(out.rax), "+d"(out.rdx) : "b"(uint64_t(0xFFFF00FF)) : "cc");
    check(out, in, 1, false, "divb %bh");

    out = {0, 5};
    __asm__ volatile("divl %%eax" : "+a"(out.rax), "+d"(out.rdx) : : "cc");
    check(out, {0, 5}, 4, false, "divl %eax");
    out = {77, 0};
    __asm__ volatile("divq %%rdx" : "+a"(out.rax), "+d"(out.rdx) : : "cc");
    check(out, {77, 0}, 8, false, "divq %rdx");

    for (const int64_t index : {int64_t(1), int64_t(-1)}) {
        uint32_t divisors[3] = {index < 0 ? 0u : 7u, 7u, index > 0 ? 0u : 7u};
        const uint32_t* middle = divisors + 1;
        out = in;
        __asm__ volatile("divl (%%rbx,%%rsi,4)" : "+a"(out.rax), "+d"(out.rdx) : "b"(middle), "S"(index) : "cc", "memory");
        check(out, in, 4, false, "divl (%rbx,%rsi,4)");
        out = in;
        __asm__ volatile("divl -4(%%rbx,%%rsi,8)" : "+a"(out.rax), "+d"(out.rdx)
                         : "b"(reinterpret_cast<uintptr_t>(middle + index + 1) - static_cast<uintptr_t>(index * 8)), "S"(index)
                         : "cc", "memory");
        check(out, in, 4, false, "divl -4(%rbx,%rsi,8)");
        // No base: the address is the index's alone.
        out = in;
        __asm__ volatile("divl 0(,%%rcx,2)" : "+a"(out.rax), "+d"(out.rdx)
                         : "c"(reinterpret_cast<uintptr_t>(middle + index) / 2) : "cc", "memory");
        check(out, in, 4, false, "divl 0(,%rcx,2)");
    }
    out = in;
    __asm__ volatile("divl %2" : "+a"(out.rax), "+d"(out.rdx) : "m"(gZero[1]) : "cc");
    check(out, in, 4, false, "divl of a global");
    out = Smallest(8);
    __asm__ volatile("idivq %2" : "+a"(out.rax), "+d"(out.rdx) : "m"(gMinusOne) : "cc");
    check(out, Smallest(8), 8, true, "idivq of a global");
    int32_t local = 0;
    out = in;
    __asm__ volatile("idivl %2" : "+a"(out.rax), "+d"(out.rdx) : "m"(local) : "cc");
    check(out, in, 4, false, "idivl of a local");

    // The thread's own block. Each system keeps a program's thread slots at a known place in it.
#if defined(_WIN32) || defined(__APPLE__)
#ifdef _WIN32
    const DWORD key = TlsAlloc();
    CHECK(key < 64, "a slot in the thread's own block");
    const uint64_t slot = 0x1480 + uint64_t(key) * 8;
    TlsSetValue(key, nullptr);
#else
    pthread_key_t key = 0;
    pthread_key_create(&key, nullptr);
    const uint64_t slot = uint64_t(key) * 8;
    pthread_setspecific(key, nullptr);
#endif
    out = in;
    __asm__ volatile("divq %%gs:(%2)" : "+a"(out.rax), "+d"(out.rdx) : "r"(slot) : "cc", "memory");
    check(out, in, 8, false, "divq %gs:(slot), 0");
    void* const minusOne = reinterpret_cast<void*>(~uintptr_t(0));
#ifdef _WIN32
    TlsSetValue(key, minusOne);
#else
    pthread_setspecific(key, minusOne);
#endif
    out = Smallest(4);
    __asm__ volatile("idivl %%gs:(%2)" : "+a"(out.rax), "+d"(out.rdx) : "r"(slot) : "cc", "memory");
    check(out, Smallest(4), 4, true, "idivl %gs:(slot), -1");
#ifdef _WIN32
    TlsFree(key);
#else
    pthread_key_delete(key);
#endif
#else
    static thread_local int32_t perThread = 0;
    __asm__ volatile("" : "+m"(perThread));
    out = in;
    __asm__ volatile("idivl %2" : "+a"(out.rax), "+d"(out.rdx) : "m"(perThread) : "cc");
    check(out, in, 4, false, "idivl of a thread_local, 0");
    perThread = -1;
    out = Smallest(4);
    __asm__ volatile("idivl %2" : "+a"(out.rax), "+d"(out.rdx) : "m"(perThread) : "cc");
    check(out, Smallest(4), 4, true, "idivl of a thread_local, -1");
#endif
}

// ---- 3. Processes that end, on x86-64 --------------------------------------------------------------------------------

// 2^32 / 1 in 32 bits: a trap too, and not one the Mac has an answer to (no C division makes it).
void DivideTooLarge() {
    uint64_t rax = 0, rdx = 1;
    __asm__ volatile("divl %2" : "+a"(rax), "+d"(rdx) : "r"(1) : "cc");
}

constexpr int kHandled = 42, kWentOn = 43, kSurvived = 44;

#ifndef _WIN32
void HandlerWithInfo(int signal, siginfo_t* info, void* context) {
    _exit(signal == SIGFPE && info != nullptr && context != nullptr ? kHandled : 1);
}
void PlainHandler(int signal) { _exit(signal == SIGFPE ? kHandled : 1); }

void HandleBefore(void (*withInfo)(int, siginfo_t*, void*), void (*plain)(int)) {
    struct sigaction action{};
    if (withInfo != nullptr) {
        action.sa_sigaction = withInfo;
        action.sa_flags = SA_SIGINFO;
    } else {
        action.sa_handler = plain;
    }
    sigemptyset(&action.sa_mask);
    sigaction(SIGFPE, &action, nullptr);
}
#endif

// What a process of its own does; it returns the exit status when it comes that far.
int Child(const std::string& what) {
    if (what == "unguarded") {
        (void)Quotient<int32_t>(1234, 0);
        return kSurvived;
    }
#ifndef _WIN32
    if (what == "handler with info" || what == "sent") HandleBefore(HandlerWithInfo, nullptr);
    if (what == "plain handler") HandleBefore(nullptr, PlainHandler);
    if (what == "ignored before") HandleBefore(nullptr, SIG_IGN);
#endif
    tpw::DivideLikeTheMac();
    tpw::DivideLikeTheMac();   // once more changes nothing: the handler does not come to follow itself
    if (Quotient<int32_t>(1234, 0) != 0 || Remainder<int32_t>(1234, 0) != 1234) return 1;
    if (what == "guarded") return kWentOn;
#ifndef _WIN32
    if (what == "sent") raise(SIGFPE);
#endif
    DivideTooLarge();
    return kSurvived;
}

const char* gProgram = "";

// The process's exit status, or 1000 when the trap ended it. On Linux and the Mac what it wrote to stderr goes to `text`.
int RunChild(const char* what, std::string& text) {
    std::fflush(stdout);
#ifdef _WIN32
    (void)text;
    const std::string option = std::string("\"--child=") + what + "\"";
    const auto status = static_cast<uint32_t>(_spawnl(_P_WAIT, gProgram, "divide", option.c_str(), nullptr));
    return status == EXCEPTION_INT_DIVIDE_BY_ZERO || status == EXCEPTION_INT_OVERFLOW ? 1000 : static_cast<int>(status);
#else
    int ends[2];
    if (pipe(ends) != 0) return -1;
    const pid_t child = fork();
    if (child < 0) return -1;
    if (child == 0) {
        const rlimit none{0, 0};
        setrlimit(RLIMIT_CORE, &none);
        dup2(ends[1], 2);
        close(ends[0]);
        close(ends[1]);
        _exit(Child(what));
    }
    close(ends[1]);
    char buffer[512];
    for (ssize_t got; (got = read(ends[0], buffer, sizeof buffer)) > 0;) text.append(buffer, static_cast<size_t>(got));
    close(ends[0]);
    int status = 0;
    if (waitpid(child, &status, 0) != child) return -1;
    return WIFSIGNALED(status) ? (WTERMSIG(status) == SIGFPE ? 1000 : -2) : WEXITSTATUS(status);
#endif
}

// Before this process itself is guarded: a forked one would otherwise have the handler already.
void TestProcesses() {
    const struct {
        const char* what;
        int status;
    } kinds[] = {
        {"unguarded", 1000},   // this is what ended the game on an Intel Mac
        {"guarded", kWentOn},
        {"too large", 1000},
#ifndef _WIN32
        {"handler with info", kHandled},
        {"plain handler", kHandled},
        {"ignored before", 1000},
        {"sent", kHandled},
#endif
    };
    for (const auto& kind : kinds) {
        std::string text;
        const int status = RunChild(kind.what, text);
        const std::string detail = std::string(kind.what) + ": status " + std::to_string(status);
        std::printf("divide: a process \"%s\"%s\n", detail.c_str(), status == 1000 ? " (the trap ended it)" : "");
        CHECK(status == kind.status, detail.c_str());
#ifndef _WIN32
        // The log says it once, for the first of the two divisions.
        const std::string line = "platform: a division by zero at 0x";
        const size_t at = text.find(line);
        CHECK((at != std::string::npos) == (std::string(kind.what) != "unguarded"), text.c_str());
        CHECK(at == std::string::npos || text.find("platform: ", at + 1) == std::string::npos, text.c_str());
        CHECK(at == std::string::npos || text.find(" answered as the Mac does\n", at) != std::string::npos, text.c_str());
        CHECK(text.find("base 0x0)") == std::string::npos && text.find("(nil)") == std::string::npos, text.c_str());
#endif
    }
}

#endif   // __x86_64__

// ---- 4. The decoder, on every processor ------------------------------------------------------------------------------

using tpw::divide::Segment;
using tpw::divide::Trap;

constexpr uint64_t kIp = 0x7FFF12345670;
// Each register a different number in each of its bytes, in the instruction's numbering.
constexpr uint64_t R(int i) { return 0xF0E0D0C0B0A09080 + 0x0101010101010101 * static_cast<uint64_t>(i); }
enum { rax, rcx, rdx, rbx, rsp, rbp, rsi, rdi, r8, r9, r10, r11, r12, r13, r14, r15 };

constexpr uint64_t kPlanted = 0x8877665544332211;
struct {
    int reads;
    Segment segment;
    uint64_t address;
    int size;
    uint64_t value;
} gRead;

uint64_t FakeRead(Segment segment, uint64_t address, int size) {
    gRead = {gRead.reads + 1, segment, address, size, gRead.value};
    return gRead.value & (~uint64_t(0) >> (64 - size * 8));
}

struct Form {
    const char* name;
    std::vector<uint8_t> code;
    int size;
    bool isSigned;
    bool inMemory;
    uint64_t where;   // the divisor itself, or its address
    Segment segment = Segment::None;
};

constexpr uint64_t Low32(uint64_t value) { return value & 0xFFFFFFFF; }

// The bytes are an assembler's for the names beside them.
const std::vector<Form>& Forms() {
    static const std::vector<Form> forms = {
        {"divl %ecx", {0xF7, 0xF1}, 4, false, false, Low32(R(rcx))},
        {"idivl %ecx", {0xF7, 0xF9}, 4, true, false, Low32(R(rcx))},
        {"divl %eax", {0xF7, 0xF0}, 4, false, false, Low32(R(rax))},
        {"divl %edx", {0xF7, 0xF2}, 4, false, false, Low32(R(rdx))},
        {"divl %ebx", {0xF7, 0xF3}, 4, false, false, Low32(R(rbx))},
        {"divl %esp", {0xF7, 0xF4}, 4, false, false, Low32(R(rsp))},
        {"divl %ebp", {0xF7, 0xF5}, 4, false, false, Low32(R(rbp))},
        {"divl %esi", {0xF7, 0xF6}, 4, false, false, Low32(R(rsi))},
        {"divl %edi", {0xF7, 0xF7}, 4, false, false, Low32(R(rdi))},
        {"divl %r8d", {0x41, 0xF7, 0xF0}, 4, false, false, Low32(R(r8))},
        {"divl %r12d", {0x41, 0xF7, 0xF4}, 4, false, false, Low32(R(r12))},
        {"divl %r13d", {0x41, 0xF7, 0xF5}, 4, false, false, Low32(R(r13))},
        {"idivl %r15d", {0x41, 0xF7, 0xFF}, 4, true, false, Low32(R(r15))},
        {"divq %rbx", {0x48, 0xF7, 0xF3}, 8, false, false, R(rbx)},
        {"idivq %r9", {0x49, 0xF7, 0xF9}, 8, true, false, R(r9)},
        {"divq %r15", {0x49, 0xF7, 0xF7}, 8, false, false, R(r15)},
        {"data16 divq %r15", {0x66, 0x49, 0xF7, 0xF7}, 8, false, false, R(r15)},
        {"divw %si", {0x66, 0xF7, 0xF6}, 2, false, false, R(rsi) & 0xFFFF},
        {"idivw %cx", {0x66, 0xF7, 0xF9}, 2, true, false, R(rcx) & 0xFFFF},
        {"divw %r10w", {0x66, 0x41, 0xF7, 0xF2}, 2, false, false, R(r10) & 0xFFFF},
        {"divb %cl", {0xF6, 0xF1}, 1, false, false, R(rcx) & 0xFF},
        {"idivb %bl", {0xF6, 0xFB}, 1, true, false, R(rbx) & 0xFF},
        {"divb %ah", {0xF6, 0xF4}, 1, false, false, (R(rax) >> 8) & 0xFF},
        {"divb %ch", {0xF6, 0xF5}, 1, false, false, (R(rcx) >> 8) & 0xFF},
        {"idivb %dh", {0xF6, 0xFE}, 1, true, false, (R(rdx) >> 8) & 0xFF},
        {"divb %bh", {0xF6, 0xF7}, 1, false, false, (R(rbx) >> 8) & 0xFF},
        {"divb %spl", {0x40, 0xF6, 0xF4}, 1, false, false, R(rsp) & 0xFF},
        {"divb %bpl", {0x40, 0xF6, 0xF5}, 1, false, false, R(rbp) & 0xFF},
        {"divb %sil", {0x40, 0xF6, 0xF6}, 1, false, false, R(rsi) & 0xFF},
        {"idivb %dil", {0x40, 0xF6, 0xFF}, 1, true, false, R(rdi) & 0xFF},
        {"divb %r8b", {0x41, 0xF6, 0xF0}, 1, false, false, R(r8) & 0xFF},
        {"idivb %r14b", {0x41, 0xF6, 0xFE}, 1, true, false, R(r14) & 0xFF},
        {"divl (%rcx)", {0xF7, 0x31}, 4, false, true, R(rcx)},
        {"divl 16(%rbx)", {0xF7, 0x73, 0x10}, 4, false, true, R(rbx) + 16},
        {"idivl -8(%rbp)", {0xF7, 0x7D, 0xF8}, 4, true, true, R(rbp) - 8},
        {"divl 0x12345(%rsi)", {0xF7, 0xB6, 0x45, 0x23, 0x01, 0x00}, 4, false, true, R(rsi) + 0x12345},
        {"divl -0x12345(%rdi)", {0xF7, 0xB7, 0xBB, 0xDC, 0xFE, 0xFF}, 4, false, true, R(rdi) - 0x12345},
        {"divl (%rsp)", {0xF7, 0x34, 0x24}, 4, false, true, R(rsp)},
        {"divl 8(%rsp)", {0xF7, 0x74, 0x24, 0x08}, 4, false, true, R(rsp) + 8},
        {"divl (%r12)", {0x41, 0xF7, 0x34, 0x24}, 4, false, true, R(r12)},
        {"divl (%r13)", {0x41, 0xF7, 0x75, 0x00}, 4, false, true, R(r13)},
        {"idivl 0x400(%r12)", {0x41, 0xF7, 0xBC, 0x24, 0x00, 0x04, 0x00, 0x00}, 4, true, true, R(r12) + 0x400},
        {"divl (%rbx,%rcx,4)", {0xF7, 0x34, 0x8B}, 4, false, true, R(rbx) + R(rcx) * 4},
        {"divq (%rbx,%rsi,8)", {0x48, 0xF7, 0x34, 0xF3}, 8, false, true, R(rbx) + R(rsi) * 8},
        {"divl 4(%r9,%r10,2)", {0x43, 0xF7, 0x74, 0x51, 0x04}, 4, false, true, R(r9) + R(r10) * 2 + 4},
        {"divl -0x400(%rbp,%r14,8)", {0x42, 0xF7, 0xB4, 0xF5, 0x00, 0xFC, 0xFF, 0xFF}, 4, false, true, R(rbp) + R(r14) * 8 - 0x400},
        {"divl 0x1000(,%rcx,4)", {0xF7, 0x34, 0x8D, 0x00, 0x10, 0x00, 0x00}, 4, false, true, R(rcx) * 4 + 0x1000},
        {"divl 0x1000(,%r12,2)", {0x42, 0xF7, 0x34, 0x65, 0x00, 0x10, 0x00, 0x00}, 4, false, true, R(r12) * 2 + 0x1000},
        {"divl (%r13,%r9)", {0x43, 0xF7, 0x74, 0x0D, 0x00}, 4, false, true, R(r13) + R(r9)},
        {"divl 0x2000", {0xF7, 0x34, 0x25, 0x00, 0x20, 0x00, 0x00}, 4, false, true, 0x2000},
        {"divl 0x100(%rip)", {0xF7, 0x35, 0x00, 0x01, 0x00, 0x00}, 4, false, true, kIp + 6 + 0x100},
        {"idivq -0x40(%rip)", {0x48, 0xF7, 0x3D, 0xC0, 0xFF, 0xFF, 0xFF}, 8, true, true, kIp + 7 - 0x40},
        {"divb 0x10(%rip)", {0xF6, 0x35, 0x10, 0x00, 0x00, 0x00}, 1, false, true, kIp + 6 + 0x10},
        {"divw (%r11)", {0x66, 0x41, 0xF7, 0x33}, 2, false, true, R(r11)},
        {"idivb (%r8)", {0x41, 0xF6, 0x38}, 1, true, true, R(r8)},
        {"idivb 1(%rcx)", {0xF6, 0x79, 0x01}, 1, true, true, R(rcx) + 1},
        {"divl %fs:(%rcx)", {0x64, 0xF7, 0x31}, 4, false, true, R(rcx), Segment::Fs},
        {"idivl %fs:-4", {0x64, 0xF7, 0x3C, 0x25, 0xFC, 0xFF, 0xFF, 0xFF}, 4, true, true, ~uint64_t(0) - 3, Segment::Fs},
        {"divq %gs:0x28", {0x65, 0x48, 0xF7, 0x34, 0x25, 0x28, 0x00, 0x00, 0x00}, 8, false, true, 0x28, Segment::Gs},
        {"divw %gs:2(%r9)", {0x65, 0x66, 0x41, 0xF7, 0x71, 0x02}, 2, false, true, R(r9) + 2, Segment::Gs},
        {"divl (%ecx)", {0x67, 0xF7, 0x31}, 4, false, true, Low32(R(rcx))},
        {"divl -4(%r9d,%esi,2)", {0x67, 0x41, 0xF7, 0x74, 0x71, 0xFC}, 4, false, true, Low32(R(r9) + R(rsi) * 2 - 4)},
        {"divl %fs:8(%ecx)", {0x64, 0x67, 0xF7, 0x71, 0x08}, 4, false, true, Low32(R(rcx) + 8), Segment::Fs},
        // The prefixes that mean nothing here, which an assembler may pad with.
        {"cs ds es ss divl %ecx", {0x2E, 0x3E, 0x26, 0x36, 0xF7, 0xF1}, 4, false, false, Low32(R(rcx))},
        {"repz repnz divl (%rcx)", {0xF3, 0xF2, 0xF7, 0x31}, 4, false, true, R(rcx)},
    };
    return forms;
}

void Fill(uint64_t (&registers)[16]) {
    for (int i = 0; i < 16; ++i) registers[i] = R(i);
}

void TestForms() {
    for (const Form& form : Forms()) {
        std::vector<uint8_t> code = form.code;
        code.resize(16, 0xCC);
        uint64_t registers[16];
        Fill(registers);
        gRead = {0, Segment::None, 0, 0, kPlanted};
        tpw::divide::Instruction out;
        CHECK(tpw::divide::Decode(code.data(), kIp, registers, FakeRead, out), form.name);
        CHECK(out.length == form.code.size(), form.name);
        CHECK(out.size == form.size, form.name);
        CHECK(out.isSigned == form.isSigned, form.name);
        CHECK(gRead.reads == (form.inMemory ? 1 : 0), form.name);
        if (form.inMemory) {
            CHECK(gRead.address == form.where, form.name);
            CHECK(gRead.segment == form.segment, form.name);
            CHECK(gRead.size == form.size, form.name);
            CHECK(out.divisor == (kPlanted & (~uint64_t(0) >> (64 - form.size * 8))), form.name);
        } else {
            CHECK(out.divisor == form.where, form.name);
        }
        // None of these divisors is 0 or -1: there is nothing to answer, and nothing may change.
        uint64_t ip = kIp;
        CHECK(tpw::divide::Answer(code.data(), ip, registers, FakeRead) == Trap::None, form.name);
        CHECK(ip == kIp, form.name);
        for (int i = 0; i < 16; ++i) CHECK(registers[i] == R(i), form.name);
        // Read as zero from memory, it is answered, and the next instruction is the one after it.
        if (!form.inMemory) continue;
        gRead.value = 0;
        CHECK(tpw::divide::Answer(code.data(), ip, registers, FakeRead) == Trap::ByZero, form.name);
        CHECK(ip == kIp + form.code.size(), form.name);
        for (int i = 0; i < 16; ++i)
            if (i != rax && i != rdx) CHECK(registers[i] == R(i), form.name);
    }
}

void TestNotDivisions() {
    const struct {
        const char* name;
        std::vector<uint8_t> code;
    } others[] = {
        {"imull %ecx", {0xF7, 0xE9}},        {"mull %ecx", {0xF7, 0xE1}},
        {"negl %ecx", {0xF7, 0xD9}},         {"notl %ecx", {0xF7, 0xD1}},
        {"testl $7, %ecx", {0xF7, 0xC1, 0x07, 0x00, 0x00, 0x00}},
        {"mulb %cl", {0xF6, 0xE1}},          {"addl %ecx, %eax", {0x01, 0xC8}},
        {"divss %xmm1, %xmm0", {0xF3, 0x0F, 0x5E, 0xC1}},
        {"fdivs (%rcx)", {0xD8, 0x31}},      {"call *%rcx", {0xFF, 0xD1}},
        {"decl %ecx", {0xFF, 0xC9}},         {"nop", {0x90}},
        {"ud2", {0x0F, 0x0B}},               {"pushq %rsi", {0xFF, 0xF6}},
        {"five prefixes", {0x2E, 0x2E, 0x2E, 0x2E, 0x2E, 0xF7, 0xF1}},
    };
    for (const auto& other : others) {
        std::vector<uint8_t> code = other.code;
        code.resize(16, 0xCC);
        uint64_t registers[16] = {};   // every divisor would be zero
        gRead = {0, Segment::None, 0, 0, 0};
        uint64_t ip = kIp;
        CHECK(tpw::divide::Answer(code.data(), ip, registers, FakeRead) == Trap::None, other.name);
        CHECK(ip == kIp && gRead.reads == 0, other.name);
        for (const uint64_t value : registers) CHECK(value == 0, other.name);
    }
}

// What is answered and with what, for each width, with the divisor read from (%rcx).
void TestAnswers() {
    constexpr uint64_t a = 0xA1A2A3A4A5A6A7A8, d = 0xD1D2D3D4D5D6D7D8, ones = ~uint64_t(0), top = uint64_t(1) << 63;
    const struct {
        const char* name;
        std::vector<uint8_t> code;
        uint64_t divisor, rax, rdx;
        Trap trap;
        uint64_t quotient, remainder;   // rax and rdx after it
    } cases[] = {
        {"divb by 0", {0xF6, 0x31}, 0, a, d, Trap::ByZero, 0xA1A2A3A4A5A6A800, d},
        {"idivb by 0", {0xF6, 0x39}, 0, a, d, Trap::ByZero, 0xA1A2A3A4A5A6A800, d},
        {"divw by 0", {0x66, 0xF7, 0x31}, 0, a, d, Trap::ByZero, 0xA1A2A3A4A5A60000, 0xD1D2D3D4D5D6A7A8},
        {"idivw by 0", {0x66, 0xF7, 0x39}, 0, a, d, Trap::ByZero, 0xA1A2A3A4A5A60000, 0xD1D2D3D4D5D6A7A8},
        {"divl by 0", {0xF7, 0x31}, 0, a, d, Trap::ByZero, 0, 0xA5A6A7A8},
        {"idivl by 0", {0xF7, 0x39}, 0, a, d, Trap::ByZero, 0, 0xA5A6A7A8},
        {"divq by 0", {0x48, 0xF7, 0x31}, 0, a, d, Trap::ByZero, 0, a},
        {"idivq by 0", {0x48, 0xF7, 0x39}, 0, a, d, Trap::ByZero, 0, a},
        {"idivb smallest", {0xF6, 0x39}, ones, 0xA1A2A3A4A5A6FF80, d, Trap::Overflow, 0xA1A2A3A4A5A60080, d},
        {"idivw smallest", {0x66, 0xF7, 0x39}, ones, 0xA1A2A3A4A5A68000, 0xD1D2D3D4D5D6FFFF, Trap::Overflow, 0xA1A2A3A4A5A68000, 0xD1D2D3D4D5D60000},
        {"idivl smallest", {0xF7, 0x39}, ones, 0xA1A2A3A480000000, 0xD1D2D3D4FFFFFFFF, Trap::Overflow, 0x80000000, 0},
        {"idivq smallest", {0x48, 0xF7, 0x39}, ones, top, ones, Trap::Overflow, top, 0},
        // By zero, the smallest number is a dividend like any other.
        {"idivl smallest by 0", {0xF7, 0x39}, 0, 0x80000000, 0xFFFFFFFF, Trap::ByZero, 0, 0x80000000},
        // The same bits where they are another division: none of these is INT_MIN / -1.
        {"divl of those bits", {0xF7, 0x31}, ones, 0x80000000, 0xFFFFFFFF, Trap::None, 0, 0},
        {"divq of those bits", {0x48, 0xF7, 0x31}, ones, top, ones, Trap::None, 0, 0},
        {"idivl smallest + 1", {0xF7, 0x39}, ones, 0x80000001, 0xFFFFFFFF, Trap::None, 0, 0},
        {"idivl + 2^31", {0xF7, 0x39}, ones, 0x80000000, 0, Trap::None, 0, 0},
        {"idivl by -2", {0xF7, 0x39}, ones - 1, 0x80000000, 0xFFFFFFFF, Trap::None, 0, 0},
        {"idivl by 1", {0xF7, 0x39}, 1, 0x80000000, 0xFFFFFFFF, Trap::None, 0, 0},
        {"idivl -2^63 by -1", {0xF7, 0x39}, ones, 0, 0x80000000, Trap::None, 0, 0},
        {"idivb smallest + 1", {0xF6, 0x39}, ones, 0xFF81, 0, Trap::None, 0, 0},
        {"divl 2^32 by 1", {0xF7, 0x31}, 1, 0, 1, Trap::None, 0, 0},
    };
    for (const auto& c : cases) {
        std::vector<uint8_t> code = c.code;
        code.resize(16, 0xCC);
        uint64_t registers[16];
        Fill(registers);
        registers[rax] = c.rax;
        registers[rdx] = c.rdx;
        gRead = {0, Segment::None, 0, 0, c.divisor};
        uint64_t ip = kIp;
        const bool answered = c.trap != Trap::None;
        CHECK(tpw::divide::Answer(code.data(), ip, registers, FakeRead) == c.trap, c.name);
        CHECK(ip == kIp + (answered ? c.code.size() : 0), c.name);
        CHECK(registers[rax] == (answered ? c.quotient : c.rax), c.name);
        CHECK(registers[rdx] == (answered ? c.remainder : c.rdx), c.name);
    }
}

}  // namespace

int main(int argc, char** argv) {
#if defined(__x86_64__)
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);   // a process that ends opens no window
    const std::string option = argc > 1 ? argv[1] : "";
    if (option.rfind("--child=", 0) == 0) return Child(option.substr(8));
#endif
    gProgram = argv[0];
#endif
    (void)argc;
    (void)argv;
    TestForms();
    TestNotDivisions();
    TestAnswers();
#if defined(__x86_64__)
    std::printf("divide: x86-64, which traps\n");
    TestProcesses();
#else
    std::printf("divide: a processor that does not trap: its own divisions, and the decoder\n");
#endif
    std::fflush(stdout);
    tpw::DivideLikeTheMac();
    TestTypes();
#if defined(__x86_64__)
    TestInstructions();
    TestOtherForms();
    std::thread([] { TestInstructions(); TestOtherForms(); }).join();
#endif
    TestThreads();
    std::printf("divide: %d of %d checks passed\n", gChecks - gFailures, gChecks.load());
    return gFailures == 0 ? 0 : 1;
}
