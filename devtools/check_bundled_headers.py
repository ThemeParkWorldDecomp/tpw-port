#!/usr/bin/env python3
"""Every bundled library's headers are read before the system's: ctest runs this ("bundled_header_folders").

usage: python3 -I devtools/check_bundled_headers.py --compile-commands FILE --root DIR [--root DIR ...]

  --compile-commands FILE   the compile_commands.json CMake wrote for the build
  --root DIR                a folder whose headers are the build's own: the source tree and the build folder

Apple's /usr/bin/cc adds /usr/local/include to CPATH, and a Linux player may set CPATH too. The compilers search that
after the -I folders but before the -isystem and -idirafter ones, so a header of ours that is found through one of
those two is taken from /usr/local/include when another copy is there (tpw-port #142: Homebrew's FFmpeg). So no compile
command may name a folder of ours with either: in CMake, no SYSTEM on target_include_directories for a bundled library.
Folders outside the roots (the system's X11, D-Bus and so on) may be named in any way.

Exit status 0 with no findings, 1 otherwise. A file with no commands, or with none that reads a header of third_party/
through -I, is a finding too: the check would then have seen nothing.
"""
import argparse
import json
import os
import pathlib
import re
import shlex
import sys

# The options that name a folder searched after CPATH's. cl's and clang-cl's /external:I and /imsvc are the same thing.
LATE = ("-isystem", "-idirafter", "-cxx-isystem", "-imsvc", "/imsvc", "-external:I", "/external:I")
WINDOWS_WORD = re.compile(r'(?:\\"|[^\s"]|"(?:\\"|[^"])*")+')


def split(command, windows):
    """A command line's words, by the rules of the shell that runs it."""
    if not windows:
        return shlex.split(command)
    return [re.sub(r'(?<!\\)"', "", word).replace('\\"', '"') for word in WINDOWS_WORD.findall(command)]


def expand(words, directory, windows):
    """The words with every response file (@file: CMake's Makefiles on Windows name the include folders in one) read."""
    for word in words:
        path = os.path.join(directory, word[1:])
        if word.startswith("@") and os.path.isfile(path):
            yield from split(pathlib.Path(path).read_text(encoding="utf-8"), windows)
        else:
            yield word


def folders(words, options):
    """(option, folder) for each of the options in the words, whether the folder is joined to it or the next word."""
    words = iter(words)
    for word in words:
        for option in options:
            if word == option:
                yield option, next(words, "")
                break
            if word.startswith(option):
                yield option, word[len(option):].lstrip("=")
                break


def real(path):
    return os.path.normcase(os.path.realpath(path))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--compile-commands", type=pathlib.Path, required=True)
    ap.add_argument("--root", action="append", required=True)
    args = ap.parse_args()
    if not args.compile_commands.is_file():
        print("check_bundled_headers: no %s: CMake writes it with the Ninja and Makefile generators only"
              % args.compile_commands)
        return 1
    roots = [real(root) for root in args.root]
    windows = os.name == "nt"
    commands = json.loads(args.compile_commands.read_text(encoding="utf-8"))
    late = {}   # (option, folder) -> the files compiled with it
    bundled = set()
    seen = {}   # folder as written -> its real path: the same few folders are in thousands of commands
    for command in commands:
        directory = command["directory"]
        words = command.get("arguments") or split(command["command"], windows)
        words = list(expand(words, directory, windows))
        for option, folder in folders(words, LATE + ("-I", "/I")):
            key = os.path.join(directory, folder)
            path = seen.get(key) or seen.setdefault(key, real(key))
            if not any(path == root or path.startswith(root + os.sep) for root in roots):
                continue
            if option in LATE:
                late.setdefault((option, path), []).append(command["file"])
            elif os.sep + "third_party" + os.sep in path:
                bundled.add(path)
    for (option, path), files in sorted(late.items()):
        print("%s %s: %d files, such as %s: another copy in CPATH or /usr/local/include would be read first"
              % (option, path, len(files), files[0]))
    if not bundled:
        print("check_bundled_headers: no command reads a folder of third_party/ with -I, so nothing was checked")
    print("check_bundled_headers: %d commands read, %d folders of third_party/ with -I, %d findings"
          % (len(commands), len(bundled), len(late) + (not bundled)))
    return 1 if late or not bundled else 0


if __name__ == "__main__":
    sys.exit(main())
