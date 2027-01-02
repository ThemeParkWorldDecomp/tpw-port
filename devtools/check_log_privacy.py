#!/usr/bin/env python3
"""The log's rule (platform/log_file.h, platform/log_scrub.h): players send the log file and what Export logs writes in
public, so every line goes through the anonymizer. A line that is printed or put in a file of its own does not, and this
check finds the code that would do it. ctest and CI run it.

usage: python3 -I devtools/check_log_privacy.py [--root DIR] [--self-test]

  --root DIR    the tree to check (default: the one this script is in). A tpw-port clone with its submodules, or the
                monorepo.
  --self-test   checks the check itself on made-up lines, and nothing else

Every C, C++, Objective-C and Java file of platform/, launcher/, src/, include/ and mods/ is read with its comments taken
out (the tests and third_party/ left out), and these are findings:

  print    a line printed or sent to a system's log without the anonymizer: fprintf(stderr, ...), printf(), puts(),
           perror(), std::cerr, write(2, ...), SDL_Log(), NSLog(), syslog(), os_log(), OutputDebugString(),
           __android_log_print(), android.util.Log, System.out ... Use tpw::Log, tpw::LogRaw, tpw::LogRawF, tpw::LogFileF
           or tpw::PrintLine (platform/platform.h, platform/log_file.h)
  file     a file opened for writing: std::ofstream, fopen() and SDL_IOFromFile() with "w" or "a", open() with O_WRONLY,
           O_RDWR or O_APPEND, CreateFile() ... A file of text for people to send belongs in the log, or goes through
           tpw::Scrub first
  handle   the log file's own descriptor (LogFileDescriptor(), gLogFileFd) outside the log's code: a write to it that is
           not tpw::WriteScrubbed
  share    text handed out of the program: the clipboard, a share sheet, a mail, a web page's form
  private  a log call given a password, an e-mail address, a token, or an account's or a park's name (by the name of the
           variable): the anonymizer cannot know what these look like, so the line must not have them

A finding that is all right is on the list below with the reason: LINES (a file and a piece of the line) or FILES (a file
that writes data, not a log). An entry that no longer has a finding fails the check too, so the lists cannot go stale. In a
tpw-port clone, tpw-decomp/src/... and overrides/src/... are listed as src/....

What the check does not see: what a line that goes through the anonymizer says (platform/tests/log_private_tests.cpp and
log_exits_tests.cpp test that), and the installers (devtools/test_install_log_scrub.sh and .ps1). install.sh and
install.ps1 have the anonymizer's rules in their own languages; the check compares their lists of words with
platform/log_scrub.h's, which must be the same.

Exit status 0 with no findings and no stale entries, 1 otherwise.
"""
import argparse
import os
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".m", ".mm", ".inc", ".java"}
FOLDERS = ("platform/", "launcher/", "src/", "include/", "mods/")

# The log's own code: the one place that writes to the log file and to stderr.
LOG_CODE = {"platform/log_file.h", "platform/log_file.cpp", "platform/log_export.cpp"}

ON_SCREEN = "the player's own screen, no name or folder in it"
NUMBERS = "numbers and names of the game's own files: the terminal's, and through the log's rules on Windows (host_win.cpp)"
ERROR_CLASS = "the kind of error and where, not its text (AndroidFiles.where)"
WINDOW = "opens a page or a folder on the player's own computer: nothing is handed out"

# {file: ((a piece of the line, the reason), ...)}: each piece allows the lines it is in, in that file.
LINES = {
    "launcher/main.cpp": (
        ("const int fd = tpw::LogFileDescriptor();", "the crash report, written with tpw::WriteScrubbed"),
        ("WriteCrashFrames = ", "the crash frames, written with tpw::WriteFramesScrubbed"),
        ("\"usage: %s [options]", "--help"),
        ("std::printf(\"%s\\nbuild: %s\\n\"", "--version"),
        ("std::printf(\"%s (build: %s)", "--check-updates: the version"),
        ("std::printf(\"answer: ", "--check-updates: a version and a time"),
        ("std::printf(\"online server: ", "--check-updates: the public server"),
    ),
    "launcher/win/make_ico.cpp": (("\"usage: tpw_make_ico", "the build's own tool"), ("\"tpw_make_ico: %s", "the build's own tool")),
    "launcher/ui/appimage_update.cpp": (
        ("std::ofstream out(Path(file), std::ios::binary);", "the new AppImage's file, made empty (Windows, the tests only)"),
        ("\"/dev/null\", O_WRONLY", "the new AppImage's output, thrown away"),
    ),
    "launcher/ui/launcher_ui.cpp": (("SDL_OpenURL(", WINDOW),),
    "launcher/ui/launcher_ui.h": (("SDL_OpenURL(", WINDOW),),
    "launcher/android/ControlSettings.java": (("AndroidFiles.where(error)", ERROR_CLASS),),
    "launcher/android/SetupActivity.java": (
        ("AndroidFiles.where(error)", ERROR_CLASS),
        ("play: handed to game task", "the edition's id"),
        ("Intent.ACTION_VIEW", WINDOW),
    ),
    "launcher/android/ThemeParkActivity.java": (("game app: ", "the game's title"),),
    "platform/divide.cpp": (
        ("write(2, text, static_cast<size_t>(length))", "a division's address in the program: a signal handler's line"),
        ("const int fd = LogFileDescriptor();", "the same line, written with tpw::WriteScrubbed"),
    ),
    "platform/host_win.cpp": (
        ("const int file = tpw::LogFileDescriptor();", "what the program printed, written with tpw::WriteScrubbed"),
        ("if (tpw::LogFileDescriptor() < 0)", "only asks whether there is a log file"),
    ),
    "platform/log.cpp": (("gLogFileFd.load", "only asks whether there is a log file"),),
    "src/game/Ps2Characters.cpp": (("std::fprintf(stderr, \"ps2: ", NUMBERS),),
    "src/game/Script.cpp": (("DoScript: code word", NUMBERS),),
    "src/game/World.cpp": (("the park needs ride number", NUMBERS),),
    "src/game/rides/FlyingRide.cpp": (("was written by an earlier port build", NUMBERS),),
    "src/game/save/SaveLoad.cpp": (
        ("the park is cut short or damaged", NUMBERS),
        ("the park was written by an early port build", NUMBERS),
        ("the park needs ride type", NUMBERS),
        ("the park names a thing past", NUMBERS),
        ("research projects added", NUMBERS),
        ("ps1-rides: ", NUMBERS),
        ("the park's list of mods is %s", "one of two fixed words"),
        ("savedmods::Lines(record, savedmods::gMods)", "the ids of this game's own mods, and a count"),
    ),
    "src/game/save/heldpark.cpp": (("std::fprintf(stderr, \"port: %s%s", "the rides and mods a park needs: names of the game's and the mods' own"),),
    "src/game/ui/MessageCentre.cpp": (("message type %d has", NUMBERS),),
    "src/game/ui/Postcard.cpp": (("kCantOpen, path", "the original's line, a path inside the game's folder, as the Mac wrote it"),),
    "src/game/ui/ui_onlineOutbox.cpp": (
        ("can't open the mail's picture", ON_SCREEN),
        ("can't open %s", "the original's line, not in the port's build (TPW_PORT_FIX logprivacy)"),
    ),
}

ORIGINAL = "the original game's own data file"
UNUSED = "the original's own file writer, which nothing calls"

# {file: the reason}: files that open files for writing. Everything else about them (a print, the log's descriptor) counts.
FILES = {
    "launcher/app_bundle.cpp": "the application's own Info.plist and program",
    "launcher/asset_packs.cpp": "an unpacked asset pack and its stamp",
    "launcher/installed_icon.cpp": "the installed application's icon",
    "launcher/android/SaveArchive.java": "the saves' zip and the saves unpacked from one",
    "launcher/ui/game_settings.cpp": "the game's settings files and their lock",
    "launcher/ui/unofficial_language.cpp": "a language pack's files and its inventory",
    "platform/online_ftp.cpp": "a downloaded park",
    "platform/registry.cpp": "the game's settings (the registry's stand-in)",
    "platform/sound_device.cpp": "TPW_SOUND_CAPTURE: a developer's sound capture and its times, numbers only",
    "src/bullfrog/LbLog.cpp": UNUSED,
    "src/engine/TextureCache.cpp": ORIGINAL,
    "src/engine/tb_capture.cpp": "a picture of the screen",
    "src/engine/tb_init.cpp": "detect.txt, " + UNUSED,
    "src/game/online/email.cpp": ORIGINAL + ": the outbox and the address book",
    "src/game/park/TPHField.cpp": ORIGINAL,
}

PRINTS = re.compile(r"\b(?:fprintf|vfprintf|fputs|fputc|fwrite|putc)\s*\([^;]*?\b(?:stderr|stdout)\b|"
                    r"(?<![\w.>])(?:std::)?(?:printf|vprintf|puts|putchar|perror|psignal)\s*\(|"
                    r"\bstd::(?:cerr|cout|clog|wcerr|wcout)\b|(?<![\w.])_?write\s*\(\s*[12]\s*,|"
                    r"\bSDL_Log\w*\s*\(|\bNSLog\s*\(|\bos_log\w*\s*\(|(?<!\w)v?syslog\s*\(|\bOutputDebugString\w*\s*\(|"
                    r"\b__android_log_\w+\s*\(|\bLog\.(?:v|d|i|w|e|wtf)\s*\(|\bSystem\.(?:out|err)\b|\.printStackTrace\s*\(|"
                    r"\bbacktrace_symbols_fd\b")
FILE_WRITES = re.compile(r"\b(?:std::)?(?:ofstream|fstream|basic_ofstream)\b(?!\s*>)|"
                         r"\b(?:fopen|_wfopen|freopen|_wfreopen|SDL_IOFromFile|fdopen)\s*\([^;]*?L?\"(?:[wa]b?\+?b?|r\+b?|rb\+)\"|"
                         r"\bO_(?:WRONLY|RDWR|APPEND)\b|\bCreateFile[AW]?\s*\([^;]*?GENERIC_WRITE|"
                         r"\bnew\s+(?:FileWriter|FileOutputStream|PrintWriter)\b|\bFiles\.(?:write|writeString|newOutputStream|newBufferedWriter)\s*\(")
HANDLES = re.compile(r"\b(?:LogFileDescriptor|gLogFileFd)\b")
SHARES = re.compile(r"\bSDL_SetClipboard\w+\s*\(|\bSetClipboardData\s*\(|\bNSPasteboard\b|\bClipboardManager\b|\bACTION_SEND\w*\b|"
                    r"\"mailto:|\bSDL_OpenURL\s*\(|\bShellExecute\w*\s*\(|\bACTION_VIEW\b")
KINDS = (("print", PRINTS), ("file", FILE_WRITES), ("handle", HANDLES), ("share", SHARES))
LOG_CALLS = re.compile(r"(?<![\w.>])(?:tpw::)?(?:Log|LogLine|LogRaw|LogRawF|LogFileF|LogToFile|PrintLine|Note|UDebug)\s*\(")
PRIVATE = re.compile(r"passw|e_?mail|token|secret|cookie|log_?in_?name|account|user_?name|nick_?name|park_?name|save_?name|chat_?text",
                     re.I)


def strip_comments(text):
    """text with its comments blanked (newlines kept, so line numbers hold) and its strings and characters kept."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == "/" and text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif c == "/" and text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("\n" * text.count("\n", i, j))
            i = j
        elif c == '"' or (c == "'" and not (i and (text[i - 1].isalnum() or text[i - 1] == "_"))):
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


STRING = re.compile(r'"(?:[^"\\\n]|\\.)*"')


def call_text(code, start):
    """From start (just past a call's opening bracket) to its closing one, the strings taken out."""
    rest = STRING.sub('""', code[start:start + 4000])
    depth = 1
    for i, c in enumerate(rest):
        depth += (c == "(") - (c == ")")
        if depth == 0:
            return rest[:i]
    return rest


def normalized(rel):
    """A tpw-port path as the monorepo has it: tpw-decomp/src/x and overrides/src/x are src/x."""
    for prefix in ("tpw-decomp/", "overrides/"):
        if rel.startswith(prefix):
            return rel[len(prefix):]
    return rel


def is_test(rel):
    return "/tests/" in rel or "/test/" in rel or os.path.basename(rel).endswith(("_test.cpp", "_tests.cpp"))


def sources(root):
    for top, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if d not in (".git", "third_party") and not d.startswith("build")
                         and not os.path.exists(os.path.join(top, d, "CMakeCache.txt")))
        for name in sorted(files):
            if os.path.splitext(name)[1].lower() in SOURCE_SUFFIXES:
                yield pathlib.Path(top, name)


def findings(text):
    """(line, kind, the line's text and the next two's) for each finding, in line order."""
    code, lines, found = strip_comments(text), text.split("\n"), []

    def add(at, kind):
        line = code.count("\n", 0, at) + 1
        found.append((line, kind, " ".join(x.strip() for x in lines[line - 1:line + 2])[:300]))

    for kind, pattern in KINDS:
        for m in pattern.finditer(code):
            add(m.start(), kind)
    for m in LOG_CALLS.finditer(code):
        if PRIVATE.search(call_text(code, m.end())):
            add(m.start(), "private")
    return sorted(set(found))


def word_lists(root):
    """What is wrong with the installers' lists of words: each must have platform/log_scrub.h's."""
    def block(text, pattern, what):
        found = re.search(pattern, text, re.S)
        if not found:
            raise SystemExit("check_log_privacy: no list %s: fix the pattern in word_lists()" % what)
        return found.group(1)

    if not (root / "install.sh").is_file():
        return []   # tpw-decomp has no installers
    texts = {}
    for name in ("platform/log_scrub.h", "install.sh", "install.ps1"):
        path = root / name
        if not path.is_file():
            path = root / "tpw-decomp" / name   # where a tpw-port clone has the header
        if not path.is_file():
            raise SystemExit("check_log_privacy: %s is not there" % name)
        texts[name] = path.read_text(encoding="utf-8")
    lists = (("kFolders", "FOLDERS", "folders"), ("kOrdinary", "ORDINARY", "ordinary"), ("kWords", "NOHOST", "noHost"))
    bad = []
    for in_h, in_sh, in_ps1 in lists:
        want = set(re.findall(r'"([^"]*)"', block(texts["platform/log_scrub.h"], r"\b%s\[\] = \{(.*?)\};" % in_h, in_h)))
        sh = set(block(texts["install.sh"], r'\bwords\("([^"]*)", %s\)' % in_sh, in_sh).split())
        sh |= set(re.findall(r'\b%s\["([^"]*)"\] = 1' % in_sh, texts["install.sh"]))
        line = block(texts["install.ps1"], r"\$%s = ([^\n]*)" % in_ps1, in_ps1)
        ps1 = set(re.search(r"'([^']*)'\.Split", line).group(1).split()) | set(re.findall(r"\+ '([^']*)'", line))
        for name, got in (("install.sh", sh), ("install.ps1", ps1)):
            if got != want:
                bad.append("%s: its list %s is not platform/log_scrub.h's %s: %s"
                           % (name, in_sh if name == "install.sh" else "$" + in_ps1, in_h, " ".join(sorted(got ^ want))))
    return bad


def self_test():
    wrong = 0
    for kind, line in (
            ("print", 'fprintf(stderr, "x %s\\n", path);'), ("print", 'std::fprintf(stderr, "x");'), ("print", 'printf("x");'),
            ("print", 'std::puts("x");'), ("print", 'perror("open");'), ("print", 'std::cerr << path;'),
            ("print", 'SDL_Log("x %s", path);'), ("print", 'SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "x");'),
            ("print", 'NSLog(@"x %@", path);'), ("print", 'write(2, text, length);'), ("print", '(void)!write(2, text, 3);'),
            ("print", 'std::fwrite(line.data(), 1, line.size(), stderr);'), ("print", 'std::fputs(text.c_str(), stderr);'),
            ("print", 'Log.e("TPW", "x", error);'), ("print", 'OutputDebugStringA(text);'), ("print", 'fprintf(\n  stderr, "x");'),
            ("file", 'std::ofstream out(path);'), ("file", 'FILE* f = std::fopen(name, "wb");'), ("file", 'fopen(name, "a")'),
            ("file", 'SDL_IOFromFile(path, "w")'), ("file", 'open(path, O_WRONLY | O_CREAT, 0644)'),
            ("handle", 'write(tpw::LogFileDescriptor(), text, length);'), ("share", 'SDL_SetClipboardText(text);'),
            ("private", 'tpw::Log("online: %s", account.c_str());'), ("private", 'tpw::LogRawF("x %d %s", 1, f(user.password));'),
            ("private", 'Note(s, "to " + request.email);'),
            ("", 'tpw::Log("online: the password was refused");'), ("", '// fprintf(stderr, "x");'), ("", 'std::snprintf(a, b, "x");'),
            ("", 'std::ifstream in(path);'), ("", 'fopen(name, "rb")'), ("", 'std::fprintf(file, "x");'),
            ("", 'tpw::PrintLine("", text);'), ("", 'std::fwrite(data, 1, size, file);')):
        kinds = {k for _, k, _ in findings(line)}
        if kinds != ({kind} if kind else set()):
            print("self-test: %r gives %s, not %s" % (line, sorted(kinds), kind or "nothing"))
            wrong += 1
    print("check_log_privacy: self-test, %d wrong" % wrong)
    return 1 if wrong else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", default=str(HERE.parent))
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    root = pathlib.Path(args.root).resolve()

    scanned, bad, used = 0, [], set()
    for path in sources(root):
        rel = path.relative_to(root).as_posix()
        key = normalized(rel)
        if not key.startswith(FOLDERS) or key in LOG_CODE or is_test(key):
            continue
        scanned += 1
        for line, kind, shown in findings(path.read_text(encoding="utf-8", errors="replace")):
            if kind == "file" and key in FILES:
                used.add(key)
                continue
            piece = next((p for p, _ in LINES.get(key, ()) if p in shown), None)
            if piece is None:
                bad.append("%s:%d: %s: %s" % (rel, line, kind, shown[:120]))
            else:
                used.add((key, piece))

    stale = sorted(k for k in FILES if k not in used)
    stale += sorted("%s (%s)" % (k, p) for k, pieces in LINES.items() for p, _ in pieces if (k, p) not in used)
    lists = word_lists(root)
    for line in bad + lists:
        print(line)
    for key in stale:
        print("%s: listed in devtools/check_log_privacy.py but has no finding any more: take it off the list" % key)
    if bad:
        print("\nPlayers send the log in public. Write the line with tpw::Log, tpw::LogRaw, tpw::LogRawF, tpw::LogFileF or "
              "tpw::PrintLine, without the names the player gave; or, for a file that is not a log, add it to FILES in "
              "devtools/check_log_privacy.py with the reason.")
    print("check_log_privacy: %d files read, %d findings, %d entries used, %d stale entries"
          % (scanned, len(bad) + len(lists), len(used), len(stale)))
    return 1 if bad or stale or lists else 0


if __name__ == "__main__":
    sys.exit(main())
