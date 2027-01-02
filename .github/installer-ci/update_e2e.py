#!/usr/bin/env python3
"""The launcher's "Update and Relaunch", from the press to the new version's window, with the real launcher.

Every case installs a version with the real install script, starts the real launcher from the install, presses its button
(scripted clicks in its own window: the code a player's press runs) and looks at what is left: the old launcher closed by
itself, the new one opened by itself, exactly one, from DIR/build, of the right version, the version before kept in
build-prev, and every file of the player as it was. The edge cases break one thing each: the network, the disk, a file
held open, a power cut, a second launcher, and so on.

    update_e2e.py build --store DIR [VERSION...]      build the launchers the cases use (from this checkout)
    update_e2e.py --store DIR --work DIR [CASE...]    run the cases (all of them without a name)
    update_e2e.py --list                              the cases

What stands in for the internet: a server of this script on 127.0.0.1. It answers as GitHub does for the newest release,
online.txt and the git repository, and nothing else is asked (the launchers' curl is a small wrapper that sends github.com
to it, TPW_NET_CURL; the install script's repository is TPW_INSTALL_REPO). Both settings exist only in a launcher built
with TPW_UPDATE_TEST_HOOKS, which no release is (devtools/check_update_hooks.py): `build` turns it on in its own checkout.
What stands in for the compiler: each release of that repository has a small build that copies the launcher `build` made,
so a case takes seconds. Everything else is the product: the launcher, install.sh or install.ps1, git, the switch.

It starts real windows and ends programs, so it runs on a CI runner only (GITHUB_ACTIONS). Python 3.9 or newer, nothing
to install.
"""
import argparse
import ctypes
import faulthandler
import hashlib
import http.server
import os
import random
import re
import shutil
import signal
import subprocess
import sys
import threading
import time
import traceback
from pathlib import Path

MAC = sys.platform == "darwin"
WIN = os.name == "nt"
LINUX = not MAC and not WIN
ARM_WINDOWS = WIN and os.environ.get("RUNNER_ARCH") == "ARM64"   # the launcher is an Intel program there, and emulated
HERE = Path(__file__).resolve().parent
TOP = HERE.parent.parent

A, DEV, B, C = "90.0.1", "90.0.2-dev", "90.0.2", "90.0.10"   # C is newer than B as a number, older as text
SLUG = "ThemeParkWorldDecomp/tpw-port"
PROGRAM = "tpw_launcher.exe" if WIN else "tpw_launcher"
SCRIPT = "install.ps1" if WIN else "install.sh"
DATA_NAME = "STP-TPW Launcher"
DIR_NAME = "STP-TPW-Launcher"
PRESS = "880,100"        # "Update and Relaunch" in a 1000x720 window (0.7.0 and newer)
PRESS_OLD = "940,100"    # "Update", then "Restart to update" (up to 0.6.6)
SWITCH_SECONDS = 300     # from the press to the old launcher's end, the stand-in build in between


class Bad(Exception):
    """A case's failure: what a person reads first."""


class Skip(Exception):
    """A case this machine cannot run, and why."""


def say(text):
    print(text, flush=True)


def wait_for(what, check, seconds, every=0.1):
    """check()'s first true answer; Bad(what) after so many seconds."""
    end = time.monotonic() + seconds
    while True:
        got = check()
        if got:
            return got
        if time.monotonic() > end:
            raise Bad(f"{what}: not within {seconds} seconds")
        time.sleep(every)


def run(args, **more):
    more.setdefault("stdin", subprocess.DEVNULL)
    more.setdefault("stdout", subprocess.PIPE)
    more.setdefault("stderr", subprocess.STDOUT)
    done = subprocess.run([str(a) for a in args], **more)
    done.text = (done.stdout or b"").decode("utf-8", "replace")
    return done


def sha(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def snapshot(folder):
    """Every file under folder, by its name in it."""
    return {p.relative_to(folder).as_posix(): sha(p) for p in sorted(Path(folder).rglob("*")) if p.is_file()}


def read(path):
    try:
        return Path(path).read_text("utf-8-sig", "replace")
    except OSError:
        return ""


def info(folder):
    """install-info.txt of a build folder, as a dictionary (empty when there is none)."""
    return dict(line.split("=", 1) for line in read(Path(folder) / "install-info.txt").splitlines() if "=" in line)


def remove_tree(path):
    def again(function, name, _):
        try:
            os.chmod(name, 0o700)
            os.chmod(os.path.dirname(name), 0o700)
            function(name)
        except OSError:
            pass
    for _ in range(10):
        shutil.rmtree(path, onerror=again)
        if not os.path.exists(path):
            return
        time.sleep(0.5)


# ---- processes and windows

if WIN:
    from ctypes import wintypes
    K32 = ctypes.WinDLL("kernel32", use_last_error=True)
    U32 = ctypes.WinDLL("user32", use_last_error=True)
    K32.OpenProcess.restype = wintypes.HANDLE
    K32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    K32.CloseHandle.argtypes = [wintypes.HANDLE]
    K32.K32EnumProcesses.argtypes = [ctypes.POINTER(wintypes.DWORD), wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    K32.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR,
                                               ctypes.POINTER(wintypes.DWORD)]
    WindowCallback = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    U32.EnumWindows.argtypes = [WindowCallback, wintypes.LPARAM]
    U32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    U32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    U32.IsWindowVisible.argtypes = [wintypes.HWND]
    U32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
elif MAC:
    LIBPROC = ctypes.CDLL("/usr/lib/libproc.dylib", use_errno=True)


def processes():
    """(pid, the program's file) of every process this user may ask about; on Windows without those that have ended and
    are only kept because somebody still holds a handle to them."""
    found = []
    if LINUX:
        for name in os.listdir("/proc"):
            if name.isdigit():
                try:
                    found.append((int(name), os.readlink(f"/proc/{name}/exe")))
                except OSError:
                    pass
    elif MAC:
        room = LIBPROC.proc_listallpids(None, 0) + 200
        pids = (ctypes.c_int * room)()
        count = LIBPROC.proc_listallpids(pids, ctypes.sizeof(pids))
        text = ctypes.create_string_buffer(4096)
        for pid in pids[:count]:
            if pid > 0 and LIBPROC.proc_pidpath(pid, text, 4096) > 0:
                found.append((pid, os.fsdecode(text.value)))
    else:
        pids = (wintypes.DWORD * 8192)()
        used = wintypes.DWORD()
        K32.K32EnumProcesses(pids, ctypes.sizeof(pids), ctypes.byref(used))
        for pid in pids[:used.value // ctypes.sizeof(wintypes.DWORD)]:
            handle = K32.OpenProcess(0x1000, False, pid)   # PROCESS_QUERY_LIMITED_INFORMATION
            if not handle:
                continue
            text = ctypes.create_unicode_buffer(4096)
            size, code = wintypes.DWORD(4096), wintypes.DWORD()
            ended = K32.GetExitCodeProcess(handle, ctypes.byref(code)) and code.value != 259   # STILL_ACTIVE
            if not ended and K32.QueryFullProcessImageNameW(handle, 0, text, ctypes.byref(size)):
                found.append((pid, text.value))
            K32.CloseHandle(handle)
    return found


def inside(path, folder):
    path, folder = os.path.normcase(path), os.path.normcase(folder)
    return path.startswith(folder.rstrip(os.sep) + os.sep)


def win_windows(pid):
    """The visible windows of a process on Windows that have a title."""
    found = []

    @WindowCallback
    def each(window, _):
        owner = wintypes.DWORD()
        U32.GetWindowThreadProcessId(window, ctypes.byref(owner))
        if owner.value == pid and U32.IsWindowVisible(window):
            title = ctypes.create_unicode_buffer(300)
            if U32.GetWindowTextW(window, title, 300):
                found.append((window, title.value))
        return True
    U32.EnumWindows(each, 0)
    return found


def mac_window_owners():
    """The owner's pid of every ordinary window on a Mac's screen."""
    cf = ctypes.CDLL("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
    cg = ctypes.CDLL("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics")
    pointer = ctypes.c_void_p
    cg.CGWindowListCopyWindowInfo.restype = pointer
    cg.CGWindowListCopyWindowInfo.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
    cf.CFArrayGetCount.restype = ctypes.c_long
    cf.CFArrayGetCount.argtypes = [pointer]
    cf.CFArrayGetValueAtIndex.restype = pointer
    cf.CFArrayGetValueAtIndex.argtypes = [pointer, ctypes.c_long]
    cf.CFDictionaryGetValue.restype = pointer
    cf.CFDictionaryGetValue.argtypes = [pointer, pointer]
    cf.CFNumberGetValue.argtypes = [pointer, ctypes.c_int, pointer]
    cf.CFRelease.argtypes = [pointer]

    def number(entry, key):
        value = cf.CFDictionaryGetValue(entry, pointer.in_dll(cg, key))
        out = ctypes.c_int64(-1)
        if value:
            cf.CFNumberGetValue(value, 4, ctypes.byref(out))   # kCFNumberSInt64Type
        return out.value
    windows = cg.CGWindowListCopyWindowInfo(1 | 16, 0)   # on the screen, without the desktop's own
    if not windows:
        return None
    owners = []
    for i in range(cf.CFArrayGetCount(windows)):
        entry = cf.CFArrayGetValueAtIndex(windows, i)
        if number(entry, "kCGWindowLayer") == 0:
            owners.append(number(entry, "kCGWindowOwnerPID"))
    cf.CFRelease(windows)
    return owners


def launcher_windows(pids, version):
    """How many launcher windows the screen shows; None when this machine cannot say."""
    if WIN:
        return sum(len([t for _, t in win_windows(pid) if t.endswith(" v" + version)]) for pid in pids)
    if MAC:
        owners = mac_window_owners()
        return None if owners is None else sum(owner in pids for owner in owners)
    if not shutil.which("xwininfo") or not os.environ.get("DISPLAY"):
        return None
    tree = run(["xwininfo", "-root", "-tree"]).text
    return len(re.findall(r'"STP/TPW Launcher v%s"' % re.escape(version), tree))


def kill(pid):
    """Ends one process at once (a power cut's way: nothing of it runs any more)."""
    if WIN:
        run(["taskkill", "/F", "/PID", str(pid)])
    else:
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass


def family(pid):
    """A process and everything it started, as pids."""
    pairs = []
    if WIN:
        listing = run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
                       "Get-CimInstance Win32_Process | ForEach-Object { \"$($_.ProcessId) $($_.ParentProcessId)\" }"])
    else:
        listing = run(["ps", "-axo", "pid=,ppid="])
    for line in listing.text.splitlines():
        words = line.split()
        if len(words) == 2 and all(w.isdigit() for w in words):
            pairs.append((int(words[0]), int(words[1])))
    found = [pid]
    for parent in found:
        found += [child for child, of in pairs if of == parent and child not in found]
    return found


# ---- what stands in for GitHub

class Answers(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def reply(self, status, body=b"", headers=()):
        self.send_response(status)
        for name, value in headers:
            self.send_header(name, value)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def drop(self):
        self.close_connection = True
        try:
            self.wfile.flush()
            self.connection.shutdown(2)
        except OSError:
            pass

    def body(self):
        if "chunked" in self.headers.get("Transfer-Encoding", "").lower():
            whole = b""
            while True:
                size = int(self.rfile.readline().split(b";")[0], 16)
                whole += self.rfile.read(size)
                self.rfile.readline()
                if size == 0:
                    return whole
        return self.rfile.read(int(self.headers.get("Content-Length") or 0))

    def do_HEAD(self):
        self.do_GET()

    def do_POST(self):
        self.do_GET()

    def do_GET(self):
        site = self.server.site
        path, _, query = self.path.partition("?")
        sent = self.body()
        try:
            if path == f"/{SLUG}/releases/latest":
                self.latest(site.next_latest())
            elif path == f"/raw/{SLUG}/main/online.txt":
                site.note("online.txt")
                self.reply(200, b"# the online server\nserver=online.example.invalid\n", [("Content-Type", "text/plain")])
            elif path.startswith(f"/{SLUG}.git/"):
                self.git(site, path, query, sent)
            else:
                site.note(f"unexpected {self.command} {self.path}")
                self.reply(404)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            self.close_connection = True

    def latest(self, answer):
        self.server.site.note(f"latest: {answer}")
        page = f"https://github.com/{SLUG}/releases"
        if answer.startswith("v"):
            self.reply(302, headers=[("Location", f"{page}/tag/{answer}")])
        elif answer == "none":
            self.reply(302, headers=[("Location", page)])
        elif answer == "elsewhere":
            self.reply(302, headers=[("Location", "https://login.example.invalid/hotel")])
        elif answer == "captive":
            self.reply(200, b"<html>Welcome to the hotel's network</html>", [("Content-Type", "text/html")])
        elif answer == "slow":
            self.server.site.closing.wait(25)
            self.reply(302, headers=[("Location", f"{page}/tag/v{B}")])
        elif answer == "drop":
            self.drop()
        else:
            self.reply(int(answer), b"<html>an error page</html>", [("Retry-After", "60")])

    def git(self, site, path, query, sent):
        env = dict(os.environ, GIT_PROJECT_ROOT=str(site.root), GIT_HTTP_EXPORT_ALL="1", PATH_INFO=path,
                   QUERY_STRING=query, REQUEST_METHOD=self.command, REMOTE_ADDR="127.0.0.1",
                   CONTENT_TYPE=self.headers.get("Content-Type", ""), CONTENT_LENGTH=str(len(sent)),
                   GIT_CONFIG_COUNT="1", GIT_CONFIG_KEY_0="safe.directory", GIT_CONFIG_VALUE_0="*")
        if self.headers.get("Git-Protocol"):
            env["GIT_PROTOCOL"] = self.headers["Git-Protocol"]
        if self.headers.get("Content-Encoding"):
            env["HTTP_CONTENT_ENCODING"] = self.headers["Content-Encoding"]
        done = subprocess.run([site.backend], input=sent, stdout=subprocess.PIPE, env=env)
        head, _, body = done.stdout.partition(b"\r\n\r\n")
        status, headers = 200, []
        for line in head.decode("latin-1").splitlines():
            name, _, value = line.partition(":")
            if name.lower() == "status":
                status = int(value.split()[0])
            elif name:
                headers.append((name, value.strip()))
        download = len(body) > 100000 and any("upload-pack-result" in value for _, value in headers)
        fault = site.fault if download else ""
        site.note(f"git: {self.command} {path} {status} {len(body)} bytes{' ' + fault if fault else ''}")
        if fault in ("503", "404"):
            self.reply(int(fault), b"no")
        elif fault == "damaged":
            middle = len(body) // 2
            self.reply(status, body[:middle] + bytes(b ^ 0x55 for b in body[middle:middle + 4000]) + body[middle + 4000:],
                       headers)
        elif fault in ("cut", "stall"):
            self.send_response(status)
            for name, value in headers + [("Content-Length", str(len(body)))]:
                self.send_header(name, value)
            self.end_headers()
            self.wfile.write(body[:len(body) // 2])
            self.wfile.flush()
            if fault == "cut":
                self.drop()
                return
            site.closing.wait(15)
            self.wfile.write(body[len(body) // 2:])
        else:
            self.reply(status, body, headers)


class Site:
    """The server: the newest release (one answer per question, the last one for good), and the downloads' fault."""

    def __init__(self, root):
        self.root = Path(root)
        self.asked = []
        self.fault = ""
        self.answers = [f"v{B}"]
        self.closing = threading.Event()
        self.backend = os.path.join(run(["git", "--exec-path"]).text.strip(), "git-http-backend" + (".exe" if WIN else ""))
        self.port = 0
        self.server = None
        self.start()

    def start(self):
        self.closing.clear()
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", self.port), Answers)
        self.server.daemon_threads = True
        self.server.site = self
        self.port = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, kwargs={"poll_interval": 0.1}, daemon=True).start()

    def stop(self):
        """The network is gone: nothing answers on the port."""
        if self.server:
            self.closing.set()
            self.server.shutdown()
            self.server.server_close()
            self.server = None

    def note(self, text):
        self.asked.append(text)

    def latest(self, *answers):
        self.answers = list(answers)

    def next_latest(self):
        return self.answers.pop(0) if len(self.answers) > 1 else self.answers[0]

    @property
    def base(self):
        return f"http://127.0.0.1:{self.port}"


BUILD_SH = r"""#!/bin/sh
# The stand-in build: puts the launcher of this version, built before the test, where the compiler would.
build=$1
v=$(cat launcher/VERSION.txt)
mode() { cat "$TPW_E2E_MODE"; }
echo "==> building version $v ($(mode))"
: >"$TPW_E2E_MODE.started"
while [ "$(mode)" = hold ]; do sleep 0.2; done
case "$(mode)" in
    stop) exit 3 ;;
    fail) echo "error: expected ';' after expression"; exit 2 ;;
    empty) exit 0 ;;
    wrong) v=__WRONG__ ;;
    fill)   # full, then a little room again, so that the launcher's log can still say what happened
        dd if=/dev/zero of="$build/spare" bs=1048576 count=64 2>&1
        dd if=/dev/zero of="$build/filler" bs=1048576 2>&1
        rm -f "$build/spare"
        i=0   # a Mac's file system gives the room of a deleted file back only after a while
        until dd if=/dev/zero of="$build/spare" bs=1048576 count=16 2>&1; do
            i=$((i + 1)); [ "$i" -lt 60 ] || break
            sleep 1
        done
        rm -f "$build/spare"
        echo "error: no space left"
        exit 2 ;;
esac
cp "$TPW_E2E_STORE/$v/tpw_launcher" "$build/tpw_launcher" && chmod 755 "$build/tpw_launcher"
"""

BUILD_PS1 = r"""# The stand-in build: puts the launcher of this version, built before the test, where the compiler would.
$ErrorActionPreference = 'Stop'
$top = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path))
$build = 'build'
foreach ($a in $args) { if ("$a" -match '^BUILD=(.+)$') { $build = $Matches[1] } }
if (-not [System.IO.Path]::IsPathRooted($build)) { $build = Join-Path $top $build }
$v = ([string](Get-Content -LiteralPath (Join-Path $top 'launcher\VERSION.txt') -TotalCount 1)).Trim()
function Mode { return ([string](Get-Content -LiteralPath $env:TPW_E2E_MODE -TotalCount 1)).Trim() }
Write-Host "==> building version $v ($(Mode))"
[void](New-Item -ItemType Directory -Force -Path $build)
Set-Content -LiteralPath "$env:TPW_E2E_MODE.started" -Value 'started'
while ((Mode) -eq 'hold') { Start-Sleep -Milliseconds 200 }
$mode = Mode
if ($mode -eq 'stop') { exit 3 }
if ($mode -eq 'fail') { Write-Host "error: expected ';' after expression"; exit 40 }
if ($mode -eq 'empty') { exit 0 }
if ($mode -eq 'wrong') { $v = '__WRONG__' }
if ($mode -eq 'fill') {
    $free = (New-Object System.IO.DriveInfo ([System.IO.Path]::GetPathRoot($build))).AvailableFreeSpace
    & fsutil.exe file createnew (Join-Path $build 'filler') ($free - 1048576) | Out-Host
}
try { Copy-Item -LiteralPath (Join-Path $env:TPW_E2E_STORE "$v\tpw_launcher.exe") -Destination (Join-Path $build 'tpw_launcher.exe') -Force }
catch { Write-Host "error: $_"; exit 40 }
exit 0
"""

MAKEFILE = """BUILD := build
.PHONY: all find-cmake launcher
all: launcher
find-cmake:
\t@mkdir -p "$(BUILD)"
launcher: find-cmake
\t@sh launcher/e2e_build.sh "$(BUILD)"
"""


class Repo:
    """tpw-port as the install scripts see it: one commit and tag a release, each with its version's own install script."""

    def __init__(self, folder, serve, store):
        self.tree, self.store = Path(folder), Path(store)
        self.tree.mkdir(parents=True)
        bare = Path(serve) / (SLUG + ".git")
        bare.parent.mkdir(parents=True)
        done = run(["git", "init", "-q", f"--separate-git-dir={bare}", self.tree])
        if done.returncode:
            raise Bad("git init: " + done.text)
        self.git("symbolic-ref", "HEAD", "refs/heads/main")

    def git(self, *args):
        fixed = ["user.name=ci", "user.email=ci@example.invalid", "commit.gpgsign=false", "tag.gpgsign=false",
                 "core.autocrlf=false", "core.longpaths=true"]
        done = run(["git", "-C", self.tree] + [x for f in fixed for x in ("-c", f)] + list(args))
        if done.returncode:
            raise Bad(f"git {' '.join(args)}: {done.text}")
        return done.text

    def script(self, version):
        """The install script a release has: an old release's own, else this checkout's."""
        own = self.store / version / SCRIPT
        return own if own.is_file() else TOP / SCRIPT

    def write(self, name, text):
        path = self.tree / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode("utf-8"))

    def publish(self, version, says=None, tag=True, extra=()):
        """The release of a version (says: what its VERSION.txt holds instead), or with tag=False what main is."""
        self.write("launcher/VERSION.txt", (says or version) + "\n")
        self.write("Makefile", MAKEFILE)
        self.write("launcher/e2e_build.sh", BUILD_SH.replace("__WRONG__", A))
        self.write("devtools/win/build.ps1", BUILD_PS1.replace("__WRONG__", A))
        shutil.copyfile(self.script(version), self.tree / SCRIPT)
        # enough to download that a fault lands inside it, different in every release and no smaller when packed
        (self.tree / "data.bin").write_bytes(random.Random(version).getrandbits(8 * 3000000).to_bytes(3000000, "little"))
        for name, text in extra:
            self.write(name, text)
        self.git("add", "-A")
        self.git("commit", "-q", "-m", f"Release {version}")
        if tag:
            self.git("tag", "-a", f"v{version}", "-m", f"Release {version}")


CURL_SH = r"""#!/bin/sh
# curl for a launcher under test: github.com is the test's own server, and nothing else can be asked.
n=$#
while [ "$n" -gt 0 ]; do
    a=$1
    shift
    case "$a" in
        https://github.com/*) a=$TPW_E2E_BASE/${a#https://github.com/} ;;
        https://raw.githubusercontent.com/*) a=$TPW_E2E_BASE/raw/${a#https://raw.githubusercontent.com/} ;;
        =https) a==http ;;
    esac
    set -- "$@" "$a"
    n=$((n - 1))
done
exec /usr/bin/curl "$@" --noproxy '*'
"""

CURL_CS = r"""using System;
using System.Diagnostics;
using System.IO;
using System.Text;
// curl for a launcher under test: github.com is the test's own server, and nothing else can be asked.
static class E2eCurl {
    static string Quote(string a) {
        if (a.Length > 0 && a.IndexOfAny(new char[] { ' ', '\t', '"' }) < 0) return a;
        StringBuilder b = new StringBuilder("\"");
        int slashes = 0;
        foreach (char c in a) {
            if (c == '\\') { slashes++; continue; }
            b.Append('\\', c == '"' ? slashes * 2 + 1 : slashes);
            slashes = 0;
            b.Append(c);
        }
        b.Append('\\', slashes * 2);
        return b.Append('"').ToString();
    }
    static int Main(string[] args) {
        string to = Environment.GetEnvironmentVariable("TPW_E2E_BASE");
        StringBuilder line = new StringBuilder();
        foreach (string one in args) {
            string a = one;
            if (a.StartsWith("https://github.com/")) a = to + a.Substring("https://github.com".Length);
            else if (a.StartsWith("https://raw.githubusercontent.com/")) a = to + "/raw" + a.Substring("https://raw.githubusercontent.com".Length);
            else if (a == "=https") a = "=http";
            line.Append(Quote(a)).Append(' ');
        }
        line.Append("--noproxy *");
        ProcessStartInfo start = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "curl.exe"), line.ToString());
        start.UseShellExecute = false;
        start.RedirectStandardOutput = true;
        start.CreateNoWindow = true;
        using (Process curl = Process.Start(start)) {
            using (Stream mine = Console.OpenStandardOutput()) curl.StandardOutput.BaseStream.CopyTo(mine);
            curl.WaitForExit();
            return curl.ExitCode;
        }
    }
}
"""


def make_curl(folder):
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    if not WIN:
        path = folder / "e2e-curl"
        path.write_text(CURL_SH)
        path.chmod(0o755)
        return path
    source, path = folder / "e2e-curl.cs", folder / "e2e-curl.exe"
    source.write_text(CURL_CS, "utf-8")
    net = Path(os.environ["SystemRoot"]) / "Microsoft.NET"
    for name in ("FrameworkArm64", "Framework64", "Framework"):
        csc = net / name / "v4.0.30319" / "csc.exe"
        if csc.is_file():
            done = run([csc, "/nologo", "/target:exe", f"/out:{path}", source])
            if done.returncode:
                raise Bad("the curl stand-in did not compile: " + done.text)
            return path
    raise Bad("no csc.exe of the .NET Framework")


# ---- one case: an install, a player's files, and what a press must leave

HEADER = re.compile(r"^==== run \d+ \|.*?STP/TPW Launcher v(\S+) .*\| process (\d+) ====\s*$", re.M)
FAILED = re.compile(r"update: did not finish: (.*) \(nothing was changed\)")
SWITCH_FAILED = re.compile(r"update: the switch to the new version failed: (.*)")
NO_ANSWER = re.compile(r"update check: no answer \((.*)\)")
PRESSED = "update: Update and Relaunch pressed"
LEAVES = re.compile(r"update: the switch to version (\S+) starts when this launcher has quit")
READY = re.compile(r"update: version (\S+) is (?:ready|built)")
UP_TO_DATE = "update check: up to date"
PLAYER_KEYS = {"fullscreen": "0", "smooth_wheel_zoom": "0"}   # launcher.ini's own, away from their defaults


class Started:
    """A launcher this script started: its log from there on, and its end."""

    def __init__(self, process, pid, since):
        self.process, self.pid, self.since = process, pid, since
        self.ended = threading.Event()
        self.code = None
        if process:
            threading.Thread(target=self._reap, daemon=True).start()

    def _reap(self):
        # at once: install.sh sees a program nobody has waited for as one that still runs
        self.code = self.process.wait()
        self.ended.set()


class Case:
    def __init__(self, name, work, store, home="home", real_mac=False):
        self.name, self.store, self.real_mac = name, Path(store), real_mac
        self.work = Path(work)
        remove_tree(self.work)
        self.work.mkdir(parents=True)
        self.work = Path(os.path.realpath(self.work))
        self.starts = 0
        self.held = []
        self.mode_file = self.work / "mode.txt"
        self.mode("ok")
        self.site = Site(self.work / "serve")
        self.repo = Repo(self.work / "repo", self.work / "serve", store)
        env = {k: v for k, v in os.environ.items()
               if not k.startswith(("TPW_", "GIT_", "XDG_DATA", "XDG_CONFIG", "ZDOTDIR")) and k != "CI"}
        env.update(TPW_INSTALL_REPO=f"{self.site.base}/{SLUG}.git", TPW_NET_CURL=str(make_curl(self.work / "curl")),
                   TPW_E2E_BASE=self.site.base, TPW_E2E_STORE=str(self.store), TPW_E2E_MODE=str(self.mode_file),
                   TPW_INSTALL_PACKAGES="skip", TPW_INSTALL_VIEW="plain", SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy",
                   NO_PROXY="127.0.0.1", no_proxy="127.0.0.1", GIT_TERMINAL_PROMPT="0")
        self.home = Path(os.path.expanduser("~")) if real_mac else self.work / home
        self.home.mkdir(parents=True, exist_ok=True)
        if WIN:
            local, roaming = self.home / "AppData" / "Local", self.home / "AppData" / "Roaming"
            for folder in (local, roaming, self.home / "Temp"):
                folder.mkdir(parents=True, exist_ok=True)
            self.programs = roaming / "Microsoft" / "Windows" / "Start Menu" / "Programs"   # as a player's
            env.update(USERPROFILE=str(self.home), LOCALAPPDATA=str(local), APPDATA=str(roaming),
                       TEMP=str(self.home / "Temp"), TMP=str(self.home / "Temp"), TPW_INSTALL_PROGRAMS=str(self.programs))
            self.dir = local / DIR_NAME
        else:
            env.update(HOME=str(self.home), SHELL="/bin/zsh" if MAC else "/bin/bash")
            if MAC:
                self.dir = self.home / "Applications" / DIR_NAME
                self.apps = Path("/Applications") if real_mac else self.work / "apps"
                if not real_mac:
                    self.apps.mkdir()
                    env.update(TPW_INSTALL_APPS=str(self.apps), CFFIXED_USER_HOME=str(self.home))
            else:
                self.dir = self.home / ".local" / "share" / DIR_NAME
        self.env = env
        self.data = self._data_folder()
        self.log = self.data / "logs" / "launcher.log"
        self.menu = None
        self.files = {}

    def _data_folder(self):
        """Where the launcher keeps the player's files (SDL's pref path; Windows says it itself)."""
        if MAC:
            return self.home / "Library" / "Application Support" / DATA_NAME
        if LINUX:
            return self.home / ".local" / "share" / DATA_NAME
        ask = ("import ctypes,sys; b = ctypes.create_unicode_buffer(300); "
               "ctypes.windll.shell32.SHGetFolderPathW(None, 26, None, 0, b); sys.stdout.buffer.write(b.value.encode('utf-8'))")
        folder = Path(run([sys.executable, "-I", "-c", ask], env=self.env).text) / DATA_NAME
        if not inside(str(folder), str(self.home)):   # the runner's own profile: nobody plays on it
            remove_tree(folder)
        return folder

    def note(self, text):
        say(f"   {text}")

    def mode(self, text):
        """What the stand-in build does: ok, hold (waits for another word), stop, fail, empty, wrong or fill."""
        self.mode_file.with_name(self.mode_file.name + ".started").unlink(missing_ok=True)   # an earlier build's, as the install's
        part = self.mode_file.with_suffix(".part")
        part.write_text(text + "\n")
        for _ in range(100):
            try:
                os.replace(part, self.mode_file)
                return
            except PermissionError:   # the build reads it at this moment (Windows)
                time.sleep(0.05)
        raise Bad(f"cannot write {self.mode_file}")

    # -- the install

    def script(self, script, *args, seconds=400):
        """Runs an install script as the player's terminal or the launcher would; its output, and its last RESULT line."""
        if WIN:
            names = {"--update": "-Update", "--stage": "-Stage", "--no-launch": "-NoLaunch", "--dev": "-Dev", "--dir": "-Dir",
                     "--swap-and-launch": "-SwapAndLaunch"}
            args = ["powershell.exe", "-NoLogo", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File",
                    script] + [names.get(str(a), a) for a in args]
        else:
            args = ["/bin/sh", script] + list(args)
        done = run(args, env=self.env, cwd=self.home, timeout=seconds)
        results = [line for line in done.text.splitlines() if line.startswith("RESULT ")]
        return done, (results[-1] if results else "")

    def install(self, version, *args):
        """The one-line install of a published version, and files of the player's if there are none yet."""
        done, result = self.script(self.repo.script(version), "--no-launch", *args)
        if done.returncode or info(self.dir / "build").get("version") != version:
            say(done.text)
            raise Bad(f"the install of {version} itself failed ({result or done.returncode})")
        if not (self.dir / "build" / PROGRAM).is_file():
            say(done.text)
            raise Bad(f"the install of {version} says it worked, but build holds {sorted(os.listdir(self.dir / 'build'))}")
        if not self.files:
            self.seed()
        self.menu = self.menu_state()
        self.note(f"{version} installed in {self.dir}")

    def seed(self):
        """Imported game data, saves, a mod and settings: made-up bytes at the places the launcher keeps them."""
        for i, name in enumerate(("assets/us/Theme Park Data/data/e2e/level.bin", "assets/eur/Theme Park Data/data/e2e/ride.bin",
                                  "saves/us/T5L48/park1.sav", "saves/eur/T5L48/park 2.sav", "packs/a mod/mod.txt")):
            path = self.data / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(random.Random(i).getrandbits(8 * 40000).to_bytes(40000, "little"))
        self.files = snapshot(self.data)
        self.ini(**PLAYER_KEYS)

    def ini(self, **keys):
        """Writes keys of launcher.ini's [launcher] and keeps the rest, as a launcher that is not running may find it."""
        path = self.data / "launcher.ini"
        lines = [line for line in read(path).splitlines() if line.partition("=")[0].strip() not in keys] or ["[launcher]"]
        at = next((i for i, line in enumerate(lines) if line.strip() == "[launcher]"), None)
        if at is None:
            lines.append("[launcher]")
            at = len(lines) - 1
        lines[at + 1:at + 1] = [f"{key}={value}" for key, value in keys.items()]
        path.write_text("\n".join(lines) + "\n", "utf-8")

    def ini_get(self, key):
        found = re.findall(rf"^{key}\s*=\s*(.*?)\s*$", read(self.data / "launcher.ini"), re.M)
        return found[-1] if found else None

    def menu_state(self):
        """What the player opens the launcher with: the application or menu entry, which an update must leave working."""
        if MAC:
            app = self.apps / "STP:TPW Launcher.app"
            link = app / "Contents" / "MacOS" / "STP-TPW-Launcher"
            return {"app": app.stat().st_ino if app.is_dir() else None, "opens": os.path.realpath(link)}
        if LINUX:
            return {"entry": read(self.home / ".local/share/applications/stp-tpw-launcher.desktop")}
        links = sorted(self.programs.rglob("*.lnk"))
        if not links:
            return {"shortcut": None}
        ask = ("$f = (New-Object -ComObject Shell.Application).NameSpace([string](Split-Path $env:E2E_LINK)); "
               "[Console]::OutputEncoding = [Text.Encoding]::UTF8; $f.ParseName([string](Split-Path -Leaf $env:E2E_LINK)).GetLink.Path")
        target = run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", ask], env=dict(self.env, E2E_LINK=str(links[0])))
        return {"shortcut": links[0].name, "opens": os.path.normcase(target.text.strip())}

    # -- the launcher

    def log_text(self, since=0):
        try:
            with open(self.log, "rb") as f:
                f.seek(since)
                return f.read().decode("utf-8", "replace")
        except OSError:
            return ""

    def log_size(self):
        try:
            return self.log.stat().st_size
        except OSError:
            return 0

    def start(self, slot="build", press=None, real=False, program=None):
        """Starts the launcher of DIR/build or build-prev; press: the version its banner offers from an earlier check, and
        its button is pressed. A press counts once this start's own check is done, so the pointer clicks there again and
        again, 90 frames apart (the relaunch waits until the player has left the window alone for a second)."""
        args = [str(program or self.dir / slot / PROGRAM), "--window-size", "1000x720"]
        if press:
            self.ini(update_found=press)
            at, last = PRESS, 2400
            if self.old_buttons():
                at, last = PRESS_OLD, 9000   # two presses there, the second one when the build is done
            if program:
                at = PRESS_OLD               # one shorter button
            for frame in range(60, last, 90):
                args += ["--window-click", f"{at}@{frame}"]
        env = dict(self.env)
        if real:
            del env["SDL_VIDEO_DRIVER"]
        self.starts += 1
        since = self.log_size()
        with open(self.work / f"start-{self.starts}.txt", "wb") as out:
            process = subprocess.Popen(args, cwd=self.dir if not program else self.home, env=env, stdin=subprocess.DEVNULL,
                                       stdout=out, stderr=subprocess.STDOUT)
        return Started(process, process.pid, since)

    def old_buttons(self):
        numbers = [int(n) for n in info(self.dir / "build").get("version", "0").split("-")[0].split(".")]
        return numbers < [0, 7, 0]

    def wait_line(self, pattern, started, seconds, what=None):
        """The log's first line with the pattern since a launcher started; its end before that is a failure."""
        pattern = re.compile(pattern) if isinstance(pattern, str) else pattern

        def look():
            over = started.ended.is_set()
            found = pattern.search(self.log_text(started.since))
            if over and not found:
                raise Bad(f"the launcher ended (exit code {started.code}) before the log had: {what or pattern.pattern}")
            return found
        return wait_for(f"the log's line: {what or pattern.pattern}", look, seconds)

    def checked(self, started, seconds=60):
        """This start's own update check is done."""
        return self.wait_line(r"update check: (?:no answer|up to date|found version).*", started, seconds).group(0)

    def launchers(self):
        """(pid, "build" or "build-prev") of every launcher that runs from the install."""
        found = []
        for pid, path in processes():
            if os.path.basename(path).lower() in ("sh", "dash", "bash"):
                continue
            for slot in ("build", "build-prev"):
                if inside(path, str(self.dir / slot)) and not inside(path, str(self.dir / slot / "tools")):
                    found.append((pid, slot))
        return found

    def alive(self, started):
        if started.ended.is_set():
            raise Bad(f"the launcher is gone (exit code {started.code}); it had to stay open")

    def stop(self, *pids):
        """Ends launchers (all of the install without a pid) and waits until they are gone."""
        pids = [getattr(p, "pid", p) for p in pids] or [pid for pid, _ in self.launchers()]
        for pid in pids:
            kill(pid)
        wait_for("the launchers stopped by the test are gone",
                 lambda: not [1 for pid, _ in self.launchers() if pid in pids], 30)

    def opened(self, version, since, others=(), pressed=None, seconds=90):
        """The version's launcher opened by itself: exactly one, from DIR/build, and it stays. Its pid. pressed: the
        launcher whose button was pressed, whose own start is not the one looked for."""
        def starts():
            return [(found, int(pid)) for found, pid in HEADER.findall(self.log_text(since)) if int(pid) != pressed]

        def look():
            for found, pid in starts():
                if found == version and (pid, "build") in self.launchers():
                    return pid
            return None
        pid = wait_for(f"the launcher {version} opens by itself", look, seconds)
        for _ in range(3):
            time.sleep(1)
            now = [entry for entry in self.launchers() if entry[0] not in others]
            if now != [(pid, "build")]:
                raise Bad(f"exactly one launcher had to be open, from build: {now} (the new one is {pid})")
        if [found for found, _ in starts()].count(version) != 1:
            raise Bad(f"the launcher {version} had to start once, but these started: {starts()}")
        return pid

    # -- what is left

    def same_files(self):
        now = snapshot(self.data)
        for name, digest in self.files.items():
            if now.get(name) != digest:
                raise Bad(f"the player's file {name} {'changed' if name in now else 'is gone'}")
        for key, value in PLAYER_KEYS.items():
            if self.ini_get(key) != value:
                raise Bad(f"the player's setting {key} is {self.ini_get(key)}, it was {value}")

    def says(self, slot):
        """The version a build folder's program answers with."""
        out = run([self.dir / slot / PROGRAM, "--version"], env=self.env, timeout=60).text
        found = re.match(r"STP/TPW Launcher v(\S+)", out)
        return found.group(1) if found else out.strip()

    def in_use(self, version, before=None):
        """DIR after an update or a refused one: build is version, build-prev is before (None: not looked at)."""
        got = info(self.dir / "build")
        if got.get("version") != version:
            raise Bad(f"DIR/build is version {got.get('version')}, not {version}")
        if self.says("build") != version:
            raise Bad(f"DIR/build's launcher answers {self.says('build')!r}, not {version}")
        if before:
            if info(self.dir / "build-prev").get("version") != before or self.says("build-prev") != before:
                raise Bad(f"build-prev is {info(self.dir / 'build-prev').get('version')}, not the version before, {before}")
        self.same_files()

    def menu_works(self):
        now = self.menu_state()
        if WIN and not now["shortcut"]:
            raise Bad("there is no Start menu shortcut")
        if now != self.menu:
            raise Bad(f"the menu entry changed: {self.menu} before, {now} after")
        if MAC and now["opens"] != str(self.dir / "build" / PROGRAM):
            raise Bad(f"the application opens {now['opens']}")
        if WIN and now["opens"] != os.path.normcase(str(self.dir / "build" / PROGRAM)):
            raise Bad(f"the Start menu shortcut opens {now['opens']}")
        if LINUX and "Exec=" not in now["entry"]:
            raise Bad("there is no menu entry")

    def pressed_once(self, started, text=None):
        text = self.log_text(started.since) if text is None else text
        if text.count(PRESSED) != 1:
            raise Bad(f"the button was pressed {text.count(PRESSED)} times")

    def leaves(self, started, seconds=SWITCH_SECONDS):
        """The pressed launcher builds the update and closes by itself; what the log says about a failure ends it."""
        def look():
            if started.ended.is_set():
                return True
            text = self.log_text(started.since)
            for pattern in (FAILED, NO_ANSWER):
                found = pattern.search(text)
                if found:
                    raise Bad(f"the press came to nothing: {found.group(0)}")
            return False
        wait_for("the old launcher closes by itself after the press", look, seconds)
        if started.code not in (0, None):
            raise Bad(f"the old launcher ended with exit code {started.code}")

    def press(self, old, new, slot="build", before=None, others=(), start=None, real=False):
        """One press in the launcher `old` and everything that must come of it. The new launcher's pid and start."""
        legacy = self.old_buttons()
        started = start or self.start(slot, press=new, real=real)
        self.leaves(started)
        self.note(f"{old} closed by itself")
        pid = self.opened(new, started.since, others, started.pid)
        text = self.log_text(started.since)
        mine = text[:next((m.start() for m in HEADER.finditer(text) if m.group(1) == new and int(m.group(2)) == pid), None)]
        if not legacy:
            self.pressed_once(started, mine)
        if LEAVES.findall(mine) != [new]:
            raise Bad(f"the switches the old launcher started: {LEAVES.findall(mine)}, not one to {new}")
        failed = SWITCH_FAILED.search(text)
        if failed:
            raise Bad(failed.group(0))
        self.in_use(new, before or old)
        self.menu_works()
        channel = read(self.dir / "channel.txt").strip()
        if channel != "stable" or info(self.dir / "build").get("channel") != "stable":
            raise Bad(f"the new version's channel is {channel}")
        for name in ("build-next", "switch-failed.txt"):
            if (self.dir / name).exists():
                raise Bad(f"DIR still has {name}")
        self.note(f"{new} opened by itself, {before or old} is kept, the player's files are the same")
        return pid

    def refused(self, version, offer, why=".*", start=None, seconds=SWITCH_SECONDS):
        """A press whose update cannot be made: the launcher says why, stays open and nothing changed."""
        kept = sha(self.dir / "build" / PROGRAM)
        started = start or self.start(press=offer)
        reason = self.wait_line(FAILED, started, seconds, "why the update did not finish").group(1)
        self.alive(started)
        self.stop(started)
        self.note(f"the launcher says: {reason}")
        if not reason.strip() or not re.search(why, reason):
            raise Bad(f"the reason had to say {why!r}")
        if sha(self.dir / "build" / PROGRAM) != kept:
            raise Bad("the launcher in use was changed")
        self.in_use(version)
        return reason

    def unanswered(self, version, started):
        """A press GitHub did not answer: said in the log, nothing started, the launcher still open."""
        why = self.wait_line(NO_ANSWER, started, 60).group(1)
        time.sleep(1)
        self.alive(started)
        self.stop(started)
        self.in_use(version)
        if (self.dir / "build-next").exists():
            raise Bad("something was built")
        return why

    def reopened(self, version, started, why, others=()):
        """A switch that could not be made after the launcher closed: the same version opens again and says why."""
        self.leaves(started)
        reason = self.wait_after(SWITCH_FAILED, started.since, 90).group(1)
        self.note(f"the launcher opened again and says: {reason}")
        if not re.search(why, reason):
            raise Bad(f"the reason had to say {why!r}")
        self.opened(version, started.since, others, started.pid)
        self.in_use(version)

    def wait_after(self, pattern, since, seconds):
        return wait_for(f"the log's line: {pattern.pattern}", lambda: pattern.search(self.log_text(since)), seconds)

    def themepark(self):
        """The themepark command, as typed in a terminal."""
        command = self.dir / "bin" / ("themepark.cmd" if WIN else "themepark")
        said = self.work / "themepark.txt"   # a file: the launcher it opens keeps a pipe open for as long as it runs
        with open(said, "wb") as out:
            done = run((["cmd.exe", "/d", "/c"] if WIN else []) + [command], env=self.env, cwd=self.home, stdout=out, timeout=120)
        if done.returncode or read(said).strip():
            self.note(f"themepark ended with {done.returncode} and said: {read(said).strip()}")
        return read(said)

    def building(self, started):
        """The press was made and its update is being built (and held there: mode "hold" comes before the start)."""
        self.wait_line(re.escape(PRESSED), started, 90)
        wait_for("the build starts", self.mode_file.with_name(self.mode_file.name + ".started").exists, 120)
        self.alive(started)

    def quit(self, started):
        """The player closes the launcher's window: it ends by itself, and so does everything it had started."""
        pids = family(started.pid)
        before = {pid: path for pid, path in processes() if pid in pids}
        self.note(f"closed with {len(before) - 1} programs of its own running: "
                  f"{sorted(os.path.basename(path) for pid, path in before.items() if pid != started.pid)}")
        if WIN:
            windows = win_windows(started.pid)
            if not windows:
                raise Bad("the launcher has no window to close")
            for window, _ in windows:
                U32.PostMessageW(window, 0x0010, 0, 0)   # WM_CLOSE
        else:
            os.kill(started.pid, signal.SIGTERM)   # the same to the launcher
        wait_for("the launcher closes when told to", started.ended.is_set, 60)
        if started.code not in (0, None):
            raise Bad(f"the closed launcher ended with exit code {started.code}")

        def left():   # a number can be given to another program at once on Windows, and elsewhere a program can become another
            return [(pid, path) for pid, path in processes() if pid in before and (not WIN or path == before[pid])]
        end = time.monotonic() + 30
        while left():
            if time.monotonic() > end:
                raise Bad(f"the launcher closed and these programs of its own still run after 30 seconds: {left()}")
            time.sleep(0.2)

    def power_cut(self, started):
        """The launcher and everything it started end at the same moment, with no goodbye."""
        pids = family(started.pid)
        for pid in pids:
            kill(pid)
        wait_for("the launcher is gone", started.ended.is_set, 30)
        return len(pids)

    def close(self):
        try:
            self.mode("stop")
        except (Bad, OSError):
            pass
        for undo in self.held:
            undo()
        for _ in range(3):   # one may be opening right now
            for pid, _slot in self.launchers():
                kill(pid)
            time.sleep(0.3)
        if not WIN:   # and an install script that still runs
            for line in run(["ps", "-axo", "pid=,args="]).text.splitlines():
                pid, _, args = line.strip().partition(" ")
                if str(self.work) in args and int(pid) != os.getpid():
                    kill(int(pid))
        self.site.stop()

    def tell(self):
        """What a person needs to see after a failure."""
        say("---- launcher.log")
        say("\n".join(self.log_text().splitlines()[-80:]))
        say("---- last-build.log")
        say("\n".join(read(self.dir / "last-build.log").splitlines()[-25:]))
        say("---- asked of the stand-in for GitHub")
        say("\n".join(self.site.asked[-25:]))
        say("---- the install")
        for folder in (self.dir, self.dir / "build", self.dir / "build-prev", self.dir / "build-next"):
            if folder.is_dir():
                say(f"{folder}: {sorted(os.listdir(folder))} {info(folder) or ''}")
        say(f"launchers open: {self.launchers()}")


# ---- the cases

CASES = {}


def case(name, on=True, **setup):
    """Registers a case. setup: home (the player's folder's name), disk (it is on the small extra disk), real_mac."""
    def add(function):
        if on:
            CASES[name] = (function, setup)
        return function
    return add


def ready(c, *versions, install=A):
    """The usual start: `install` is installed, and the versions after it come out afterwards."""
    c.repo.publish(install)
    c.site.latest(f"v{install}")
    c.install(install)
    for version in versions or (B,):
        c.repo.publish(version)
    c.site.latest(f"v{(versions or (B,))[-1]}")


@case("plain")
def plain(c):
    """As a player lives it, in real windows: the first start finds the new version, the next one shows it, one press."""
    ready(c)
    first = c.start(real=True)
    line = c.checked(first)
    if B not in line:
        raise Bad(f"the first start's check: {line}")
    wait_for("launcher.ini keeps what the check found", lambda: c.ini_get("update_found") == B, 20)
    c.stop(first)
    pid = c.press(A, B, real=True)
    shown = wait_for("the new launcher's window", lambda: launcher_windows([pid], B) or (LINUX and not shutil.which("xwininfo")), 60)
    if shown is True:
        raise Bad("this machine cannot count windows (install x11-utils)")
    if shown != 1:
        raise Bad(f"{shown} launcher windows are on the screen")
    c.note("one window of the new version is on the screen")
    if c.ini_get("update_found") not in (None, "none", ""):
        wait_for("the new version offers nothing any more", lambda: c.ini_get("update_found") in (None, "none", ""), 60)


@case("three")
def three(c):
    """Two updates in a row, A to B to C; C (90.0.10) is the newer one as a number only."""
    ready(c)
    c.stop(c.press(A, B))
    c.repo.publish(C)
    c.site.latest(f"v{C}")
    c.press(B, C)


@case("from_prev")
def from_prev(c):
    """The press in the old copy an earlier update kept (build-prev), with a version newer than both."""
    ready(c)
    c.stop(c.press(A, B))
    c.repo.publish(C)
    c.site.latest(f"v{C}")
    c.press(A, C, slot="build-prev", before=B)


@case("from_prev_newer")
def from_prev_newer(c):
    """The press in the old copy when build has the newest already: nothing is built, the newest one opens."""
    ready(c)
    c.stop(c.press(A, B))
    kept, at = sha(c.dir / "build" / PROGRAM), info(c.dir / "build")
    c.press(A, B, slot="build-prev")
    if sha(c.dir / "build" / PROGRAM) != kept or info(c.dir / "build") != at:
        raise Bad("the newest launcher was built again")


@case("second_open")
def second_open(c):
    """Another launcher of the same install is open during the press."""
    ready(c)
    other = c.start()
    c.checked(other)
    started = c.start(press=B)
    if not (MAC or ARM_WINDOWS):   # the folder moves under it: the switch goes ahead and the other one stays as it is
        c.press(A, B, start=started, others=[other.pid])
        c.alive(other)
        return
    c.reopened(A, started, "Another STP/TPW Launcher is open. Close it and try again", others=[other.pid])
    c.alive(other)
    c.stop()
    c.press(A, B)


@case("game_running")
def game_running(c):
    """A game is being played while the update is built: the launcher waits for its end before it switches."""
    ready(c)
    lock = c.data / "saves" / "us" / "game-running.lock"
    if WIN:
        K32.CreateFileW.restype = wintypes.HANDLE
        K32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
                                    wintypes.DWORD, wintypes.HANDLE]
        handle = K32.CreateFileW(str(lock), 0xC0000000, 0, None, 4, 0, None)   # read and write, shared with nobody

        def quit_game():
            K32.CloseHandle(handle)
    else:
        import fcntl
        held = open(lock, "a+b")
        fcntl.flock(held, fcntl.LOCK_EX)
        quit_game = held.close
    started = c.start(press=B)
    c.wait_line(READY, started, SWITCH_SECONDS)
    for _ in range(8):
        time.sleep(1)
        c.alive(started)
        if LEAVES.search(c.log_text(started.since)):
            raise Bad("the switch started under the running game")
    c.note("the launcher waits for the game")
    quit_game()
    c.press(A, B, start=started)


@case("twice_after")
def twice_after(c):
    """The player opens the launcher twice right after the switch: every one of them is the new version."""
    ready(c)
    started = c.start(press=B)
    c.leaves(started)
    wait_for("the switch", lambda: info(c.dir / "build").get("version") == B, 90)
    c.themepark()
    c.themepark()

    def look():
        starts = [v for v, pid in HEADER.findall(c.log_text(started.since)) if int(pid) != started.pid]
        return len(starts) >= 3 and starts
    starts = wait_for("the three launchers start", look, 90)
    time.sleep(2)
    if starts != [B] * 3 or [slot for _, slot in c.launchers()] != ["build"] * 3:
        raise Bad(f"the launchers that started: {starts}; that run: {c.launchers()}")
    c.stop()
    c.in_use(B, before=A)


# -- which versions

@case("newest")
def newest(c):
    """Already the newest: nothing is offered, and the script asked to update says so and builds nothing."""
    c.repo.publish(B)
    c.site.latest(f"v{B}")
    c.install(B)
    started = c.start()
    if UP_TO_DATE not in c.checked(started):
        raise Bad("the check offered something")
    c.stop(started)
    if c.ini_get("update_found") not in (None, "none", ""):
        raise Bad(f"launcher.ini offers {c.ini_get('update_found')}")
    kept = sha(c.dir / "build" / PROGRAM)
    done, result = c.script(c.dir / "source" / SCRIPT, "--update", "--stage", "--dir", c.dir)
    if done.returncode or "Already up to date" not in done.text or (c.dir / "build-next").exists():
        raise Bad(f"the script's own answer: {result} {done.text[-500:]}")
    if sha(c.dir / "build" / PROGRAM) != kept:
        raise Bad("the launcher in use was changed")


@case("never_back")
def never_back(c):
    """GitHub answers with an older release than the one in use, and an earlier check had kept it: nothing goes back."""
    c.repo.publish(A)
    c.repo.publish(B)
    c.install(B)
    c.site.latest(f"v{A}")
    c.ini(update_found=A)
    started = c.start(press=A)
    if UP_TO_DATE not in c.checked(started):
        raise Bad("the check offered an older version")
    time.sleep(8)
    c.alive(started)
    if PRESSED in c.log_text(started.since):
        raise Bad("the older version could be pressed for")
    c.stop(started)
    c.in_use(B)


@case("dev_to_release")
def dev_to_release(c):
    """A development build of B gets B when it comes out, and is on the stable channel from then on."""
    c.repo.publish(A)
    c.repo.publish(DEV, tag=False)
    c.site.latest(f"v{A}")
    c.install(DEV, "--dev")
    started = c.start()
    if UP_TO_DATE not in c.checked(started):
        raise Bad("the development build was offered an older release")
    c.stop(started)
    c.repo.publish(B)
    c.site.latest(f"v{B}")
    c.press(DEV, B)


@case("pulled")
def pulled(c):
    """The release is taken back between the start and the press: up to date, and the banner goes."""
    ready(c)
    c.site.latest(f"v{B}", f"v{A}")
    started = c.start(press=B)
    c.wait_line(re.escape(UP_TO_DATE), started, 90)
    wait_for("the offer is forgotten", lambda: c.ini_get("update_found") in (None, "none", ""), 20)
    c.alive(started)
    c.stop(started)
    c.in_use(A)


@case("tag_mismatch")
def tag_mismatch(c):
    """A release whose files say another version than its tag is not installed."""
    ready(c, install=A)
    c.repo.publish(C, says="90.0.11")
    c.site.latest(f"v{C}")
    c.refused(A, C, "says it is version 90.0.11")


# -- the network

@case("start_answers")
def start_answers(c):
    """Every odd answer at a start: the launcher says it got none and goes on; no release at all is no error."""
    ready(c)
    for answer, want in (("404", ""), ("403", ""), ("429", ""), ("500", ""), ("503", ""), ("elsewhere", ""), ("captive", ""),
                         ("drop", ""), ("slow", ""), ("none", UP_TO_DATE)):
        c.site.latest(answer)
        started = c.start()
        line = c.checked(started)
        c.alive(started)
        c.stop(started)
        c.note(f"{answer}: {line}")
        if want not in line if want else not NO_ANSWER.search(line):
            raise Bad(f"GitHub answers {answer}: the check says {line!r}")
    c.in_use(A)


@case("no_network")
def no_network(c):
    """No network at all: an earlier check's banner stays, nothing can go wrong; the network is back: it works."""
    ready(c)
    c.site.stop()
    started = c.start(press=B)
    c.note("no answer: " + c.unanswered(A, started))
    if PRESSED in c.log_text(started.since):
        raise Bad("the button could be pressed without a network")
    if c.ini_get("update_found") != B:
        raise Bad("the offer was forgotten")
    c.site.start()
    c.press(A, B)


@case("press_answers")
def press_answers(c):
    """The start's check is answered and the press's is not, in every way: said, nothing changed; then it works."""
    ready(c)
    for answer in ("drop", "503", "429", "403", "404", "elsewhere", "captive", "slow"):
        c.site.latest(f"v{B}", answer)
        started = c.start(press=B)
        c.note(f"{answer}: {c.unanswered(A, started)}")
        c.pressed_once(started)
    c.site.latest(f"v{B}")
    c.press(A, B)


def bad_download(c, fault):
    ready(c)
    c.site.fault = fault
    c.refused(A, B)
    c.site.fault = ""
    c.press(A, B)


@case("download_cut")
def download_cut(c):
    """The connection ends in the middle of the download; the next press works."""
    bad_download(c, "cut")


@case("download_damaged")
def download_damaged(c):
    """The download arrives with wrong bytes in it: never built; the next press works."""
    bad_download(c, "damaged")


@case("download_refused")
def download_refused(c):
    """GitHub names the release but its files answer with an error; the next press works."""
    bad_download(c, "503")


@case("download_gone")
def download_gone(c):
    """The release's files are not there; the next press works."""
    bad_download(c, "404")


@case("download_slow")
def download_slow(c):
    """The download stands still for 15 seconds and goes on: the update takes longer and is made."""
    ready(c)
    c.site.fault = "stall"
    c.press(A, B)


# -- the build

def bad_build(c, mode, why):
    ready(c)
    c.mode(mode)
    c.refused(A, B, why)
    if (c.dir / "build-next" / PROGRAM).exists() and info(c.dir / "build-next"):
        raise Bad("the failed build waits to be switched to")
    c.mode("ok")
    c.press(A, B)


@case("build_fails")
def build_fails(c):
    """The compiler stops with an error."""
    bad_build(c, "fail", "The build failed")


@case("build_empty")
def build_empty(c):
    """The build says it is done and made no launcher."""
    bad_build(c, "empty", "made no tpw_launcher")


@case("build_wrong")
def build_wrong(c):
    """The built launcher answers with another version."""
    bad_build(c, "wrong", f"did not answer with version {re.escape(B)}")


# -- the disk

def fill_disk(c, leave_mb):
    """A file that leaves so many MB free on the case's disk."""
    path = c.work / "filler"
    size = shutil.disk_usage(c.work).free - (leave_mb << 20)
    if size <= 0:
        return path
    if WIN:
        done = run(["fsutil", "file", "createnew", path, str(size)])
        if done.returncode:
            raise Bad("fsutil: " + done.text)
    else:
        block = b"\1" * (1 << 20)
        with open(path, "wb") as f:
            for _ in range(size >> 20):
                f.write(block)
    return path


@case("disk_low", disk=True)
def disk_low(c):
    """Too little room for an update: said before anything is fetched; with room again it works."""
    ready(c)
    filler = fill_disk(c, 600)
    c.refused(A, B, "Not enough free space on the disk")
    filler.unlink()
    c.press(A, B)


@case("disk_full", disk=True)
def disk_full(c):
    """The disk runs full in the middle of the build; with room again it works."""
    ready(c)
    c.mode("fill")
    c.refused(A, B, "The build failed")
    (c.dir / "build-next" / "filler").unlink()   # the player makes room
    c.mode("ok")
    c.press(A, B)


@case("read_only")
def read_only(c):
    """The install folder cannot be written to; with the right back it works."""
    ready(c)
    if WIN:
        who = f"{os.environ.get('USERDOMAIN', '.')}\\{os.environ['USERNAME']}"

        def lock():
            done = run(["icacls", c.dir, "/deny", f"{who}:(WD,AD)"])
            if done.returncode:
                raise Bad("icacls: " + done.text)

        def unlock():
            run(["icacls", c.dir, "/remove:d", who])
    else:
        def lock():
            c.dir.chmod(0o555)

        def unlock():
            c.dir.chmod(0o755)
    c.held.append(unlock)
    lock()
    c.refused(A, B)
    unlock()
    c.press(A, B)


@case("held_short", on=WIN)
def held_short(c):
    """Something (a virus scanner) holds a file of the old launcher open for 2 seconds after it closed."""
    ready(c)
    held = open(c.dir / "build" / "install-info.txt", "rb")
    started = c.start(press=B)

    def let_go():
        started.ended.wait(SWITCH_SECONDS)
        time.sleep(2)
        held.close()
    threading.Thread(target=let_go, daemon=True).start()
    c.press(A, B, start=started)


@case("held_long", on=WIN)
def held_long(c):
    """A file of the old launcher stays open: nothing is switched, the old launcher opens again and says so."""
    ready(c)
    held = open(c.dir / "build" / "install-info.txt", "rb")
    c.held.append(held.close)
    started = c.start(press=B)
    c.reopened(A, started, "Close it and try again")
    held.close()
    c.stop()
    c.press(A, B)


# -- ended half way

@case("quit_while_checking")
def quit_while_checking(c):
    """The player closes the launcher while GitHub has not answered yet: it does not wait for the answer."""
    ready(c)
    c.site.latest("slow")
    asked = len(c.site.asked)
    started = c.start(real=WIN)   # a window to close
    wait_for("the launcher asks GitHub", lambda: len(c.site.asked) > asked, 60)
    time.sleep(1)
    since = time.monotonic()
    c.quit(started)
    took = time.monotonic() - since
    c.note(f"all of it is gone after {took:.1f} seconds")
    if took > 15:   # the answer takes 25
        raise Bad("the launcher waited for GitHub's answer")
    c.in_use(A)
    c.site.latest(f"v{B}")
    c.press(A, B)


@case("quit_while_updating")
def quit_while_updating(c):
    """The player closes the launcher while the update is built: the build ends too, and the next press works."""
    ready(c)
    c.mode("hold")
    started = c.start(press=B, real=WIN)   # a window to close
    c.building(started)
    c.quit(started)
    c.mode("ok")   # a build that still ran would go on now
    time.sleep(3)
    if (c.dir / "build-next" / PROGRAM).exists():
        raise Bad("the build went on without the launcher")
    c.in_use(A)
    c.press(A, B)


@case("power_cut_building")
def power_cut_building(c):
    """The computer goes off while the update is built."""
    ready(c)
    c.mode("hold")
    started = c.start(press=B)
    c.building(started)
    c.note(f"{c.power_cut(started)} programs ended at once")
    c.mode("stop")
    time.sleep(1)
    c.in_use(A)
    c.mode("ok")
    c.press(A, B)


@case("power_cut_unpacking")
def power_cut_unpacking(c):
    """The computer goes off while git unpacks the new version's files over the old one's."""
    ready(c, install=A)
    c.repo.publish(C, extra=[(".gitattributes", "zz-last.txt filter=slow\n"), ("zz-last.txt", "the last file\n")])
    c.site.latest(f"v{C}")
    mark, source = c.work / "unpacking", c.dir / "source"
    slow = f"touch '{mark.as_posix()}'; sleep 600; cat"
    if run(["git", "-C", source, "config", "filter.slow.smudge", slow]).returncode:
        raise Bad("the slow filter could not be set")
    started = c.start(press=C)
    wait_for("git unpacks the last file", mark.exists, 120)
    c.note(f"{c.power_cut(started)} programs ended at once")
    if not WIN:
        run(["pkill", "-9", "-f", str(mark)])
    c.in_use(A)
    run(["git", "-C", source, "config", "--unset", "filter.slow.smudge"])
    c.press(A, C)


@case("power_cut_switching")
def power_cut_switching(c):
    """The computer goes off between the switch's two moves: `themepark` opens the old version, and a press works."""
    ready(c)
    done, result = c.script(c.dir / "source" / SCRIPT, "--update", "--stage", "--dir", c.dir)
    if done.returncode:
        raise Bad(f"the update could not be made ready: {result}")
    os.rename(c.dir / "build", c.dir / "build-prev")
    since = c.log_size()
    c.themepark()
    c.opened(A, since)
    c.stop()
    c.in_use(A)
    c.press(A, B)


# -- where the launcher is

# (on Linux the install script refuses a folder with the signs, which break the build there)
@case("path_spaces", home="Home of a player" if LINUX else "Home of a 'player' & (co)")
def path_spaces(c):
    """A user folder with spaces and signs in its name."""
    ready(c)
    c.press(A, B)


@case("path_accents", home="José Müller")
def path_accents(c):
    """A user folder with letters outside ASCII."""
    ready(c)
    c.press(A, B)


@case("path_scripts", home="Łukasz 東京 Юля")
def path_scripts(c):
    """A user folder with letters of several scripts, which no single Windows code page has."""
    ready(c)
    c.press(A, B)


@case("path_long", home="/".join(["a-long-folder-name-0123456789-0123456789"] * (2 if WIN else 8)))
def path_long(c):
    """A user folder deep down (Windows: the longest its own programs still start from; elsewhere over 300 letters)."""
    ready(c)
    c.press(A, B)


@case("other_drive", on=WIN, disk=True)
def other_drive(c):
    """The user folder is on another drive than Windows."""
    ready(c)
    c.press(A, B)


# -- how the player has the launcher

@case("plain_download", on=LINUX)
def plain_download(c):
    """The program of a release's package, unpacked somewhere: the button opens the release's page and changes nothing."""
    folder = c.home / "Downloads" / "STP-TPW-Launcher"
    folder.mkdir(parents=True)
    shutil.copy2(c.store / A / PROGRAM, folder / PROGRAM)
    before = snapshot(folder)
    c.repo.publish(B)
    c.seed()
    opened = c.work / "opened.txt"
    stub = c.work / "path" / "xdg-open"
    stub.parent.mkdir()
    stub.write_text(f"#!/bin/sh\nprintf '%s\\n' \"$*\" >>'{opened}'\n")
    stub.chmod(0o755)
    c.env["PATH"] = f"{stub.parent}:{c.env['PATH']}"
    started = c.start(press=B, program=folder / PROGRAM)
    page = wait_for("a page opens", lambda: read(opened).strip(), 90)
    c.note(f"opens {page.splitlines()[0]}")
    c.alive(started)
    kill(started.pid)
    if f"github.com/{SLUG}/releases" not in page:
        raise Bad("that is not the release's page")
    if snapshot(folder) != before or c.dir.exists():
        raise Bad("something was installed or changed")


@case("mac_app", on=MAC, real_mac=True)
def mac_app(c):
    """The application in the real /Applications, opened the way the Dock and Finder do, and opened so by the switch."""
    names = ["TPW_NET_CURL", "TPW_INSTALL_REPO", "TPW_INSTALL_VIEW", "TPW_E2E_BASE", "TPW_E2E_STORE", "TPW_E2E_MODE", "NO_PROXY"]
    c.held.append(lambda: [run(["launchctl", "unsetenv", name]) for name in names])
    c.held.append(c.stop)   # before its files go: without them it is not found, and `open` only brings it to the front
    c.held.append(lambda: [remove_tree(p) for p in (c.apps / "STP:TPW Launcher.app", c.dir, c.data)])
    for name in names:   # what an application opened by the Mac itself is given
        run(["launchctl", "setenv", name, c.env[name]])
    ready(c)
    if c.launchers():
        raise Bad(f"a launcher of an earlier run is still open: {c.launchers()}")
    c.ini(update_found=B)
    since = c.log_size()
    clicks = [x for frame in range(60, 2400, 90) for x in ("--window-click", f"{PRESS}@{frame}")]
    done = run(["open", c.apps / "STP:TPW Launcher.app", "--args", "--window-size", "1000x720"] + clicks)
    if done.returncode:
        raise Bad("open: " + done.text)
    pid = wait_for("the application opens", lambda: [int(p) for v, p in HEADER.findall(c.log_text(since)) if v == A], 90)[0]
    started = Started(None, pid, since)

    def watch():
        while [1 for p, _ in processes() if p == pid]:
            time.sleep(0.1)
        started.ended.set()
    threading.Thread(target=watch, daemon=True).start()
    new = c.press(A, B, start=started)
    shown = wait_for("the new launcher's window", lambda: launcher_windows([new], B), 60)
    if shown != 1:
        raise Bad(f"{shown} launcher windows are on the screen")
    c.note("one window of the new version is on the screen")


def old_release(version):
    def old(c):
        c.repo.publish(version)
        c.site.latest(f"v{version}")
        c.install(version)
        c.repo.publish(B)
        c.site.latest(f"v{B}")
        c.press(version, B)
    old.__doc__ = f"The launcher of release {version}, as players have it, updates to this checkout's layout."
    return old


def add_old_releases(store):
    for folder in sorted(Path(store).iterdir()):
        if re.fullmatch(r"0\.\d+\.\d+", folder.name) and (folder / PROGRAM).is_file():
            CASES[f"old_{folder.name}"] = (old_release(folder.name), {})


# ---- building the launchers, and running the cases

def build(store, versions):
    """The launchers of the versions, built from this checkout with TPW_UPDATE_TEST_HOOKS on. The checkout is a runner's:
    its CMakeLists.txt and launcher/VERSION.txt are changed."""
    lists = TOP / "CMakeLists.txt"
    text = lists.read_bytes().decode("utf-8")
    text, turned = re.subn(r"(?m)^( *option\(TPW_UPDATE_TEST_HOOKS .*) OFF\)(\r?)$", r"\1 ON)\2", text)
    if turned != 1 and not re.search(r"(?m)^ *option\(TPW_UPDATE_TEST_HOOKS .* ON\)", text):
        raise Bad("CMakeLists.txt has no option TPW_UPDATE_TEST_HOOKS to turn on")
    lists.write_bytes(text.encode("utf-8"))
    for version in versions:
        say(f"== the launcher {version}")
        (TOP / "launcher" / "VERSION.txt").write_bytes((version + "\n").encode())
        steps = [["make", "launcher"]]
        if WIN:
            steps = [["cmd.exe", "/d", "/c", "build.cmd", "TOOLS=fetch"]]
        elif LINUX:
            steps = [["cmake", "-S", ".", "-B", "build", "-G", "Ninja"], ["cmake", "--build", "build", "--target", "tpw_launcher"]]
        for step in steps:
            if subprocess.run(step, cwd=TOP, stdin=subprocess.DEVNULL).returncode:
                raise Bad(f"{' '.join(step)} failed")
        folder = Path(store) / version
        folder.mkdir(parents=True, exist_ok=True)
        shutil.copy2(TOP / "build" / PROGRAM, folder / PROGRAM)
        out = run([folder / PROGRAM, "--version"]).text
        if f" v{version}" not in (out.splitlines() or [""])[0] + "\n" or not out.startswith(f"STP/TPW Launcher v{version}"):
            raise Bad(f"the launcher built as {version} answers {out!r}")


def small_disk(path):
    """The top of a small disk of its own: the disk cases fill it, so never a folder of a disk that is used."""
    path = Path(path).resolve()
    top = os.path.ismount(path) and path != Path(path.anchor) or (WIN and path == Path(path.anchor))
    if not top or shutil.disk_usage(path).total > 8 << 30:
        raise Bad(f"--disk {path} is not the top of a disk of at most 8 GB")
    return path


class PathEntry:
    """The user's Path in the registry, which install.ps1 adds to for real: put back at the end."""

    def __enter__(self):
        if WIN:
            import winreg
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, "Environment") as key:
                try:
                    self.was = winreg.QueryValueEx(key, "Path")
                except OSError:
                    self.was = None

    def __exit__(self, *_):
        if WIN:
            import winreg
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, "Environment", 0, winreg.KEY_SET_VALUE) as key:
                if self.was:
                    winreg.SetValueEx(key, "Path", 0, self.was[1], self.was[0])
                else:
                    try:
                        winreg.DeleteValue(key, "Path")
                    except OSError:
                        pass


def allowed(store):
    """Real launchers open windows and are killed: on a CI runner only. A store of stand-ins may run anywhere."""
    if os.environ.get("GITHUB_ACTIONS") == "true":
        return True
    programs = [p / PROGRAM for p in Path(store).iterdir() if (p / PROGRAM).is_file()]
    return bool(programs) and all(b"tpw-e2e-stand-in-launcher" in p.read_bytes() for p in programs)


def run_case(name, work, store, disk):
    """One case: "" when it passed, else its failure."""
    function, setup = CASES[name]
    setup = dict(setup)
    on_disk = setup.pop("disk", False)
    if on_disk and not disk:
        raise Skip("it needs --disk")
    if setup.get("real_mac") and os.environ.get("GITHUB_ACTIONS") != "true":
        raise Skip("it uses the real /Applications: on a CI runner only")
    say(f"\n== {name}: {' '.join((function.__doc__ or '').split())}")
    began, failure, c = time.monotonic(), "", None
    try:
        c = Case(name, Path(disk if on_disk else work) / f"c-{name}", store, **setup)
        function(c)
        odd = [line for line in c.site.asked if line.startswith("unexpected")]
        if odd:
            raise Bad(f"the launcher or its script asked for something else: {odd}")
    except Bad as e:
        failure = str(e)
    except Exception as e:   # a fault of the test itself is a failure too
        failure = f"{type(e).__name__}: {e}"
        say(traceback.format_exc())
    if c:
        if failure:
            try:
                c.tell()
            except Exception:
                say(traceback.format_exc())
        c.close()
        remove_tree(c.work)
    if failure:
        say(f"::error::[{name}] {' '.join(failure.split())}")
    say(f"== {name}: {'FAILED' if failure else 'ok'} ({time.monotonic() - began:.0f} s)")
    return failure


def main():
    for stream in (sys.stdout, sys.stderr):   # a Windows runner's own code page has not every letter of the cases' names
        stream.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(description="The launcher's Update and Relaunch, end to end.")
    parser.add_argument("cases", nargs="*", metavar="CASE", help="the cases to run (default: all), or: build VERSION...")
    parser.add_argument("--store", help="the launchers, each in a folder named as its version")
    parser.add_argument("--work", help="an empty folder for the cases")
    parser.add_argument("--disk", help="the top of a small disk of its own, for the cases that fill one")
    parser.add_argument("--runs", type=int, default=1, help="how often each case runs")
    parser.add_argument("--part", default="1/1", metavar="I/N", help="only every Nth case, from the Ith")
    parser.add_argument("--no-skip", action="store_true", help="a case that cannot run here is a failure")
    parser.add_argument("--list", action="store_true")
    o = parser.parse_args()
    if o.store and o.cases[:1] != ["build"]:
        add_old_releases(o.store)
    if o.list:
        for name, (function, _) in CASES.items():
            say(f"{name}: {' '.join((function.__doc__ or '').split())}")
        return 0
    if o.cases[:1] == ["build"]:
        if os.environ.get("GITHUB_ACTIONS") != "true":
            parser.error("build changes the checkout: on a CI runner only")
        build(Path(o.store).resolve(), o.cases[1:] or [A, DEV, B, C])
        return 0
    if not o.store or not o.work:
        parser.error("--store and --work are needed")
    store = Path(o.store).resolve()
    if not allowed(store):
        parser.error("real launchers open windows here: on a CI runner only (GITHUB_ACTIONS)")
    unknown = [name for name in o.cases if name not in CASES]
    if unknown:
        parser.error(f"no such case here: {', '.join(unknown)}")
    try:
        disk = small_disk(o.disk) if o.disk else None
    except Bad as e:
        parser.error(str(e))
    part, parts = (int(n) for n in o.part.split("/"))
    names = (o.cases or list(CASES))[part - 1::parts]
    green, skipped, failures = dict.fromkeys(names, 0), {}, []
    Path(o.work).mkdir(parents=True, exist_ok=True)
    with PathEntry():
        for turn in range(1, o.runs + 1):
            if o.runs > 1:
                say(f"\n======== run {turn} of {o.runs}")
            for name in names:
                faulthandler.dump_traceback_later(1500, exit=True)   # a case that stands still says where
                try:
                    failure = run_case(name, Path(o.work).resolve(), store, disk)
                except Skip as why:
                    skipped[name] = str(why)
                    if o.no_skip:
                        failures.append(f"{name} (run {turn}): not run, {why}")
                    continue
                if failure:
                    failures.append(f"{name} (run {turn}): {' '.join(failure.split())}")
                else:
                    green[name] += 1
    faulthandler.cancel_dump_traceback_later()
    say("\n======== result")
    for name in names:
        say(f"{name}: not run ({skipped[name]})" if name in skipped else f"{name}: {green[name]} of {o.runs} green")
    for line in failures:
        say("FAILED " + line)
    say(f"update_e2e: {len(names) - len(skipped)} cases, {o.runs} runs each, {len(failures)} failures, {len(skipped)} not run")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
