// divide.cpp: see divide.h.
#include "divide.h"

#if defined(__x86_64__)

#include <cstdint>

#include "divide_decode.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ucontext.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdio>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

#include <atomic>

#include "log_file.h"   // WriteScrubbed: the one line a signal handler writes here goes to the log file as every line does

namespace tpw {

void Log(const char* format, ...) __attribute__((format(printf, 1, 2)));   // platform.h

namespace {

// A trap is handled on the thread that divided, so fs and gs are that thread's own here too.
template <typename T>
uint64_t ReadAs(divide::Segment segment, uint64_t address) {
    T value;
    if (segment == divide::Segment::Fs) __asm__("mov %%fs:(%1), %0" : "=r"(value) : "r"(address) : "memory");
    else if (segment == divide::Segment::Gs) __asm__("mov %%gs:(%1), %0" : "=r"(value) : "r"(address) : "memory");
    else std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof value);
    return value;
}

uint64_t ReadDivisor(divide::Segment segment, uint64_t address, int size) {
    switch (size) {
        case 1: return ReadAs<uint8_t>(segment, address);
        case 2: return ReadAs<uint16_t>(segment, address);
        case 4: return ReadAs<uint32_t>(segment, address);
        default: return ReadAs<uint64_t>(segment, address);
    }
}

// Whether this is the first division answered: one line in the log says where the game counts on it.
bool First() {
    static std::atomic<bool> told{false};
    return !told.exchange(true);
}

const char* Name(divide::Trap trap) { return trap == divide::Trap::Overflow ? "INT_MIN / -1" : "a division by zero"; }

}  // namespace

#ifdef _WIN32

namespace {

// Windows reports the two traps as two exceptions; the decoder tells them apart by the numbers, as on the other systems.
LONG CALLBACK OnDivideTrap(EXCEPTION_POINTERS* info) {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_INT_OVERFLOW) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = info->ContextRecord;
    DWORD64* const places[divide::kRegisterCount] = {&c->Rax, &c->Rcx, &c->Rdx, &c->Rbx, &c->Rsp, &c->Rbp, &c->Rsi, &c->Rdi,
                                                     &c->R8,  &c->R9,  &c->R10, &c->R11, &c->R12, &c->R13, &c->R14, &c->R15};
    uint64_t registers[divide::kRegisterCount];
    for (int i = 0; i < divide::kRegisterCount; ++i) registers[i] = *places[i];
    const DWORD64 at = c->Rip;
    uint64_t ip = at;
    const divide::Trap trap = divide::Answer(reinterpret_cast<const uint8_t*>(at), ip, registers, ReadDivisor);
    if (trap == divide::Trap::None) return EXCEPTION_CONTINUE_SEARCH;
    c->Rax = registers[divide::kRax];
    c->Rdx = registers[divide::kRdx];
    c->Rip = ip;
    if (First())   // llvm-symbolizer names the function
        Log("%s at %p (exe base %p) answered as the Mac does", Name(trap), reinterpret_cast<void*>(at),
            static_cast<void*>(GetModuleHandleW(nullptr)));
    return EXCEPTION_CONTINUE_EXECUTION;
}

}  // namespace

void DivideLikeTheMac() {
    static PVOID handler = AddVectoredExceptionHandler(1, OnDivideTrap);
    (void)handler;
}

#else

namespace {

struct sigaction gPrevious;

// Where the program is loaded: the log's addresses less this are offsets in it, which name the function (addr2line -e
// tpw_launcher on Linux; on a Mac, atos -o tpw_launcher -l <exe base> <address> takes both as they are).
const void* gProgram = nullptr;

#ifdef __APPLE__
const void* ProgramBase() { return _dyld_get_image_header(0); }
#else
extern "C" const char __executable_start[] __attribute__((weak));   // the linker's own symbol, as every ELF program has it
const void* ProgramBase() { return __executable_start; }
#endif

void OnDivideTrap(int signal, siginfo_t* info, void* context) {
    auto* uc = static_cast<ucontext_t*>(context);
#ifdef __APPLE__
    auto& s = uc->uc_mcontext->__ss;
    const uint64_t at = s.__rip;
    uint64_t registers[divide::kRegisterCount] = {s.__rax, s.__rcx, s.__rdx, s.__rbx, s.__rsp, s.__rbp, s.__rsi, s.__rdi,
                                                  s.__r8,  s.__r9,  s.__r10, s.__r11, s.__r12, s.__r13, s.__r14, s.__r15};
#else
    greg_t* g = uc->uc_mcontext.gregs;
    static const int kPlaces[divide::kRegisterCount] = {REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI,
                                                        REG_R8,  REG_R9,  REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15};
    const uint64_t at = static_cast<uint64_t>(g[REG_RIP]);
    uint64_t registers[divide::kRegisterCount];
    for (int i = 0; i < divide::kRegisterCount; ++i) registers[i] = static_cast<uint64_t>(g[kPlaces[i]]);
#endif
    // The signal's code is not asked: Linux gives both traps the same one and the Mac's is not dependable. Answer changes
    // nothing unless the instruction is a division that traps with these very numbers.
    uint64_t ip = at;
    const divide::Trap trap = divide::Answer(reinterpret_cast<const uint8_t*>(at), ip, registers, ReadDivisor);
    if (trap != divide::Trap::None) {
#ifdef __APPLE__
        s.__rax = registers[divide::kRax];
        s.__rdx = registers[divide::kRdx];
        s.__rip = ip;
#else
        g[REG_RAX] = static_cast<greg_t>(registers[divide::kRax]);
        g[REG_RDX] = static_cast<greg_t>(registers[divide::kRdx]);
        g[REG_RIP] = static_cast<greg_t>(ip);
#endif
        if (First()) {
            const int error = errno;   // the program goes on as if nothing had happened
            static char text[256];
            const int length = std::snprintf(text, sizeof text, "platform: %s at %p (exe base %p) answered as the Mac does\n",
                                             Name(trap), reinterpret_cast<void*>(at), gProgram);
            if (length > 0) {
                (void)!write(2, text, static_cast<size_t>(length));
                const int fd = LogFileDescriptor();
                if (fd >= 0) WriteScrubbed(fd, text, static_cast<size_t>(length));
            }
            errno = error;
        }
        return;
    }
    // Not a division this answers: the signal goes to whatever handled it before.
    if ((gPrevious.sa_flags & SA_SIGINFO) != 0 && gPrevious.sa_sigaction != nullptr) {
        gPrevious.sa_sigaction(signal, info, context);
        return;
    }
    if (gPrevious.sa_handler != SIG_IGN && gPrevious.sa_handler != SIG_DFL && gPrevious.sa_handler != nullptr) {
        gPrevious.sa_handler(signal);
        return;
    }
    // None did: the instruction runs again and the process ends with it, as it would have. (Not SIG_IGN, even if that was
    // there: Linux ends the process all the same, and a Mac would run the instruction for ever.)
    std::signal(signal, SIG_DFL);
}

}  // namespace

void DivideLikeTheMac() {
    static bool installed = false;
    if (installed) return;
    installed = true;
    gProgram = ProgramBase();
    struct sigaction action{};
    action.sa_sigaction = OnDivideTrap;
    action.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&action.sa_mask);
    sigaction(SIGFPE, &action, &gPrevious);
}

#endif

}  // namespace tpw

#else

namespace tpw {
void DivideLikeTheMac() {}   // AArch64 divides as the Mac does
}  // namespace tpw

#endif
