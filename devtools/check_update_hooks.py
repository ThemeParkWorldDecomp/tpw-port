#!/usr/bin/env python3
"""The launcher given to players cannot be pointed at another update server: ctest runs this ("update_test_hooks").

usage: python3 -I devtools/check_update_hooks.py [--root DIR] [--program FILE --hooks on|off]

  --root DIR      the tree to check (default: the one this script is in)
  --program FILE  a built tpw_launcher
  --hooks on|off  whether that build was made with the CMake option TPW_UPDATE_TEST_HOOKS

The updater's tests answer in GitHub's place through TPW_NET_CURL, which launcher/net/net.cpp reads only in a build with
the option TPW_UPDATE_TEST_HOOKS. Checked here:

  1. the option is off by default, and net.cpp reads TPW_NET_CURL only inside "#ifdef TPW_UPDATE_TEST_HOOKS";
  2. nothing that builds a launcher for players (the release's workflow, the Makefile, the installers, build.cmd, the
     Flatpak, the AppImage) names the option;
  3. the program holds the text TPW_NET_CURL exactly when it was built with the option. The release's own workflow runs
     ctest on the very program it packs, so a release with the hook in it fails there.

Exit status 0 with no findings, 1 otherwise.
"""
import argparse
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
OPTION = "TPW_UPDATE_TEST_HOOKS"
HOOK = "TPW_NET_CURL"
FOR_PLAYERS = ("Makefile", "install.sh", "install.ps1", "build.cmd", "run.cmd", "devtools/win/build.ps1",
               "devtools/flatpak.sh", "devtools/appimage.sh", ".github/workflows/release.yml",
               ".github/workflows/build.yml")


def read(path):
    return path.read_text(encoding="utf-8", errors="replace")


def hook_outside(text):
    """The numbers of the lines that name the hook in code outside the option's #ifdef."""
    lines, stack = [], []
    for number, line in enumerate(text.splitlines(), 1):
        directive = re.match(r"\s*#\s*(ifdef|ifndef|if|else|elif|endif)\b\s*(\w*)", line)
        if directive:
            word, name = directive.groups()
            if word in ("ifdef", "ifndef", "if"):
                stack.append(word == "ifdef" and name == OPTION)
            elif word == "endif" and stack:
                stack.pop()
            elif stack:
                stack[-1] = False
        elif HOOK in line.split("//")[0] and not any(stack):
            lines.append(number)
    return lines


def main():
    parser = argparse.ArgumentParser(add_help=True)
    parser.add_argument("--root", type=pathlib.Path, default=HERE.parent)
    parser.add_argument("--program", type=pathlib.Path)
    parser.add_argument("--hooks", choices=("on", "off"), default="off")
    args = parser.parse_args()
    findings = []

    cmake = read(args.root / "CMakeLists.txt")
    options = re.findall(r"^\s*option\(\s*%s\s+\"[^\"]*\"\s+(\w+)\s*\)" % OPTION, cmake, re.M)
    if options != ["OFF"]:
        findings.append("CMakeLists.txt: %s must be one option that is OFF by default (found %s)" % (OPTION, options))
    if re.search(r"set\s*\(\s*%s\b" % OPTION, cmake):
        findings.append("CMakeLists.txt: sets %s" % OPTION)
    readers = 0
    for path in sorted((args.root / "launcher").rglob("*")):
        if path.suffix not in (".cpp", ".h", ".mm", ".c") or "tests" in path.parts:
            continue
        text = read(path)
        name = path.relative_to(args.root).as_posix()
        for number in hook_outside(text):
            findings.append("%s:%d: reads %s in every build" % (name, number, HOOK))
        readers += len(re.findall(r'"%s"' % HOOK, text))
    if readers != 1:
        findings.append("launcher: %d places read %s (one expected, in net.cpp)" % (readers, HOOK))
    for name in FOR_PLAYERS:
        path = args.root / name
        if not path.is_file():
            findings.append("%s: not there: this check needs to learn what builds a launcher now" % name)
        elif OPTION in read(path):
            findings.append("%s: names %s, which no launcher for players may be built with" % (name, OPTION))

    if args.program is not None:
        there = HOOK.encode() in args.program.read_bytes()
        if there and args.hooks == "off":
            findings.append("%s: holds %s: this launcher can be pointed at another server" % (args.program.name, HOOK))
        if not there and args.hooks == "on":
            findings.append("%s: built with the test hooks, but %s is not in it" % (args.program.name, HOOK))

    for finding in findings:
        print(finding)
    print("%d findings" % len(findings))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
