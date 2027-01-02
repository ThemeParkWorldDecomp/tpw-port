// divide_decode.h: the x86's div and idiv, read and answered as the Mac's processors would (platform/divide.h says why and
// platform/divide.cpp calls it where a system reports the trap). Nothing here is tied to a system or a processor: it works
// on a copy of the registers and on the instruction's bytes, so its tests (platform/tests/divide_tests.cpp) run everywhere.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace tpw::divide {

// The general registers in the instruction's own numbering: rax, rcx, rdx, rbx, rsp, rbp, rsi, rdi, r8 to r15.
enum { kRax = 0, kRdx = 2, kRegisterCount = 16 };

// What a memory operand's address is counted from: nothing (every segment but fs and gs starts at 0 in 64-bit code), or
// the thread's own block, which a compiler reads a thread_local divisor from.
enum class Segment { None, Fs, Gs };

// Reads `size` bytes (1, 2, 4 or 8), zero-extended.
using ReadMemory = uint64_t (*)(Segment segment, uint64_t address, int size);

// Why a division trapped, and so what was answered.
enum class Trap {
    None,       // not a division that traps: nothing was changed
    ByZero,     // quotient 0, remainder the dividend
    Overflow,   // the smallest number / -1: quotient that number, remainder 0
};

struct Instruction {
    size_t length = 0;
    int size = 4;              // the divisor's, in bytes; the dividend has twice as many
    bool isSigned = false;     // idiv
    uint64_t divisor = 0;      // zero-extended
};

// The div or idiv (F6 or F7, /6 or /7) at `code`, which stands at address `ip`. False when it is not one. The processor read
// the divisor before it trapped, so memory the instruction names can be read.
inline bool Decode(const uint8_t* code, uint64_t ip, const uint64_t (&registers)[kRegisterCount], ReadMemory read, Instruction& out) {
    size_t i = 0;
    bool wide16 = false, address32 = false;
    Segment segment = Segment::None;
    for (;; ++i) {   // the legacy prefixes
        const uint8_t b = code[i];
        if (b == 0x66) wide16 = true;
        else if (b == 0x67) address32 = true;
        else if (b == 0x64) segment = Segment::Fs;
        else if (b == 0x65) segment = Segment::Gs;
        else if (b != 0xF2 && b != 0xF3 && b != 0x2E && b != 0x36 && b != 0x3E && b != 0x26) break;
        if (i == 4) return false;
    }
    uint8_t rex = 0;
    if ((code[i] & 0xF0) == 0x40) rex = code[i++];
    const uint8_t opcode = code[i++];
    if (opcode != 0xF6 && opcode != 0xF7) return false;
    const uint8_t modrm = code[i++];
    const int mod = modrm >> 6, operation = (modrm >> 3) & 7, rm = modrm & 7;
    if (operation != 6 && operation != 7) return false;
    out.isSigned = operation == 7;
    out.size = opcode == 0xF6 ? 1 : (rex & 8) != 0 ? 8 : wide16 ? 2 : 4;   // REX.W is over 66
    const int highBase = (rex & 1) << 3, highIndex = (rex & 2) << 2;
    if (mod == 3) {
        uint64_t value = registers[rm | highBase];
        if (out.size == 1 && rex == 0 && rm >= 4) value = registers[rm - 4] >> 8;   // ah, ch, dh, bh
        out.divisor = out.size == 8 ? value : value & ((uint64_t(1) << (out.size * 8)) - 1);
        out.length = i;
        return true;
    }
    const auto displacement32 = [&] {
        int32_t value = 0;
        std::memcpy(&value, code + i, sizeof value);
        i += sizeof value;
        return static_cast<uint64_t>(static_cast<int64_t>(value));
    };
    uint64_t address = 0;
    bool fromNext = false;
    if (rm == 4) {   // a SIB byte: base + index * scale, either of them left out
        const uint8_t sib = code[i++];
        const int index = ((sib >> 3) & 7) | highIndex;
        if (index != 4) address = registers[index] << (sib >> 6);
        if ((sib & 7) == 5 && mod == 0) address += displacement32();
        else address += registers[(sib & 7) | highBase];
    } else if (rm == 5 && mod == 0) {
        address = displacement32();
        fromNext = true;   // from the next instruction's address
    } else {
        address = registers[rm | highBase];
    }
    if (mod == 1) address += static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(code[i++])));
    if (mod == 2) address += displacement32();
    if (fromNext) address += ip + i;
    if (address32) address &= 0xFFFFFFFF;
    out.length = i;
    out.divisor = read(segment, address, out.size);
    return true;
}

// Answers the instruction at `ip` when it is a division that traps: the registers get what the Mac's processor would have
// left (the parts of rax and rdx that the instruction does not write keep theirs) and ip goes to the next instruction.
// A quotient that is too large for any other reason (no C division makes one: its dividend is as wide as its divisor) has
// no answer on the Mac to give, and is left alone with every other instruction.
inline Trap Answer(const uint8_t* code, uint64_t& ip, uint64_t (&registers)[kRegisterCount], ReadMemory read) {
    Instruction instruction;
    if (!Decode(code, ip, registers, read, instruction)) return Trap::None;
    const int bits = instruction.size * 8;
    const uint64_t mask = ~uint64_t(0) >> (64 - bits);
    uint64_t& rax = registers[kRax];
    uint64_t& rdx = registers[kRdx];
    const uint64_t low = rax & mask;
    const uint64_t high = (instruction.size == 1 ? rax >> 8 : rdx) & mask;   // the dividend's upper half: ah, or rdx's
    Trap trap = Trap::ByZero;
    if (instruction.divisor != 0) {
        const bool smallestByMinusOne =
            instruction.isSigned && instruction.divisor == mask && high == mask && low == uint64_t(1) << (bits - 1);
        if (!smallestByMinusOne) return Trap::None;
        trap = Trap::Overflow;
    }
    const uint64_t quotient = trap == Trap::Overflow ? low : 0;
    const uint64_t remainder = trap == Trap::Overflow ? 0 : low;
    if (instruction.size == 1) {
        rax = (rax & ~uint64_t(0xFFFF)) | quotient | remainder << 8;
    } else {
        const uint64_t kept = instruction.size == 2 ? ~mask : 0;   // a 32-bit result clears the upper half
        rax = (rax & kept) | quotient;
        rdx = (rdx & kept) | remainder;
    }
    ip += instruction.length;
    return trap;
}

}  // namespace tpw::divide
