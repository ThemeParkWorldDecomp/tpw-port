// divide.h: integer division as the Mac's processors do it, on every system and processor the port runs on.
#pragma once

namespace tpw {

// For the whole process, every thread of it: x86 traps an integer division by zero and INT_MIN / -1, which ends the
// program, where AArch64 (and the PowerPC before it) answers a value and goes on, and the translation relies on that (the
// mouse's position is divided by a screen size that is 0 while a park loads). A trapped div or idiv gets AArch64's answer:
// by zero, a quotient of 0 and the dividend as the remainder; INT_MIN / -1, INT_MIN and a remainder of 0. Anything else
// that raises the same signal or exception goes on to whoever handled it before, or ends the process as it would have.
//
// On x86-64 this is a SIGFPE handler (macOS, Linux, Android) or a vectored exception handler (Windows) over the one decoder
// of divide_decode.h. On AArch64 nothing traps and this does nothing. The first call installs it, more change nothing.
void DivideLikeTheMac();

}  // namespace tpw
