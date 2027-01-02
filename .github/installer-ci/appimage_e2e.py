#!/usr/bin/env python3
"""The AppImage's "Update and Relaunch", from the press to the new version's window, with real AppImages on Linux.

Every case puts an AppImage in a folder, as a player keeps one, starts it, presses its button (scripted clicks in its own
window: the code a player's press runs) and looks at what is left: the new version open, exactly one, from the same file,
and nothing else in the folder. The other cases break one thing each: the folder, the file, the download, the disk, the
new version itself, the power. Each must leave a launcher that works, and say why.

    appimage_e2e.py build --store DIR                 build the AppImages (devtools/appimage.sh, this checkout)
    appimage_e2e.py prepare --store DIR               this machine: what stands in for GitHub (below)
    appimage_e2e.py --store DIR --work DIR [CASE...]  run the cases (all of them without a name), inside xvfb-run
    appimage_e2e.py --list                            the cases

The launchers are the ones players get: no test settings are compiled in (devtools/check_update_hooks.py). So the
internet is stood in for outside them: /etc/hosts sends github.com and its download hosts to 127.0.0.1, where this script
answers over HTTPS with a certificate the machine was told to trust, and the launcher asks with the machine's own curl,
or its own wget with /usr/bin/curl moved away. Only the broken versions are made here: the release's AppImage with
another program in it.

`prepare` changes the machine and the cases open windows, mount disks and move curl, so all of it runs on a CI runner
only (GITHUB_ACTIONS). Python 3.9 or newer; packages: xvfb, x11-utils, fuse3, openssl, curl, wget, dosfstools, imagemagick.
"""
import argparse
import faulthandler
import hashlib
import os
import re
import shutil
import signal
import ssl
import subprocess
import sys
import threading
import time
import traceback
from pathlib import Path

import update_e2e as e2e
from update_e2e import A, B, C, DEV, SLUG, Bad, kill, launcher_windows, processes, read, remove_tree, run, say, sha, wait_for

TOP = e2e.TOP
HOSTS = ["github.com", "www.github.com", "raw.githubusercontent.com", "objects.githubusercontent.com",
         "release-assets.githubusercontent.com"]
TOOLS = {"curl": Path("/usr/bin/curl"), "wget": Path("/usr/bin/wget")}
PRESS_PAGE = "940,100"   # "Update", the shorter button that opens the release page, in a 1000x720 window
OPEN_SECONDS = 120       # how long the old launcher waits for the new one's first picture (kOpenSeconds)

# The versions that are B by name and do not work: what they do when they are started (--version answers as B's does).
BROKEN = {
    "ends": 'case "${1:-}" in --version) printf "STP/TPW Launcher v%s\\nbuild: broken\\n"; exit 0 ;; esac\nexit 7\n' % B,
    "hangs": 'case "${1:-}" in --version) printf "STP/TPW Launcher v%s\\nbuild: broken\\n"; exit 0 ;; esac\nsleep 900\n' % B,
    "mute": "exit 127\n",
    "other": 'printf "STP/TPW Launcher v%s\\nbuild: broken\\n"\n' % A,
}


def asset(version):
    return f"STP-TPW-Launcher-{version}-x86_64.AppImage"


def sudo(*args):
    done = run(["sudo", "-n"] + list(args))
    if done.returncode:
        raise Bad(f"sudo {' '.join(str(a) for a in args)}: {done.text}")


# ---- before the cases

def build(store):
    """Every version's AppImage with the script that makes the released one; then the broken ones."""
    version_file = TOP / "launcher" / "VERSION.txt"
    was = version_file.read_bytes()
    try:
        for version in (A, C, DEV, B):   # B last: the broken ones are made of its AppDir
            version_file.write_text(version + "\n")
            subprocess.run(["sh", str(TOP / "devtools" / "appimage.sh"), str(store / version / asset(version))], check=True)
    finally:
        version_file.write_bytes(was)
    work = TOP / "build" / "appimage"
    for name, script in BROKEN.items():
        appdir = work / "AppDir-broken"
        remove_tree(appdir)
        shutil.copytree(work / "AppDir", appdir, symlinks=True)
        (appdir / "AppRun").unlink()
        (appdir / "AppRun").write_text("#!/bin/sh\n" + script)
        (appdir / "AppRun").chmod(0o755)
        (store / name).mkdir(parents=True)
        subprocess.run([str(work / "tools" / "appimagetool-x86_64.AppImage"), "--no-appstream", "--runtime-file",
                        str(work / "tools" / "runtime-x86_64"), str(appdir), str(store / name / asset(B))], check=True,
                       env=dict(os.environ, ARCH="x86_64", VERSION=B, APPIMAGE_EXTRACT_AND_RUN="1"))


def prepare(store):
    """GitHub's names on this machine, two certificates for them (one trusted, one not), and its HTTPS port."""
    tls = store / "tls"
    remove_tree(tls)
    tls.mkdir(parents=True)
    names = ",".join("DNS:" + host for host in HOSTS)
    (tls / "server.ext").write_text(f"basicConstraints=CA:FALSE\nsubjectAltName={names}\nextendedKeyUsage=serverAuth\n")

    def openssl(*args):
        done = run(["openssl"] + list(args), cwd=tls)
        if done.returncode:
            raise Bad(f"openssl {args[0]}: {done.text}")
    for name in ("trusted", "stranger"):
        openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "3", "-subj", f"/CN=tpw e2e {name}", "-addext",
                "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign,cRLSign", "-keyout",
                f"{name}-ca.key", "-out", f"{name}-ca.crt")
        openssl("req", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=github.com", "-keyout", f"{name}.key", "-out", f"{name}.csr")
        openssl("x509", "-req", "-in", f"{name}.csr", "-CA", f"{name}-ca.crt", "-CAkey", f"{name}-ca.key", "-CAcreateserial",
                "-days", "3", "-extfile", "server.ext", "-out", f"{name}.crt")
    sudo("cp", tls / "trusted-ca.crt", "/usr/local/share/ca-certificates/tpw-e2e.crt")
    sudo("update-ca-certificates")
    sudo("sysctl", "-q", "-w", "net.ipv4.ip_unprivileged_port_start=443")
    for host in HOSTS:
        sudo("sh", "-c", f"echo '127.0.0.1 {host}' >>/etc/hosts")


# ---- what stands in for GitHub

class Answers(e2e.Answers):
    def do_GET(self):
        site, path = self.server.site, self.path.partition("?")[0]
        host = self.headers.get("Host", "")
        try:
            if path == f"/{SLUG}/releases/latest":
                self.latest(site.next_latest())
            elif path == f"/{SLUG}/main/online.txt":
                self.reply(404, b"404: Not Found")   # as it is today: the game keeps the address it has
            elif path.startswith(f"/{SLUG}/releases/download/v") and host == "github.com":
                self.release(path)
            elif path.startswith("/e2e-asset/") and host == "release-assets.githubusercontent.com":
                self.asset(path)
            else:
                site.note(f"unexpected {self.command} {host}{self.path}")
                self.reply(404)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError, ssl.SSLError):
            self.close_connection = True

    def release(self, path):
        """GitHub sends a download on to another host of its own."""
        site, (version, name) = self.server.site, path.split("/")[-2:]
        fault = site.sums if name == "SHA256SUMS.txt" else site.fault
        site.note(f"release: {version} {name} {fault}")
        there = name == "SHA256SUMS.txt" or (site.files.get(version[1:]) and name == asset(version[1:]))
        if version[1:] not in site.files or not there or fault == "404":
            self.reply(404, b"Not Found")
        elif fault == "503":
            self.reply(503, b"<html>try again</html>")
        elif fault == "http":   # somebody in between takes the download off HTTPS
            self.reply(302, headers=[("Location", f"http://release-assets.githubusercontent.com/e2e-asset/{version}/{name}")])
        else:
            self.reply(302, headers=[("Location", f"https://release-assets.githubusercontent.com/e2e-asset/{version}/{name}")])

    def asset(self, path):
        site, (version, name) = self.server.site, path.split("/")[-2:]
        if name == "SHA256SUMS.txt":
            self.reply(200, site.sums_text(version[1:]).encode())
            return
        body, fault = Path(site.files[version[1:]]).read_bytes(), site.fault
        site.note(f"asset: {version} {name} {len(body)} bytes {fault}")
        half = len(body) // 2
        if fault == "damaged":
            self.reply(200, body[:half] + bytes(b ^ 0x55 for b in body[half:half + 4000]) + body[half + 4000:])
        elif fault in ("cut", "stall", "hold"):
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body[:half])
            self.wfile.flush()
            site.halfway.set()
            if fault == "cut":
                self.drop()
                return
            if fault == "stall":   # nothing more comes, and the line stays open
                site.closing.wait(60)
                self.close_connection = True
                return
            while site.fault == "hold":   # slow, but never still, until the case lets it go on
                self.wfile.write(body[half:half + 500])
                self.wfile.flush()
                half += 500
                time.sleep(0.2)
            self.wfile.write(body[half:])
        else:
            self.reply(200, body)


class Site:
    """The newest release (one answer per question, the last one for good), the releases' files, and their faults."""

    def __init__(self, tls):
        self.tls, self.asked, self.files = Path(tls), [], {}
        self.answers, self.fault, self.sums = [f"v{B}"], "", ""
        self.closing, self.halfway = threading.Event(), threading.Event()
        self.server = None
        self.start()

    def start(self, certificate="trusted"):
        self.closing.clear()
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(self.tls / f"{certificate}.crt", self.tls / f"{certificate}.key")
        self.server = e2e.http.server.ThreadingHTTPServer(("127.0.0.1", 443), Answers)
        # the handshake belongs to each connection's own thread: one that says nothing holds up no other
        self.server.socket = context.wrap_socket(self.server.socket, server_side=True, do_handshake_on_connect=False)
        self.server.handle_error = lambda *_: None
        self.server.daemon_threads = True
        self.server.site = self
        threading.Thread(target=self.server.serve_forever, kwargs={"poll_interval": 0.1}, daemon=True).start()

    def stop(self):
        if self.server:
            self.fault = "" if self.fault == "hold" else self.fault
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

    def sums_text(self, version):
        """SHA256SUMS.txt as release.yml's sha256sum writes it, over every file of the release."""
        file = self.files[version]
        lines = [f"{hashlib.sha256(name.encode()).hexdigest()}  {name}"
                 for name in (f"STP-TPW-Launcher-{version}-linux-x86_64.tar.gz", "install.sh")]
        if file and self.sums != "unnamed":
            lines.insert(1, f"{hashlib.sha256(b'another file').hexdigest() if self.sums == 'wrong' else sha(file)}  {asset(version)}")
        return "\n".join(lines) + "\n"


# ---- one case

STARTED = re.compile(r"update: version (\S+) is started; waiting for its first picture")
OPENED = re.compile(r"update: version (\S+) has opened")
SWAPPED = re.compile(r"update: (.*) is version (\S+) now; the old one is (.*) until the new one has opened")
NOT_OPENED = re.compile(r"update: version (\S+) ((?:ended with exit code|had no window after|could not be started).*)")
PUT_BACK = "The new version did not open, so the old one was put back"
CANNOT = re.compile(r"update: this is the AppImage (.*), which cannot be replaced: (.*)")


class Case(e2e.Case):
    """A player's folder with an AppImage in it, and the player's files. (e2e.Case: an install of the script's.)"""

    def __init__(self, name, work, store, pictures=None, disk=None, folder="Applications"):
        self.name, self.store, self.pictures, self.disk = name, Path(store), pictures, disk
        self.work = Path(work)
        remove_tree(self.work)
        self.work.mkdir(parents=True)
        self.work = Path(os.path.realpath(self.work))
        self.starts, self.held, self.files = 0, [], {}
        self.home, self.tmp, self.bin = self.work / "home", self.work / "tmp", self.work / "bin"
        for made in (self.home, self.tmp, self.bin):
            made.mkdir()
        self.pages = self.work / "pages.txt"   # what the player's browser was asked to open
        (self.bin / "xdg-open").write_text(f'#!/bin/sh\nprintf "%s\\n" "$1" >>"{self.pages}"\n')
        (self.bin / "xdg-open").chmod(0o755)
        self.dir = Path(disk) if disk else self.home / folder
        self.dir.mkdir(exist_ok=True)
        self.file = self.dir / asset(A)
        self.env = {k: v for k, v in os.environ.items()
                    if not k.startswith(("TPW_", "APP", "ARGV0", "OWD", "XDG_DATA", "XDG_CONFIG")) and k != "CI"}
        # TPW_NET_CURL: a test setting no released launcher has; here it must change nothing.
        self.env.update(HOME=str(self.home), TMPDIR=str(self.tmp), PATH=f"{self.bin}:{os.environ['PATH']}",
                        SDL_AUDIO_DRIVER="dummy", TPW_NET_CURL="/bin/false")
        self.data = self.home / ".local" / "share" / e2e.DATA_NAME
        self.log = self.data / "logs" / "launcher.log"
        self.data.mkdir(parents=True)
        self.seed()
        self.site = Site(self.store / "tls")
        for version in (A, B, C):
            self.site.files[version] = self.store / version / asset(version)

    # -- the machine

    def without(self, *tools):
        """The programs are not on this machine for the rest of the case."""
        for name in tools:
            path, away = TOOLS[name], self.work / (name + "-away")
            sudo("mv", path, away)
            self.held.append(lambda path=path, away=away: sudo("mv", away, path))
            if path.exists() or os.path.exists("/bin/" + name):
                raise Bad(f"{name} is still on this machine")
        self.note(f"not on this machine: {', '.join(tools)}")

    def put(self, version=A, file=None):
        """The player's AppImage: downloaded and made runnable."""
        self.file = Path(file or self.file)
        self.file.parent.mkdir(parents=True, exist_ok=True)
        part = self.work / "put.part"
        shutil.copyfile(self.store / version / asset(version), part)
        part.chmod(0o755)
        shutil.move(str(part), str(self.file))
        self.was = self.listing()
        return self.file

    def listing(self):
        """What the AppImage's folder holds, by name: links as links, files by their contents."""
        return {p.name: f"-> {os.readlink(p)}" if p.is_symlink() else sha(p) if p.is_file() else "folder"
                for p in sorted(self.file.parent.iterdir())}

    def is_version(self, version, file=None):
        """The AppImage's file is this version's, runnable, and the folder holds nothing it did not hold before."""
        file = Path(file or self.file)
        if sha(file) != sha(self.store / version / asset(version)):
            raise Bad(f"{file} is not the AppImage of {version}")
        if not os.access(file, os.X_OK):
            raise Bad(f"{file} cannot be run")
        now = self.listing()
        if sorted(now) != sorted(self.was):
            raise Bad(f"the folder holds {sorted(now)}; it held {sorted(self.was)}")
        # (in a temporary folder of its own: extracted, it would take down the folder that a launcher runs from)
        asked = self.work / "asked"
        asked.mkdir(exist_ok=True)
        said = run([file, "--version"], env=dict(self.env, TMPDIR=str(asked)), timeout=60).text
        if said.splitlines()[:1] != [f"STP/TPW Launcher v{version}"]:
            raise Bad(f"{file} --version answers {said!r}")
        self.same_files()

    def picture(self, name):
        """The screen, for a person to look at (the run's artifact)."""
        if self.pictures:
            Path(self.pictures).mkdir(parents=True, exist_ok=True)
            run(["import", "-window", "root", Path(self.pictures) / f"{self.name}-{name}.png"], timeout=60)

    # -- the launcher

    def start(self, press=None, file=None, at=e2e.PRESS, env=(), args=(), later=False):
        """Starts the AppImage; press: the version its banner offers from an earlier check, and its button is pressed (see
        e2e.Case.start). later: some frames later (a runner draws about eight a second), for a case that changes something first (changes())."""
        argv = [str(file or self.file), "--window-size", "1000x720"]
        if press:
            self.ini(update_found=press)
            for frame in range(300 if later else 60, 6000 if later else 2400, 90):
                argv += ["--window-click", f"{at}@{frame}"]
        self.starts += 1
        since = self.log_size()
        with open(self.work / f"start-{self.starts}.txt", "wb") as out:
            process = subprocess.Popen(argv + list(args), cwd=self.home, env=dict(self.env, **dict(env)), stdin=subprocess.DEVNULL,
                                       stdout=out, stderr=subprocess.STDOUT)
        return e2e.Started(process, process.pid, since)

    def launchers(self):
        """The pid of every launcher that runs out of an AppImage (mounted or extracted in this case's temporary folder)."""
        return [pid for pid, path in processes() if path.startswith(str(self.tmp) + "/") and path.endswith("/tpw_launcher")]

    def strays(self):
        """Every process that has to do with this case: the launchers, and what the broken versions run."""
        found = []
        for name in os.listdir("/proc"):
            if name.isdigit() and int(name) != os.getpid():
                try:
                    told = Path(f"/proc/{name}/environ").read_bytes()
                except OSError:
                    continue
                if f"TMPDIR={self.tmp}".encode() in told.split(b"\0"):
                    found.append(int(name))
        return found

    def stop(self, *_):
        """The player closes every launcher: each ends by itself."""
        told = set()

        def closed():   # (one may be opening right now)
            for pid in self.launchers():
                if pid not in told:
                    told.add(pid)
                    try:
                        os.kill(pid, signal.SIGTERM)
                    except OSError:
                        pass
            return not self.launchers()
        wait_for("the launchers close when told to", closed, 60)
        # and the AppImage takes down what it had mounted or extracted
        wait_for("nothing is left of them", lambda: not self.strays(), 30)

    def changes(self, started):
        """A launcher started with later=True knows its file and its check is done; its button is not pressed yet."""
        self.found(started)
        if e2e.PRESSED in self.log_text(started.since):
            raise Bad("the button was pressed before the case could change anything")

    def found(self, started, version=B):
        line = self.checked(started)
        if f"found version {version}" not in line:
            raise Bad(f"the start's check says: {line}")

    def opened(self, version, since, others=(), seconds=90):
        """The version's launcher opened by itself: exactly one, with one window, and it stays. Its pid."""
        def look():
            for found, pid in reversed(e2e.HEADER.findall(self.log_text(since))):   # (one that is closing may be there still)
                if found == version and int(pid) in self.launchers() and int(pid) not in others:
                    return int(pid)
            return None
        pid = wait_for(f"the launcher {version} opens by itself", look, seconds)
        wait_for(f"the window of {version}", lambda: launcher_windows([pid], version), 60)
        wait_for("the launcher before it is gone", lambda: [p for p in self.launchers() if p not in others] == [pid], 30)
        time.sleep(2)
        now = [p for p in self.launchers() if p not in others]
        if now != [pid]:
            raise Bad(f"exactly one launcher had to be open: {now} (the new one is {pid})")
        if not others and launcher_windows([pid], version) != 1:
            raise Bad(f"{launcher_windows([pid], version)} windows of {version} are on the screen")
        return pid

    def press(self, old, new, start=None, others=(), downloaded=True, **more):
        """One press in `old` and everything that must come of it: `new` is open from the same file, which it is now."""
        started = start or self.start(press=new, **more)

        def look():
            text = self.log_text(started.since)
            wrong = e2e.FAILED.search(text) or e2e.NO_ANSWER.search(text) or NOT_OPENED.search(text) or \
                e2e.SWITCH_FAILED.search(text)
            if wrong:
                raise Bad(f"the press came to nothing: {wrong.group(0)}")
            return started.ended.is_set()
        wait_for("the old launcher closes by itself after the press", look, 240)
        if started.code:
            raise Bad(f"the old launcher ended with exit code {started.code}")
        text = self.log_text(started.since)
        if text.count(e2e.PRESSED) != 1:
            raise Bad(f"the button was pressed {text.count(e2e.PRESSED)} times")
        if downloaded and (not SWAPPED.search(text) or OPENED.findall(text) != [new]):
            raise Bad("the log does not say that the file was replaced and the new version has opened")
        pid = self.opened(new, started.since, list(others) + [started.pid])
        self.is_version(new)
        self.note(f"{old} closed and {new} opened by itself, from {self.file.name}")
        return pid

    def refused(self, version, why, start=None, seconds=120, **more):
        """A press whose update cannot be made: the launcher says why, stays open, and nothing changed."""
        started = start or self.start(press=more.pop("offer", B), **more)
        reason = self.wait_line(e2e.FAILED, started, seconds, "why the update did not finish").group(1)
        self.picture("says")
        self.alive(started)
        if reason != why:
            raise Bad(f"the launcher says {reason!r}, not {why!r}")
        self.note(f"the launcher says: Not updated: {reason}")
        self.stop()
        self.is_version(version)

    def put_back(self, started, why, seconds, ends=True):
        """The new version did not open: the old one is back in its file, open again, and says so. ends: in a process of
        its own (extracted, it takes the first one's place)."""
        reason = self.wait_after(NOT_OPENED, started.since, seconds).group(2)
        self.note(f"the new version {reason}")
        if not re.search(why, reason):
            raise Bad(f"the log had to say {why!r}")
        said = self.wait_after(e2e.SWITCH_FAILED, started.since, 60).group(1)
        if said != PUT_BACK:
            raise Bad(f"the launcher that opened again says {said!r}")
        if ends:
            wait_for("the first launcher has ended", started.ended.is_set, 30)
        self.opened(A, started.since, [started.pid])
        self.picture("put-back")
        self.is_version(A)
        self.note(f"{A} is open again and says: Not updated: {said}")

    def page(self, started):
        """The button reads "Update": a press opens the release page in the browser, and nothing else happens."""
        url = wait_for("the release page is opened", lambda: read(self.pages).split(), 60)[0]
        if url != f"https://github.com/{SLUG}/releases/tag/v{B}":
            raise Bad(f"the button opened {url}")
        self.picture("page")
        self.alive(started)
        if e2e.PRESSED in self.log_text(started.since):
            raise Bad("the launcher tried to update itself")
        self.note(f"the button opened {url}")

    def close(self):
        if self.site.fault == "hold":
            self.site.fault = ""
        for _ in range(3):
            for pid in self.strays():
                kill(pid)
            time.sleep(0.3)
        for line in read("/proc/self/mounts").splitlines():   # an AppImage that was killed leaves its mount behind
            if line.split()[1].startswith(f"{self.tmp}/"):
                run(["sudo", "-n", "umount", "-l", line.split()[1]])
        for undo in reversed(self.held):
            try:
                undo()
            except Exception:
                say(traceback.format_exc())
        self.site.stop()

    def tell(self):
        self.picture("failed")
        say("---- launcher.log")
        say("\n".join(self.log_text().splitlines()[-100:]))
        for n in range(1, self.starts + 1):
            say(f"---- start {n} printed")
            say("\n".join(read(self.work / f"start-{n}.txt").splitlines()[-15:]))
        say("---- asked of the stand-in for GitHub")
        say("\n".join(self.site.asked[-25:]))
        say(f"---- {self.file.parent}")
        say("\n".join(f"{name}: {what}" for name, what in self.listing().items()))
        say(f"launchers open: {self.launchers()}")


CASES = {}


def case(name, **setup):
    """Registers a case. setup: disk (the AppImage lies on a small disk of its own)."""
    def add(function):
        CASES[name] = (function, setup)
        return function
    return add


# -- it works

@case("plain")
def plain(c):
    """As a player lives it: the first start finds the new version, the next one offers it, one press; then by hand."""
    c.put()
    first = c.start()
    c.found(first)
    wait_for("launcher.ini keeps what the check found", lambda: c.ini_get("update_found") == B, 20)
    time.sleep(1)
    c.picture("offer")
    c.stop()
    c.press(A, B)
    c.picture("new")
    wait_for("the new version offers nothing any more", lambda: c.ini_get("update_found") in (None, "none", ""), 60)
    c.stop()
    again = c.start()
    if e2e.UP_TO_DATE not in c.checked(again):
        raise Bad("the new version offers something")
    c.opened(B, again.since)
    c.is_version(B)


@case("extracted")
def extracted(c):
    """A machine without FUSE: the AppImage is extracted and run, and so are the new version's trial and start."""
    c.put()
    c.env["APPIMAGE_EXTRACT_AND_RUN"] = "1"
    c.press(A, B)
    if not list(c.tmp.glob("appimage_extracted_*")):
        raise Bad("the new version was not started extracted")


@case("wget")
def wget(c):
    """No curl on the machine, as on a new Ubuntu desktop: wget does everything."""
    c.without("curl")
    c.put()
    first = c.start()
    c.found(first)
    c.stop()
    c.press(A, B)


@case("three")
def three(c):
    """Two updates in a row, A to B to C; C (90.0.10) is the newer one as a number only."""
    c.put()
    c.press(A, B)
    c.stop()
    c.site.latest(f"v{C}")
    c.press(B, C)


@case("dev_to_release")
def dev_to_release(c):
    """A development build is offered no older release, and B when it comes out."""
    c.put(DEV, c.dir / asset(DEV))
    c.site.latest(f"v{A}")
    started = c.start(press=A)
    if e2e.UP_TO_DATE not in c.checked(started):
        raise Bad("the development build was offered an older release")
    time.sleep(5)
    c.alive(started)
    if e2e.PRESSED in c.log_text(started.since):
        raise Bad("the older version could be pressed for")
    c.stop()
    c.is_version(DEV)
    c.site.latest(f"v{B}")
    c.press(DEV, B)


@case("options_kept")
def options_kept(c):
    """A data folder of the player's own (--data) is the new version's too; the test's clicks are not."""
    c.put()
    data = c.work / "my data"
    shutil.copytree(c.data, data)
    remove_tree(c.data)
    c.data, c.log = data, data / "logs" / "launcher.log"
    pid = c.press(A, B, args=["--data", str(data)])
    line = Path(f"/proc/{pid}/cmdline").read_bytes().decode().split("\0")[1:-1]
    if line != ["--data", str(data)]:
        raise Bad(f"the new version was started with {line}")


# -- where the file is

@case("renamed")
def renamed(c):
    """A file with a name of the player's own, spaces and letters included: it keeps it."""
    c.put(A, c.home / "My games (Linux)" / "Théme Park launcher")
    c.press(A, B)


@case("link")
def link(c):
    """Started through a link: the link stays one, and the file it leads to is replaced."""
    c.put()
    link = c.home / "launcher"
    link.symlink_to(c.file)
    c.press(A, B, file=link)
    if not link.is_symlink() or os.path.realpath(link) != str(c.file):
        raise Bad("the link is not what it was")
    c.stop()
    c.opened(B, c.start(file=link).since)


@case("desktop_tool")
def desktop_tool(c):
    """A desktop tool moved and renamed the file and made a menu entry for it: the entry opens the new version."""
    c.put(A, c.home / "Applications" / f"STP-TPW-Launcher-{A}-x86_64_{'0123456789abcdef' * 2}.AppImage")
    entry = c.home / ".local" / "share" / "applications" / "appimagekit_0123456789abcdef-Launcher.desktop"
    entry.parent.mkdir(parents=True)
    entry.write_text(f"[Desktop Entry]\nType=Application\nName=Launcher\nExec={c.file} %U\nTryExec={c.file}\n")
    c.press(A, B)
    c.stop()
    c.opened(B, c.start(file=re.search(r"^Exec=(.*) %U$", read(entry), re.M).group(1)).since)


@case("moved_while_open")
def moved_while_open(c):
    """The file is moved while the launcher is open: said, nothing downloaded, and the file is as it was."""
    c.put()
    started = c.start(press=B, later=True)
    c.changes(started)
    moved = c.home / "elsewhere.AppImage"
    os.rename(c.file, moved)
    c.wait_line(e2e.FAILED, started, 240)
    reason = e2e.FAILED.search(c.log_text(started.since)).group(1)
    c.alive(started)
    c.picture("says")
    c.stop()
    if reason != "The launcher's file was moved. Close the launcher and open it again" or c.file.exists():
        raise Bad(f"the launcher says {reason!r}; its old place: {c.listing()}")
    if [x for x in c.site.asked if x.startswith("release:")]:
        raise Bad("something was downloaded")
    c.file = moved
    c.was = c.listing()
    c.press(A, B)


@case("newer_in_place")
def newer_in_place(c):
    """The player put the newest one in its place by hand while the old one is open: it opens, and nothing is downloaded."""
    c.put()
    started = c.start(press=B, later=True)
    c.changes(started)
    c.put(B)
    c.press(A, B, start=started, downloaded=False)
    if [x for x in c.site.asked if x.startswith("release:")]:
        raise Bad("something was downloaded")


@case("older_in_place")
def older_in_place(c):
    """Another file is in its place, one that is no newer launcher: it is the player's, and stays."""
    c.put()
    started = c.start(press=B, later=True)
    c.changes(started)
    other = c.work / "other"
    other.write_text("#!/bin/sh\necho something else\n")
    other.chmod(0o755)
    os.replace(other, c.file)
    c.was = c.listing()
    reason = c.wait_line(e2e.FAILED, started, 240).group(1)
    c.stop()
    if reason != "The launcher's file was changed. Close the launcher and open it again" or c.listing() != c.was:
        raise Bad(f"the launcher says {reason!r}; the folder: {c.listing()}")


@case("readonly_folder")
def readonly_folder(c):
    """A folder that cannot be written to: the button is "Update", and opens the release page."""
    c.put()
    c.dir.chmod(0o555)
    c.held.append(lambda: c.dir.chmod(0o755))
    started = c.start(press=B, at=PRESS_PAGE)
    c.note("the log says: " + c.wait_line(CANNOT, started, 30).group(2))
    c.page(started)
    c.stop()
    c.is_version(A)


@case("readonly_file")
def readonly_file(c):
    """A file that cannot be written to (the player protected it): the same."""
    c.put()
    c.file.chmod(0o555)
    started = c.start(press=B, at=PRESS_PAGE)
    c.note("the log says: " + c.wait_line(CANNOT, started, 30).group(2))
    c.page(started)
    c.stop()
    c.is_version(A)


@case("system_folder")
def system_folder(c):
    """Installed for everybody, in a folder of the system's: the same."""
    c.put()
    place = Path("/opt/tpw-e2e")
    c.held.append(lambda: sudo("rm", "-rf", place))
    sudo("install", "-D", "-m755", "-o", "root", "-g", "root", c.file, place / asset(A))
    c.file = place / asset(A)
    c.was = c.listing()
    started = c.start(press=B, at=PRESS_PAGE)
    c.note("the log says: " + c.wait_line(CANNOT, started, 30).group(2))
    c.page(started)
    c.stop()
    c.is_version(A)


@case("readonly_media", disk=True)
def readonly_media(c):
    """A disk that is mounted read-only: the same."""
    c.put()
    sudo("mount", "-o", "remount,ro", c.disk)
    c.held.append(lambda: sudo("mount", "-o", "remount,rw", c.disk))
    started = c.start(press=B, at=PRESS_PAGE)
    c.note("the log says: " + c.wait_line(CANNOT, started, 30).group(2))
    c.page(started)
    c.stop()
    c.is_version(A)


@case("readonly_later")
def readonly_later(c):
    """The folder turns read-only while the launcher is open: the press says so."""
    c.put()
    started = c.start(press=B, later=True)
    c.changes(started)
    c.dir.chmod(0o555)
    c.held.append(lambda: c.dir.chmod(0o755))
    c.refused(A, "The launcher's folder cannot be written to", start=started, seconds=240)


@case("unpacked")
def unpacked(c):
    """The AppImage's contents, unpacked and started without it (no APPIMAGE): the release page."""
    c.put()
    done = run([c.file, "--appimage-extract"], cwd=c.tmp, env=c.env)
    if done.returncode:
        raise Bad(done.text[-500:])
    started = c.start(press=B, at=PRESS_PAGE, file=c.tmp / "squashfs-root" / "AppRun")
    c.page(started)
    c.stop()
    c.is_version(A)


@case("inside_another")
def inside_another(c):
    """Started by another program's AppImage, whose APPIMAGE it inherits: that file is not touched."""
    c.put()
    run([c.file, "--appimage-extract"], cwd=c.tmp, env=c.env)
    other = c.dir / "Another.AppImage"
    other.write_text("another program")
    c.was = c.listing()
    started = c.start(press=B, at=PRESS_PAGE, file=c.tmp / "squashfs-root" / "AppRun",
                      env={"APPIMAGE": str(other), "APPDIR": str(c.home / ".mount_Another")})
    c.page(started)
    c.stop()
    if c.listing() != c.was:
        raise Bad(f"the folder changed: {c.listing()}")


@case("usb_stick")
def usb_stick(c):
    """A FAT disk, which has no hard links: the old version is kept as a copy meanwhile."""
    stick, image = c.home / "stick", c.work / "stick.img"
    stick.mkdir()
    with open(image, "wb") as f:
        f.truncate(200 << 20)
    made = run(["/usr/sbin/mkfs.vfat", image])
    if made.returncode:
        raise Bad(made.text)
    sudo("mount", "-o", f"loop,uid={os.getuid()},gid={os.getgid()}", image, stick)
    c.held.append(lambda: sudo("umount", "-l", stick))
    c.put(A, stick / asset(A))
    c.press(A, B)


# -- the network and the release

@case("no_tool")
def no_tool(c):
    """Neither curl nor wget: said at the start and in the banner, nothing can be pressed, the launcher works."""
    c.without("curl", "wget")
    c.put()
    started = c.start(press=B)
    line = c.checked(started)
    time.sleep(2)
    c.picture("says")
    time.sleep(4)
    c.alive(started)
    c.note(line)
    if "curl" not in line or "wget" not in line:
        raise Bad("the log does not say what is missing")
    if e2e.PRESSED in c.log_text(started.since) or c.site.asked:
        raise Bad("the launcher tried to update itself")
    c.stop()
    c.is_version(A)


@case("no_network")
def no_network(c):
    """No network: no answer, nothing to press; the network is back: it works."""
    c.put()
    c.site.stop()
    started = c.start(press=B)
    c.note("no answer: " + c.wait_line(e2e.NO_ANSWER, started, 60).group(1))
    time.sleep(3)
    c.alive(started)
    if e2e.PRESSED in c.log_text(started.since):
        raise Bad("the button could be pressed without a network")
    c.stop()
    c.is_version(A)
    c.site.start()
    c.press(A, B)


@case("not_github")
def not_github(c):
    """Somebody else answers for github.com, with a certificate nobody vouches for: no answer, with curl and wget."""
    c.put()
    c.site.stop()
    c.site.start("stranger")
    for turn in range(2):
        if turn:
            c.without("curl")
        started = c.start(press=B)
        c.note("no answer: " + c.wait_line(e2e.NO_ANSWER, started, 60).group(1))
        if c.site.asked:
            raise Bad(f"the launcher talked to it: {c.site.asked}")
        c.stop()
    c.is_version(A)


@case("press_unanswered")
def press_unanswered(c):
    """The start's check is answered and the press's is not: said, nothing changed."""
    c.put()
    c.site.latest(f"v{B}", "drop")
    started = c.start(press=B)
    c.note("no answer: " + c.wait_line(e2e.NO_ANSWER, started, 60).group(1))
    c.alive(started)
    c.stop()
    c.is_version(A)


NO_DOWNLOAD = "The download did not finish. Try again later"
NO_APPIMAGE = "This release has no AppImage yet. Try again later"
WRONG = "The download does not match the release. Try again later"


def bad_download(c, why, fault="", sums="", then=True):
    """The fault, refused; with the fault gone, the next press works."""
    c.put()
    c.site.fault, c.site.sums = fault, sums
    c.refused(A, why)
    c.site.fault = c.site.sums = ""
    if then:
        c.press(A, B)


@case("download_cut")
def download_cut(c):
    """The connection ends in the middle of the download; the next press works."""
    bad_download(c, NO_DOWNLOAD, "cut")


@case("download_cut_wget")
def download_cut_wget(c):
    """The same with wget."""
    c.without("curl")
    bad_download(c, NO_DOWNLOAD, "cut")


@case("download_stall")
def download_stall(c):
    """The download stands still: given up after half a minute."""
    bad_download(c, NO_DOWNLOAD, "stall", then=False)


@case("download_503")
def download_503(c):
    """GitHub answers the download with an error."""
    bad_download(c, NO_DOWNLOAD, "503", then=False)


@case("download_not_https")
def download_not_https(c):
    """The download is sent on to an address without HTTPS: not followed, with curl and wget."""
    bad_download(c, NO_DOWNLOAD, "http", then=False)
    c.without("curl")
    bad_download(c, NO_DOWNLOAD, "http", then=False)


@case("no_appimage")
def no_appimage(c):
    """The release has no AppImage: its file, its line in SHA256SUMS.txt or SHA256SUMS.txt itself is missing."""
    bad_download(c, NO_APPIMAGE, fault="404", then=False)
    bad_download(c, NO_APPIMAGE, sums="unnamed", then=False)
    bad_download(c, NO_APPIMAGE, sums="404")


@case("no_appimage_wget")
def no_appimage_wget(c):
    """The same with wget, the file missing."""
    c.without("curl")
    bad_download(c, NO_APPIMAGE, fault="404", then=False)


@case("wrong_sum")
def wrong_sum(c):
    """SHA256SUMS.txt names another sum: the download is thrown away, and never started."""
    bad_download(c, WRONG, sums="wrong")


@case("damaged")
def damaged(c):
    """The download arrives whole and damaged: the same."""
    bad_download(c, WRONG, "damaged", then=False)
    c.without("curl")
    bad_download(c, WRONG, "damaged", then=False)


@case("disk_full", disk=True)
def disk_full(c):
    """The disk is full in the middle of the download, with curl and wget; with room again, it works."""
    c.put()
    filler = c.disk / "filler"

    def fill():
        with open(filler, "wb") as f:
            left = shutil.disk_usage(c.disk).free - (3 << 20)
            f.write(b"\0" * left)
        c.was = c.listing()
    fill()
    why = "The new version could not be saved. Is the disk full?"
    c.refused(A, why)
    curl = TOOLS["curl"]
    sudo("mv", curl, c.work / "curl-away")
    try:
        c.refused(A, why)
    finally:
        sudo("mv", c.work / "curl-away", curl)
    filler.unlink()
    c.was = c.listing()
    c.press(A, B)


# -- the new version does not work

@case("does_not_start")
def does_not_start(c):
    """A release that matches its sum and does not run here: found out before anything is replaced."""
    c.site.files[B] = c.store / "mute" / asset(B)
    c.put()
    c.refused(A, "The new version does not start on this computer")


@case("says_another_version")
def says_another_version(c):
    """A release whose AppImage is another version than its name says (an older one): not installed."""
    c.site.files[B] = c.store / "other" / asset(B)
    c.put()
    c.refused(A, "The new version does not start on this computer")


@case("ends_at_once")
def ends_at_once(c):
    """The new version answers --version and ends before it has a window: the old one is put back, opens and says so."""
    c.site.files[B] = c.store / "ends" / asset(B)
    c.put()
    c.put_back(c.start(press=B), r"ended with exit code 7 before it had a window", 120)
    c.site.files[B] = c.store / B / asset(B)   # the release is mended
    c.stop()
    c.press(A, B)


@case("extracted_put_back")
def extracted_put_back(c):
    """The same without FUSE, where the old one runs again from the folder it was extracted to: what clears that folder away
    when its launcher ends still waits, and the folder is there, whole."""
    c.env["APPIMAGE_EXTRACT_AND_RUN"] = "1"
    c.site.files[B] = c.store / "ends" / asset(B)
    c.put()
    started = c.start(press=B)
    c.put_back(started, r"ended with exit code 7 before it had a window", 180, ends=False)
    time.sleep(5)
    if started.ended.is_set():
        raise Bad("the process that clears the folder away ended while the old launcher runs from it")
    for pid in c.launchers():
        if os.readlink(f"/proc/{pid}/exe").endswith(" (deleted)"):
            raise Bad("the folder the old launcher runs from was deleted under it")
    if not c.launchers() or not list(c.tmp.glob("appimage_extracted_*/AppRun")):
        raise Bad("the old launcher's folder is gone")
    c.site.files[B] = c.store / B / asset(B)
    c.stop()
    c.press(A, B)


@case("never_opens")
def never_opens(c):
    """The new version runs and never has a window: stopped after two minutes, and the same."""
    c.site.files[B] = c.store / "hangs" / asset(B)
    c.put()
    c.put_back(c.start(press=B), r"had no window after 120 s and was stopped", OPEN_SECONDS + 120)
    if run(["pgrep", "-f", "sleep 900"]).text.strip():
        raise Bad("the version that never opened still runs")


# -- cut off

@case("closed_in_download")
def closed_in_download(c):
    """The player closes the launcher in the middle of the download: it ends, with nothing of it left."""
    c.put()
    c.site.fault = "hold"
    started = c.start(press=B)
    wait_for("the download is half done", c.site.halfway.is_set, 90)
    if f".{c.file.name}.new" not in c.listing():
        raise Bad(f"the download is not beside the AppImage: {sorted(c.listing())}")
    c.stop()
    if started.code not in (0, None):
        raise Bad(f"the closed launcher ended with exit code {started.code}")
    c.site.fault = ""
    c.is_version(A)


@case("power_cut_download")
def power_cut_download(c):
    """Everything ends at once in the middle of the download: the next start clears it away, and the next press works."""
    c.put()
    c.site.fault = "hold"
    started = c.start(press=B)
    wait_for("the download is half done", c.site.halfway.is_set, 90)
    for pid in c.strays():
        kill(pid)
    wait_for("the launcher is gone", started.ended.is_set, 30)
    c.site.fault = ""
    left = sorted(c.listing())
    c.note(f"left in the folder: {left}")
    if f".{c.file.name}.new" not in left:
        raise Bad("the half download had to be there")
    started = c.start()
    c.opened(A, started.since)
    c.is_version(A)
    c.stop()
    c.press(A, B)


@case("power_cut_switch")
def power_cut_switch(c):
    """The two moments the switch itself can be cut off at: the old file has its second name; the new one is in place."""
    c.put()
    backup, download = Path(str(c.file) + ".before-update"), c.dir / f".{c.file.name}.new"
    os.link(c.file, backup)
    shutil.copyfile(c.store / B / asset(B), download)
    download.chmod(0o755)
    started = c.start()
    c.opened(A, started.since)
    c.is_version(A)
    c.stop()
    c.note("cut off before the new file is in place: the old version opens, and the leftovers go")
    os.rename(c.file, backup)
    shutil.copyfile(c.store / B / asset(B), c.file)
    c.file.chmod(0o755)
    started = c.start()
    c.opened(B, started.since)
    c.is_version(B)
    c.note("cut off after it: the new version opens, and the old one goes")


@case("power_cut_start")
def power_cut_start(c):
    """The old launcher is gone at the moment the new one was started: the new one opens all the same."""
    c.put()
    started = c.start(press=B)
    c.wait_line(STARTED, started, 120)
    kill(started.pid)
    c.opened(B, started.since, [started.pid])
    c.is_version(B)


# -- two launchers, and a game

@case("two_open")
def two_open(c):
    """Two launchers of one file are open and one updates: the other one stays open and works on."""
    c.put()
    other = c.start()
    c.found(other)
    c.press(A, B, others=[other.pid])
    time.sleep(3)
    c.alive(other)
    c.stop()
    c.is_version(B)


@case("two_press")
def two_press(c):
    """Both are pressed: the second says that the first is at it, and the first one's update goes through."""
    c.put()
    c.site.fault = "hold"
    first = c.start(press=B)
    wait_for("the first one's download is half done", c.site.halfway.is_set, 90)
    second = c.start(press=B)
    reason = c.wait_line(e2e.FAILED, second, 90).group(1)
    c.note(f"the second says: {reason}")
    if reason != "Another launcher is updating it already":
        raise Bad("that is not why")
    c.site.fault = ""
    wait_for("the first one's update", lambda: OPENED.search(c.log_text(first.since)), 120)
    wait_for("the first one closes", first.ended.is_set, 30)
    # (the second's clicks go on: it finds the new version in place, opens it and closes, or stays open)
    if sha(c.file) != sha(c.store / B / asset(B)):
        raise Bad("the file is not the new version")
    time.sleep(5)
    c.stop()
    c.is_version(B)


@case("game_running")
def game_running(c):
    """A game is being played while the update is downloaded: the launcher waits for its end before it switches."""
    import fcntl
    c.put()
    held = open(c.data / "saves" / "us" / "game-running.lock", "a+b")
    fcntl.flock(held, fcntl.LOCK_EX)
    started = c.start(press=B)
    c.wait_line(e2e.READY, started, 120)
    for _ in range(8):
        time.sleep(1)
        c.alive(started)
        if SWAPPED.search(c.log_text(started.since)):
            raise Bad("the switch was made under the running game")
    if sha(c.file) != sha(c.store / A / asset(A)):
        raise Bad("the file was replaced under the running game")
    c.note("the launcher waits for the game")
    held.close()
    c.press(A, B, start=started)


def run_case(name, o, store):
    function, setup = CASES[name]
    say(f"\n== {name}: {' '.join((function.__doc__ or '').split())}")
    began, failure, c = time.monotonic(), "", None
    try:
        disk = Path(o.disk).resolve() if setup.get("disk") else None
        if disk:
            e2e.small_disk(disk)
            for left in disk.iterdir():
                left.unlink()
        c = Case(name, Path(o.work).resolve() / f"c-{name}", store, o.pictures, disk)
        function(c)
        odd = [line for line in c.site.asked if line.startswith("unexpected")]
        if odd:
            raise Bad(f"the launcher asked for something else: {odd}")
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
        try:
            c.close()
            remove_tree(c.work)
            if c.work.exists():
                raise Bad("the case's folder cannot be removed")
        except Exception as e:
            failure = failure or f"{type(e).__name__}: {e}"
    if failure:
        say(f"::error::[{name}] {' '.join(failure.split())}")
    say(f"== {name}: {'FAILED' if failure else 'ok'} ({time.monotonic() - began:.0f} s)")
    return failure


def main():
    parser = argparse.ArgumentParser(description="The AppImage's Update and Relaunch, end to end.")
    parser.add_argument("cases", nargs="*", metavar="CASE", help="the cases to run (default: all), or: build, prepare")
    parser.add_argument("--store", help="the AppImages, each in a folder named as its version")
    parser.add_argument("--work", help="an empty folder for the cases")
    parser.add_argument("--disk", help="the top of a small disk of its own (100 to 1000 MB), for the cases that fill one")
    parser.add_argument("--pictures", help="a folder for pictures of the screen")
    parser.add_argument("--runs", type=int, default=1, help="how often each case runs")
    parser.add_argument("--part", default="1/1", metavar="I/N", help="only every Nth case, from the Ith")
    parser.add_argument("--list", action="store_true")
    o = parser.parse_args()
    if o.list:
        for name, (function, _) in CASES.items():
            say(f"{name}: {' '.join((function.__doc__ or '').split())}")
        return 0
    if os.environ.get("GITHUB_ACTIONS") != "true" or not e2e.LINUX or os.geteuid() == 0:
        parser.error("this changes the machine and opens windows: on a Linux CI runner only, and not as root")
    if not o.store:
        parser.error("--store is needed")
    store = Path(o.store).resolve()
    if o.cases in (["build"], ["prepare"]):
        (build if o.cases == ["build"] else prepare)(store)
        return 0
    if not o.work or not o.disk or not os.environ.get("DISPLAY"):
        parser.error("--work, --disk and a screen (xvfb-run) are needed")
    unknown = [name for name in o.cases if name not in CASES]
    if unknown:
        parser.error(f"no such case: {', '.join(unknown)}")
    part, parts = (int(n) for n in o.part.split("/"))
    names = (o.cases or list(CASES))[part - 1::parts]
    green, failures = dict.fromkeys(names, 0), []
    Path(o.work).mkdir(parents=True, exist_ok=True)
    for turn in range(1, o.runs + 1):
        if o.runs > 1:
            say(f"\n======== run {turn} of {o.runs}")
        for name in names:
            faulthandler.dump_traceback_later(1200, exit=True)   # a case that stands still says where
            failure = run_case(name, o, store)
            if failure:
                failures.append(f"{name} (run {turn}): {' '.join(failure.split())}")
            else:
                green[name] += 1
    faulthandler.cancel_dump_traceback_later()
    say("\n======== result")
    for name in names:
        say(f"{name}: {green[name]} of {o.runs} green")
    for line in failures:
        say("FAILED " + line)
    say(f"appimage_e2e: {len(names)} cases, {o.runs} runs each, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
