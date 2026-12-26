#!/usr/bin/env python3
"""The launcher tells macOS not to reopen windows before anything can start the application: ctest runs this
("window_state_first").

usage: python3 -I devtools/check_window_state.py [--root DIR]

  --root DIR   the tree to check (default: the one this script is in)

tpw::launcher::IgnoreSavedWindowState (launcher/window_state.h) only helps when it runs before SDL's video makes the
NSApplication. launcher/main.cpp is read with its comments taken out: LauncherMain, which every run with a window goes
through, must call it exactly once, as a statement of its own at the function's top level (in no #if and no block), before
its first use of SDL and before it reads its arguments (what they ask for can start SDL), and main() must start no SDL
subsystem before LauncherMain. Exit status 0 with no findings, 1 otherwise.
"""
import argparse
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent

CALL = re.compile(r"\bIgnoreSavedWindowState\s*\(\s*\)")
FIRST_USE = re.compile(r"\bSDL_\w+|\bargv\b")
SDL_START = re.compile(r"\bSDL_(?:Init|InitSubSystem|CreateWindow\w*|PumpEvents|PollEvent|WaitEvent\w*|ShowMessageBox|ShowSimpleMessageBox)\s*\(")
# Strings and character literals are blanked too, so that a brace or a name inside one counts for nothing.
TOKENS = re.compile(r"\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'|//[^\n]*|/\*.*?\*/", re.S)


def code_only(text):
    # The newlines stay, so that the line numbers do.
    return TOKENS.sub(lambda m: re.sub(r"[^\n]", " ", m.group()), text)


def body(code, signature):
    """(start, end) of the body of the function SIGNATURE matches, or None."""
    head = re.search(signature + r"[^;{]*\{", code)
    if not head:
        return None
    depth, at = 1, head.end()
    while at < len(code) and depth:
        depth += {"{": 1, "}": -1}.get(code[at], 0)
        at += 1
    return head.end(), at - 1


def main():
    parser = argparse.ArgumentParser(add_help=True)
    parser.add_argument("--root", type=pathlib.Path, default=HERE.parent)
    args = parser.parse_args()
    code = code_only((args.root / "launcher/main.cpp").read_text(encoding="utf-8", errors="replace"))
    findings = []

    def finding(at, what):
        findings.append("launcher/main.cpp:%d: %s" % (code.count("\n", 0, at) + 1, what))

    launcher = body(code, r"\bint\s+LauncherMain\s*\(")
    program = body(code, r"\bint\s+main\s*\(")
    if launcher is None or program is None:
        finding(0, "no LauncherMain or no main: this check needs to learn the new start")
    else:
        start, end = launcher
        calls = list(CALL.finditer(code, start, end))
        if len(calls) != 1:
            finding(start, "LauncherMain calls IgnoreSavedWindowState() %d times, not once" % len(calls))
        else:
            at = calls[0].start()
            before = code[start:at]
            if before.count("{") != before.count("}"):
                finding(at, "IgnoreSavedWindowState() is inside a block: it must run on every start")
            if len(re.findall(r"^[ \t]*#[ \t]*if", before, re.M)) != len(re.findall(r"^[ \t]*#[ \t]*endif", before, re.M)):
                finding(at, "IgnoreSavedWindowState() is inside an #if: it must be in every build")
            first = FIRST_USE.search(code, start, end)
            if first and first.start() < at:
                finding(first.start(), "%s comes before IgnoreSavedWindowState()" % first.group())
        inner = re.search(r"\bLauncherMain\s*\(", code[program[0]:program[1]])
        if inner is None:
            finding(program[0], "main does not call LauncherMain: this check needs to learn the new start")
        else:
            early = SDL_START.search(code, program[0], program[0] + inner.start())
            if early:
                finding(early.start(), "main starts SDL before LauncherMain calls IgnoreSavedWindowState()")
    for line in findings:
        print(line)
    if findings:
        print("%d finding(s)" % len(findings))
        return 1
    print("LauncherMain calls IgnoreSavedWindowState() once, before its arguments and SDL")
    return 0


if __name__ == "__main__":
    sys.exit(main())
