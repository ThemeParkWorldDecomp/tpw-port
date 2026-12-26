// window_state.h: macOS does not try to reopen this program's windows after a crash.
#pragma once

namespace tpw::launcher {

// A Mac program that ended in a crash is asked about at its next start: "... unexpectedly quit while reopening windows. Do
// you want to try to reopen its windows again?". The system asks in the first event pump, in a panel that waits for an
// answer before the launcher or the game has a window, and it asks again at every start until one ends well. Neither
// program saves windows for the system, so the answer changes nothing.
//
// This registers ApplePersistenceIgnoreState = YES for this process, which turns the question off. It is a registered
// default (NSUserDefaults registerDefaults:), held in memory only: nothing is written to the player's preferences, and a
// value the player wrote themselves still wins. Call it before anything makes the NSApplication (SDL's video does). SDL
// registers the same key, but only once the application has finished launching, which is after the question
// (notes/window-frame.md).
//
// Returns the line for the log, or nullptr on a system with no such question (Linux, Windows, Android), where it does
// nothing. It logs nothing itself, so that a test links this file alone.
const char* IgnoreSavedWindowState();

}  // namespace tpw::launcher
