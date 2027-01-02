#!/bin/sh
# shellcheck disable=SC2317  # the exit after main (last line) is a guard: main always exits by itself
# Installs or updates the STP/TPW Launcher (tpw-port) on a Mac or on Linux. It downloads the source and compiles it
# here.
#
#   curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh
#   curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh -s -- --dev
#
# Options (install.ps1 takes the same ones as -Dev, -Dir and so on): see usage below.
#
# The folder it makes (DIR, by default $HOME/Applications/STP-TPW-Launcher on a Mac and ~/.local/share/STP-TPW-Launcher
# on Linux, which no clone of the repository uses and whose names have no spaces, which make dislikes):
#   source/          the git clone, with its submodules. It belongs to this script: do not edit it.
#   build/           the launcher in use (build/tpw_launcher)
#   build-next/      a new build being made, or made and waiting to be switched in
#   build-prev/      the build before the last switch, kept until the next one
#   bin/themepark    the themepark command: starts build/tpw_launcher from any folder, and themepark update runs this
#                    script from source/ (see THE THEMEPARK COMMAND)
#   channel.txt      "stable" or "dev": the launcher reads it to know that this script installed it; it records what
#                    is installed and never chooses what an update gets
#   last-build.log   the output of the last build (on a terminal, of the downloads too), with no user name, home folder
#                    or computer name in it
#   switch-failed.txt  why a switch the launcher asked for failed; the launcher says it once and deletes the file
#   .tpw-installer   marks the folder as this script's, so that it never writes into a folder that is somebody else's
# Game files and saves are not in DIR (they are in the launcher's data folder, ~/Library/Application Support/
# STP-TPW Launcher on a Mac, ~/.local/share/STP-TPW Launcher on Linux), and this script never touches them, but for
# --uninstall --all, which deletes them when the player says yes to it (UNINSTALLING below).
#
# ONE LINE FOR EVERYONE. The same line installs, and run again it updates. Without --dev it always follows the newest
# release, also on an install made with --dev, which it switches back and says so (the maintainer, 2026-10-25: a player is on main
# only by asking for it each time). --update, the launcher's Update button, does the same: without --dev on that run
# it gets the newest release, whatever channel.txt says, and the launcher never passes --dev. A clone that a player
# made earlier to play from (the README's old way, usually ~/tpw-port) is never touched or used; at the end the player
# is told it is no longer needed.
#
# THE CONTRACT. The launcher's updater runs this script and reads its output, so these never change:
#   STEP n/N some plain words     one line as each step starts
#   RESULT ok VERSION             the last line when it worked, and the exit code is 0 (VERSION: 0.1.0, 0.2.0-dev)
#   RESULT fail SOME REASON       the last line when it did not, and the exit code is not 0
# Exactly one RESULT line is printed, last. Other lines are for people and may change. Options are only ever added.
# These are the lines of plain mode, which is what the updater gets (the output is a pipe). Run from a Terminal window
# the script shows the same run as a progress view instead (see "output on a terminal" below), and --plain asks for the
# lines anyway.
#
# WHY IT BUILDS FROM SOURCE. A program downloaded from the internet is blocked by macOS (Gatekeeper) and Windows
# (SmartScreen) unless its maker signed it with a paid certificate. A program the computer compiled itself is not marked
# as downloaded, so there is nothing to block and nothing to sign. The price is a few minutes of compiling. On Linux the
# same build is made against the distribution's own libraries and updates the same way; the release's Flatpak is the
# other way to install there (--flatpak, see "Linux: the Flatpak install" further down).
#
# WHY NOTHING IS SWITCHED UNTIL THE END (stage, then swap). The launcher in use is DIR/build. A new version is built in
# another folder, DIR/build-next, and is switched in only after it built and answered --version with the right version.
# Whatever goes wrong before that (no internet, a compiler error, a full disk, a power cut) leaves the working launcher
# as it was. The switch itself is two renames. The launcher cannot be replaced while it runs (on Windows a running
# program's folder cannot be renamed), so the updater stages first, then quits and lets --swap-and-launch --wait-pid
# switch and start the new one.
#
# WHY THE DOWNLOADS COME FIRST. The clone, the submodules and the build's own download (a CMake, when the Mac has none)
# all finish before the compile starts. A lost connection is then found within a minute, said in plain words, and costs
# nothing; it is not found after ten minutes of compiling.
#
# THE THEMEPARK COMMAND. Players start the game by typing themepark in any Terminal window. DIR/bin/themepark starts
# DIR/build/tpw_launcher (where the Update button is) and returns at once. Four arguments are different: `themepark
# update` runs this script from DIR/source in the foreground (--update --dir DIR, any further options passed on, so
# `themepark update --dev` follows main), with the progress view in the window, and first refuses when this install's
# launcher is running (the Update button updates a running launcher; this run replaces build/ under it and would start a
# second one); `themepark uninstall` runs it with --uninstall --dir DIR (UNINSTALLING below); `themepark --version` and
# `themepark --help` run the launcher in the foreground, so that its answer shows in the window. DIR/bin gets on the PATH of new Terminal
# windows through one line in ~/.zprofile (zsh is macOS's shell), and in bash's login file when bash is the player's
# shell (or ~/.bash_profile when there is one), marked with CMD_MARK so that it is found again and never added twice.
# `curl | sh` cannot change the window it runs in, so the command works from the next window on (the first install
# starts the launcher itself). At the end a new login shell of the player's own shell checks that it finds themepark;
# if it does not, the player is given the one line that fixes it (the install has still succeeded). Only an install
# (not --update or --swap-and-launch) writes that line: an update never brings back a line the player removed. A
# themepark command this script did not make is never shadowed: the line is then not written and the player is told
# the full path instead.
#
# On Linux the line goes in ~/.profile, which login shells and the desktop session read, and in the files the player's
# shell reads in a new terminal window, which on Linux is not a login shell: ~/.bashrc for bash (and bash's login file
# when it is not ~/.profile), ~/.zshrc and ~/.zprofile for zsh. There the line puts DIR/bin on the PATH only when it is
# not on it already, since a shell can read two of those files (Ubuntu's ~/.profile reads ~/.bashrc).
#
# THE APPLICATION. Players also open the game from an icon (the maintainer, 2026-10-25): every install, update and swap puts the
# application "STP/TPW Launcher" in /Applications (on disk "STP:TPW Launcher.app": a colon in a file's name is what the
# Finder shows as a slash), so Launchpad, Spotlight, the Finder and the Dock all have it. /Applications belongs to the
# Mac's administrators as a group, so an administrator writes there with no password; for anyone else it goes in the
# player's own ~/Applications, which Launchpad and Spotlight search too, and the player is told. The application is
# small and the install folder is not in it: an Info.plist (the same name and identifier as the launcher's own,
# launcher/macos/Info.plist.in, and APP_MARK in a comment), the icon as an .icns, and as its program a symbolic link to
# DIR/build/tpw_launcher (write_app below). macOS then starts the launcher itself as this application: one Dock tile,
# the one in Applications, which comes to the front, stops bouncing and is the one "Keep in Dock" keeps; the launcher
# sees that it was opened so and runs on as it is (launcher/app_bundle.h), where from themepark it goes on from the
# bundle it keeps beside itself. Until 0.2.0 the program was a few lines of shell that started the launcher apart, which
# gave two tiles, this one bouncing on. So an update that replaces DIR/build changes nothing in the application (the
# link names the same path), and a launcher that is gone (the install folder deleted) gets macOS's own message that the
# application cannot be opened. The icon is the launcher's own (tpw_launcher --write-icon: the game's icon once a
# game is imported, the launcher's stand-in before; app_icon.h), turned into an .icns by Apple's sips and iconutil,
# which every Mac has. Between installs the launcher keeps that icon.icns up to date itself (launcher/installed_icon.h:
# when an import ends or the data folder changes, it writes the icon again and touches the .app, as this script does),
# so the Finder and Launchpad show the game's icon as soon as a game is imported, as the Dock does while the launcher
# runs. The application is written again at every run and is only ever replaced when it is this script's (APP_MARK in
# its Info.plist, or in its program, the shell lines of 0.1.0); nothing else in /Applications is touched or deleted.
# The launcher this script starts at the end is opened as this application too (launch below), so that it is the same
# tile as the one opened from Applications. It is made by this script on this Mac, never downloaded, so Gatekeeper has
# nothing to say about it. themepark uninstall removes it with the install; dragged to the Trash, it comes back at the
# next install or update.
#
# THE MENU ENTRY (Linux). The same place on Linux is the applications menu: every install, update and swap writes the
# desktop entry ~/.local/share/applications/stp-tpw-launcher.desktop ($XDG_DATA_HOME/applications when that is set),
# which starts DIR/build/tpw_launcher in DIR as the themepark command does, and the launcher's icon beside it in the
# icon theme's folder for its size (~/.local/share/icons/hicolor/256x256/apps/stp-tpw-launcher.png for the stand-in,
# 64x64 for the game's own; write_entry below). Its name is not the Flatpak's (io.github.ThemeParkWorldDecomp.Launcher),
# so the two installs never hide each other's entry, and its TryExec hides it from the menu when the install folder is
# gone. It is only ever replaced when it is this script's (ENTRY_MARK in it), and the only file deleted outside DIR is
# this script's own icon in another size's folder, which a menu would otherwise pick over the new one.
#
# The launcher itself writes two more bundles, inside DIR/build and nowhere else (launcher/game_app.h): at each Play of
# its window the game starts as an application of its own, "Sim Theme Park.app" (the US game) or "Theme Park
# World.app" (the European game), beside the launcher's own "STP:TPW Launcher.app" there, so that the Dock, Cmd-Tab,
# Force Quit and Activity Monitor name the game being played, with the game's icon. Each is small: the launcher's
# program hard-linked under the game's name, an Info.plist and the icon. This script never writes them; it moves them
# with DIR/build to DIR/build-prev at a switch and deletes them there at once (remove_old_apps): macOS follows an
# application that moved, so the Dock or Spotlight could open the old launcher from build-prev. The themepark command's
# running check and the switch's wait see a game running from one, as they see the launcher (the same program under
# another path).
#
# SAFETY. No sudo on a Mac, nothing written outside DIR but that one marked line, the application STP/TPW Launcher in
# /Applications (or ~/Applications) and, when missing, the folder DIR is in (the default's ~/Applications); the launcher
# is started at the end, from DIR/build. The only folders an install or update deletes are DIR/build-next and
# DIR/build-prev (with the application bundles the launcher kept inside: its own STP:TPW Launcher.app and the games'
# Sim Theme Park.app and Theme Park World.app), by remove_own and remove_old_apps below, which refuse any other name, an
# odd install folder and a link, and the scratch folder of the application's icon (mktemp's). --uninstall deletes what
# UNINSTALLING says and nothing else. Nothing is installed on the Mac: Apple's Command Line Tools must be there
# already, and the build fetches a CMake into its own folder when needed.
#
# UNINSTALLING. `themepark uninstall`, or `--uninstall` (with --dir DIR, or the default folder, or the install the
# application or the menu entry starts) for an install whose command is gone, removes what this script made and nothing
# else: in DIR only the entries it puts there (OWN_ENTRIES: source/, build/, bin/ and the rest of the list above), each
# as itself (a link is unlinked, never followed), then DIR when that leaves it empty (anything else in it is kept and
# named); this DIR's PATH line in each profile (the exact line put_line wrote, the rest of the file as it was); the
# application in /Applications or ~/Applications when it is this script's (APP_MARK) and starts DIR's launcher; on Linux
# the menu entry when it is this script's (ENTRY_MARK) with Path=DIR, and its icons. It refuses a folder without the
# install's mark (.tpw-installer or channel.txt, as the install's own check), a link, an unsafe_path, the launcher's
# data folder or a folder in it or holding it, and an install whose launcher or game is running. It asks "Remove
# STP-TPW Launcher from DIR? [y/N]" on the terminal (/dev/tty, so `curl | sh` can ask) unless --yes; with no terminal
# and no --yes nothing is removed. The data folder is kept and named at the end, so that a new install finds the games
# and saves; --all deletes it too after a second question (a link: only the link). It leaves DIR (cd /) first, so
# `themepark uninstall`, which runs in DIR, removes the folder it started in; the script is already read (the last
# line), so deleting DIR/source/install.sh under it is safe. The output is plain mode's lines, the last RESULT ok
# uninstalled. The Flatpak install's is --flatpak --uninstall (see the Flatpak section). An AppImage and the zip and
# tar.gz downloads install nothing: deleting the file or the folder removes them.
#
# LINUX. The same flow, with Linux's checks in place of the Mac's (check_linux): a 64-bit x86 or Arm processor, the
# distribution (named from /etc/os-release), the free space, the C++ compiler (GCC 13 or clang 18, or newer: checked
# before any package is installed or sudo asks for a password, linux_compiler), and the packages the build needs, which
# are the one thing installed outside the player's own folders. They are the build workflow's Linux list without its test-only packages,
# plus the Vulkan loader the launcher opens at run time, under each package manager's names (apt-get, dnf or pacman:
# PKGS_APT, PKGS_DNF and PKGS_PACMAN below). The ones missing are installed with the package manager in one go: as they
# are when this runs as root, else through sudo, which asks the player's password once, on the terminal (sudo reads it
# from /dev/tty, so `curl | sh` can ask). When nothing can ask (the launcher's Update button, whose output is a pipe; no
# terminal; no sudo), the script prints the exact command to run and stops before anything is made. pacman installs with
# -S --needed and never refreshes the package lists by itself, since installing against newer lists than the system was
# updated to (a partial upgrade) can break an Arch system: when the lists are out of date the player is told to update
# the system first. On a distribution with none of the three package managers the list is printed and the install stops
# (TPW_INSTALL_PACKAGES=skip in front of sh goes on, once they are installed). The rest is the Mac's: the same folders
# in DIR (~/.local/share/STP-TPW-Launcher, beside the launcher's data folder ~/.local/share/STP-TPW Launcher, as on
# Windows the install and data folders differ by the dash), the same options, the same output, the themepark command and
# the launcher's Update button; THE MENU ENTRY stands for THE APPLICATION.
#
# Test hooks (for the maintainers' tests, not for players): TPW_INSTALL_REPO replaces the repository URL,
# TPW_INSTALL_HOME the folder that holds .zprofile and .bash_profile (on Linux .profile, .bashrc and the others),
# TPW_INSTALL_APPS the folder the application goes in (in place of /Applications and the fallback; on Linux the folder
# of the menu entry, with the icon in the icons folder beside it; on a Mac it is Applications in TPW_INSTALL_HOME when
# only that is set, never /Applications), and TPW_INSTALL_STUB=1 puts a stand-in launcher in
# place of the download and the build (the installer's CI tests the themepark command with it), of version
# TPW_INSTALL_STUB_VERSION when set (a newer one stands in for a new release). TPW_INSTALL_SCRUB=FILE runs only the log
# scrubber (devtools/test_install_log_scrub.sh), TPW_INSTALL_HOSTNAME and
# TPW_INSTALL_PERSON stand in for this computer's and the person's name there.
# TPW_INSTALL_PACKAGES=skip leaves out Linux's package step (the stand-in and the installer CI's fake builds need none;
# TPW_INSTALL_STUB=1 leaves it out too). TPW_INSTALL_ANSWERS="y|n|" answers --uninstall's questions in place of the
# terminal, one answer (ending with |) per question; set but empty, or used up, it is as if there were no terminal.
#
# Everything is inside functions and the last line calls main. That matters for `curl ... | sh`: the shell reads this
# file while it runs, so a half-downloaded file runs nothing, and a program that reads standard input cannot eat the
# rest of the script (every command that could is given </dev/null). Keep the call to main the only statement outside
# a function, on the same line as its exit: the updater may run DIR/source/install.sh, which the checkout replaces
# while the script is still running.

usage() {
    if [ "$OS" = linux ]; then
        linux_usage
        return 0
    fi
    cat <<'EOF'
Installs or updates the STP/TPW Launcher, compiled on this Mac from its source.

  curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh
  curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh -s -- --dev

Options:
  --dev                 follow main (the next version, still being made) instead of the newest release
  --stable              follow the newest release (the default; switches an install made with --dev back)
  --dir PATH            the install folder (default: $HOME/Applications/STP-TPW-Launcher)
  --update              update an existing install without asking anything (to the newest release unless --dev)
  --stage               with --update: build the new version into DIR/build-next and stop there
  --swap-and-launch     switch DIR/build-next in as DIR/build (the old one is kept as DIR/build-prev), then start it
  --wait-pid PID        with --swap-and-launch: first wait for that process (the running launcher) to exit
  --no-launch           do not start the launcher at the end
  --plain               one line per step and the build's whole output, no colour, no redrawing (what a file gets)
  --uninstall           remove the install (DIR, its themepark command and STP/TPW Launcher in Applications); your
                        games, saves and settings are kept (themepark uninstall does the same)
  --all                 with --uninstall: also delete your games, saves and settings (it asks a second time)
  --yes                 with --uninstall: do not ask
  --help                this text

After installing, open STP/TPW Launcher from your Applications folder (Launchpad, Spotlight or the Finder), or open
a new Terminal window and type themepark, from any folder, to play.
Run the same line again, or type themepark update, to update. Both follow the newest release unless --dev is added
each time; so does the launcher's Update and Relaunch button, which never adds --dev.
EOF
}

linux_usage() {
    cat <<'EOF'
Installs or updates the STP/TPW Launcher, compiled on this computer from its source.

  curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh
  curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh -s -- --dev
  curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh -s -- --flatpak

Options:
  --dev                 follow main (the next version, still being made) instead of the newest release
  --stable              follow the newest release (the default; switches an install made with --dev back)
  --dir PATH            the install folder (default: ~/.local/share/STP-TPW-Launcher)
  --update              update an existing install without asking anything (to the newest release unless --dev)
  --stage               with --update: build the new version into DIR/build-next and stop there
  --swap-and-launch     switch DIR/build-next in as DIR/build (the old one is kept as DIR/build-prev), then start it
  --wait-pid PID        with --swap-and-launch: first wait for that process (the running launcher) to exit
  --no-launch           do not start the launcher at the end
  --plain               one line per step and the build's whole output, no colour, no redrawing (what a file gets)
  --flatpak             install the newest release's Flatpak instead of building (with --update, --no-launch, --plain;
                        --flatpak --uninstall removes it)
  --uninstall           remove the install (DIR, its themepark command and its menu entry); your games, saves and
                        settings are kept (themepark uninstall does the same)
  --all                 with --uninstall: also delete your games, saves and settings (it asks a second time)
  --yes                 with --uninstall: do not ask
  --help                this text

The build needs a compiler, CMake, Git, Python 3 and the development packages SDL builds against. The ones missing
are installed with your distribution's package manager (apt-get, dnf or pacman), and sudo asks for your password once.
The compiler must be GCC 13 or clang 18, or newer; CXX=g++-13 (in front of sh) names another, kept for the updates.
After installing, open STP/TPW Launcher from your applications menu, or open a new terminal window and type themepark,
from any folder, to play.
Run the same line again, or type themepark update, to update. Both follow the newest release unless --dev is added
each time; so does the launcher's Update and Relaunch button, which never adds --dev.
EOF
}

# ---- output: the lines the launcher reads (plain mode)
#
# Two ways of showing the same run. Plain mode (UI=plain: the output is not a terminal, --plain, NO_COLOR, TERM=dumb or
# a window narrower than 60 columns) prints the lines below and the build's output as it comes: that is what the
# updater, the CI and a log get, and it never changes. On a terminal (UI=tty) the same run is one block that redraws
# in place (the progress view further down): a row per stage, a bar for the build, the build's output only in the log.

STEP_NO=0
STEP_TOTAL=0

step() {
    STEP_NO=$((STEP_NO + 1))
    [ "$UI" = tty ] || printf 'STEP %s/%s %s\n' "$STEP_NO" "$STEP_TOTAL" "$*"
}

# A line for people. On a terminal it is kept and shown under the block at the end (a notice, or what went wrong).
say() {
    if [ "$UI" = tty ]; then
        UI_NOTES="$UI_NOTES$*
"
    else
        printf '%s\n' "$*"
    fi
}

# A line of plain mode only: the progress view shows the same thing in its rows.
info() {
    [ "$UI" = tty ] || printf '%s\n' "$*"
}

# The stop traps: Ctrl+C, the updater's TERM, a closed terminal.
arm_traps() {
    trap 'stopped INT' INT
    trap 'stopped TERM' TERM
    trap 'stopped HUP' HUP
}

disarm_traps() {
    trap - INT TERM HUP
}

# Set by run_swap once the launcher that asked for the switch has closed: a switch that fails from there on opens the
# launcher that is still in DIR/build again (it closed by itself, so the player would be left with none), which says why
# from switch-failed.txt. It switches nothing without another press of its button, so this cannot go round.
REOPEN=0
SWITCHING=0   # 1 while a switch may have no DIR/build (do_swap)

die() {
    disarm_traps
    if [ "$REOPEN" = 1 ]; then
        REOPEN=0
        if [ -x "$DIR/build/tpw_launcher" ]; then
            printf '%s\n' "$*" 2>/dev/null >"$DIR/switch-failed.txt" || :
            launch
        fi
    fi
    if [ "$UI" = tty ]; then
        ui_fail "$*"
    else
        printf 'RESULT fail %s\n' "$*"
    fi
    exit 1
}

finish_ok() {
    disarm_traps
    if [ "$UI" = tty ]; then
        ui_finish
    else
        printf 'RESULT ok %s\n' "$1"
    fi
    exit 0
}

# shellcheck disable=SC2329  # called by the traps in main, with the signal's name
stopped() {
    # in the middle of a frame: the frame finishes first (ui_draw then calls this again), or the cursor would be on an
    # unknown line
    if [ "$UI_DRAWING" = 1 ]; then
        UI_SIGNAL=$1
        return 0
    fi
    disarm_traps
    REOPEN=0   # ended from outside (the computer shutting down, say): nothing is opened
    put_back
    if [ "$UI" = tty ]; then
        stop_children
        ui_stopped
        case "$1" in INT) exit 130 ;; TERM) exit 143 ;; *) exit 129 ;; esac
    fi
    printf '\n'
    stop_children
    die "Stopped before it finished. The launcher in use was not changed."
}

# ---- output on a terminal: the progress view
#
# One block, redrawn in place, in a frame of box-drawing characters (rounded corners, a blank line inside at the top
# and the bottom): a title (the name and, once known, the version it installs), a row per stage (a green check when
# done, a spinner while it runs, grey while it waits, a yellow ! for a notice, a red x when it failed), a blank line
# and a footer. The build's row is a bar with the percentage and the file being compiled, read from the log (cmake's
# "[ 58%] Building CXX object ..." lines); until the first percentage is in the log (the configure step) it says what
# the build is doing instead ("configuring the build"), never a 0 % that reads as stuck. The cursor is hidden while the
# block redraws and shown again before anything else is printed. Rows are only ever added, the names are those of the
# design note (tools, source, build, command, start; installed, newest, swap on an update). Without a UTF-8 locale (or
# a shell that counts bytes) the glyphs are ASCII ([x] done, [>] active, [ ] waiting, a frame of + - |). The frame is
# as wide as the window less one column, at most 110; under 72 columns inside it the bar has 10 cells and the time
# left is dropped; under 60 columns there is no frame (and the view is not chosen to begin with). The width is read
# again at every frame: after a resize the block starts afresh below the old one rather than drawing over the wrong
# lines.

UI=plain
UI_SRC=source
UI_ROWS=0
UI_LINES=0
UI_COLS=80
UI_LAST_COLS=0
UI_BOX=0
UI_IN=0
UI_TW=80
UI_RULE=""
UI_RULE_W=-1
UI_STAGE=0
UI_FRAME=0
UI_TICK=""
UI_VERSION=""
UI_FOOTER=""
UI_GOT=""
UI_DRAWING=0
UI_SIGNAL=""
UI_NOTES=""
UI_FAIL_TEXT=""
UI_FAIL_DONE=0
UI_START=0
UI_BUILD_START=0
UI_BUILD_T0=0
UI_BUILD_P0=0
LOG_STARTED=0   # 1 once this run truncated the log (ui_log_tail)

# Chooses the view, once the options are read. Sets up the colours and glyphs of the terminal view.
ui_start() {
    UI=plain
    [ "$PLAIN" = 0 ] || return 0
    [ -t 1 ] || return 0
    [ -z "${NO_COLOR:-}" ] || return 0
    case "${TERM:-}" in '' | dumb) return 0 ;; esac
    ui_cols
    [ "$UI_COLS" -ge 60 ] || return 0
    UI="tty"
    UI_LAST_COLS=$UI_COLS
    ESC=$(printf '\033')
    RST="${ESC}[0m"
    BOLD="${ESC}[1m"
    DIM="${ESC}[38;5;243m"
    GREEN="${ESC}[32m"
    CYAN="${ESC}[36m"
    YELLOW="${ESC}[33m"
    RED="${ESC}[31m"
    CLR="${ESC}[K"
    case "${LC_ALL:-${LC_CTYPE:-${LANG:-}}}" in
        *[Uu][Tt][Ff]-8* | *[Uu][Tt][Ff]8*) ui_glyphs utf ;;
        *) ui_glyphs ascii ;;
    esac
    # a shell that counts bytes rather than characters would put the frame's right edge off by the glyphs: ASCII then
    [ "$UI_UTF" = 0 ] || [ "${#G_DONE}" = 1 ] || ui_glyphs ascii
    # the text column: 4 spaces, the glyph, 2 spaces, the name in 13, a space
    UI_PAD=$((4 + ${#G_DONE} + 2 + 13 + 1))
    UI_IND=""
    _k=0
    while [ "$_k" -lt "$UI_PAD" ]; do UI_IND="$UI_IND "; _k=$((_k + 1)); done
    ui_geom
    UI_START=$(date +%s)
    printf '%s[?25l' "$ESC"
}

# The glyphs of the view: those of the design note (utf), or ASCII stand-ins.
ui_glyphs() {
    if [ "$1" = utf ]; then
        UI_UTF=1 G_DONE='✔' G_PEND='·' G_WARN='!' G_FAIL='✖' B_ON='█' B_OFF='░'
        BX_H='─' BX_V='│' BX_TL='╭' BX_TR='╮' BX_BL='╰' BX_BR='╯'
    else
        UI_UTF=0 G_DONE='[x]' G_PEND='[ ]' G_WARN='[!]' G_FAIL='[x]' B_ON='#' B_OFF='.'
        BX_H='-' BX_V='|' BX_TL='+' BX_TR='+' BX_BL='+' BX_BR='+'
    fi
}

# The frame for the width in UI_COLS: UI_BOX (1 when the block gets one: 60 columns or more), UI_IN (the columns inside
# it), UI_TW (the columns a line of the block may use: inside the frame, or the whole window without one) and UI_RULE
# (its top and bottom edge, without the corners).
ui_geom() {
    if [ "$UI_COLS" -ge 60 ]; then
        UI_BOX=1
        _out=$((UI_COLS - 1))
        [ "$_out" -le 110 ] || _out=110
        UI_IN=$((_out - 2))
        UI_TW=$UI_IN
    else
        UI_BOX=0
        UI_IN=0
        UI_TW=$UI_COLS
    fi
    if [ "$UI_RULE_W" != "$UI_IN" ]; then
        UI_RULE=""
        _k=0
        while [ "$_k" -lt "$UI_IN" ]; do UI_RULE="$UI_RULE$BX_H"; _k=$((_k + 1)); done
        UI_RULE_W=$UI_IN
    fi
}

# The width on the screen of $1, a line of the block, in UI_W: its characters less the escape codes (which all end in
# a letter).
ui_width() {
    _s=$1
    UI_W=0
    while :; do
        case "$_s" in
            *"$ESC"*)
                _h=${_s%%"$ESC"*}
                UI_W=$((UI_W + ${#_h}))
                _s=${_s#*"$ESC"}
                _s=${_s#\[*[mKlhA]} ;;
            *)
                UI_W=$((UI_W + ${#_s}))
                break ;;
        esac
    done
}

# The terminal's width: from the terminal itself (standard input is a pipe under curl | sh), else tput, else 80.
ui_cols() {
    size=$(stty size 2>/dev/null </dev/tty) || size=""
    UI_COLS=${size#* }
    case "$UI_COLS" in '' | *[!0-9]*) UI_COLS=$(tput cols 2>/dev/null) ;; esac
    case "$UI_COLS" in '' | *[!0-9]* | 0) UI_COLS=80 ;; esac
}

# $1 seconds -> DUR ("48 s", "3 min 40 s", "3 min").
fmt_dur() {
    if [ "$1" -lt 60 ]; then
        DUR="$1 s"
    elif [ $(($1 % 60)) = 0 ]; then
        DUR="$(($1 / 60)) min"
    else
        DUR="$(($1 / 60)) min $(($1 % 60)) s"
    fi
}

# $1 with the home folder written ~, for the rows (the log and plain mode keep paths as they are).
tilde() {
    _s=$1
    _o=""
    if [ "${#HOME}" -gt 1 ]; then
        while :; do
            case "$_s" in
                *"$HOME"*) _o="$_o${_s%%"$HOME"*}~"; _s=${_s#*"$HOME"} ;;
                *) break ;;
            esac
        done
    fi
    printf '%s\n' "$_o$_s"
}

# The row named $1: its index in UI_I, or 0 and false when there is none.
ui_find() {
    UI_I=0
    _n=""
    _i=1
    while [ "$_i" -le "$UI_ROWS" ]; do
        eval "_n=\$UI_N_$_i"
        if [ "$_n" = "$1" ]; then
            UI_I=$_i
            return 0
        fi
        _i=$((_i + 1))
    done
    return 1
}

# ui_set NAME STATE TEXT: the row's state (done, active, pending, warn, fail) and text; a new row goes at the end.
ui_set() {
    [ "$UI" = tty ] || return 0
    if ! ui_find "$1"; then
        UI_ROWS=$((UI_ROWS + 1))
        UI_I=$UI_ROWS
        eval "UI_N_$UI_I=\$1"
        eval "UI_P_$UI_I=\$(printf '%-13s' \"\$1\")"
    fi
    eval "UI_S_$UI_I=\$2"
    eval "UI_T_$UI_I=\$3"
    ui_draw
}

ui_active() { ui_set "$1" active "$2"; }
ui_done() { ui_set "$1" "done" "$2"; }
ui_pending() { ui_set "$1" pending "$2"; }
ui_warn() { ui_set "$1" warn "$2"; }

# The state of the row named $1 -> UI_S (empty when there is none).
ui_state() {
    UI_S=""
    [ "$UI" = tty ] || return 0
    ui_find "$1" || return 0
    eval "UI_S=\$UI_S_$UI_I"
}

# The row named $1 is called $2 from now on.
ui_rename() {
    [ "$UI" = tty ] || return 0
    ui_find "$1" || return 0
    eval "UI_N_$UI_I=\$2"
    eval "UI_P_$UI_I=\$(printf '%-13s' \"\$2\")"
}

# The row that runs now: its index in UI_I, or 0.
ui_active_row() {
    UI_I=0
    _i=$UI_ROWS
    while [ "$_i" -ge 1 ]; do
        eval "_s=\$UI_S_$_i"
        if [ "$_s" = active ]; then
            UI_I=$_i
            return 0
        fi
        _i=$((_i - 1))
    done
    return 1
}

ui_spin() {
    if [ "$UI_UTF" = 0 ]; then
        SPIN='[>]'
        return 0
    fi
    case $((UI_FRAME % 10)) in
        0) SPIN='⠋' ;; 1) SPIN='⠙' ;; 2) SPIN='⠹' ;; 3) SPIN='⠸' ;; 4) SPIN='⠼' ;;
        5) SPIN='⠴' ;; 6) SPIN='⠦' ;; 7) SPIN='⠧' ;; 8) SPIN='⠇' ;; *) SPIN='⠏' ;;
    esac
}

# One line of the block, cleared to the right: inside the frame when there is one (padded to its right edge; a line
# wider than the frame, which the layout never makes, pushes the edge rather than being cut).
ui_line() {
    if [ "$UI_BOX" = 1 ]; then
        ui_width "$1"
        _fill=""
        while [ "$UI_W" -lt "$UI_IN" ]; do _fill="$_fill "; UI_W=$((UI_W + 1)); done
        printf '%s%s%s%s%s%s%s%s%s\n' "$DIM" "$BX_V" "$RST" "$1" "$_fill" "$DIM" "$BX_V" "$RST" "$CLR"
    else
        printf '%s%s\n' "$1" "$CLR"
    fi
    UI_LINES=$((UI_LINES + 1))
}

# The frame's top ($1 = top) or bottom edge.
ui_edge() {
    [ "$UI_BOX" = 1 ] || return 0
    if [ "$1" = top ]; then
        printf '%s%s%s%s%s%s\n' "$DIM" "$BX_TL" "$UI_RULE" "$BX_TR" "$RST" "$CLR"
    else
        printf '%s%s%s%s%s%s\n' "$DIM" "$BX_BL" "$UI_RULE" "$BX_BR" "$RST" "$CLR"
    fi
    UI_LINES=$((UI_LINES + 1))
}

# A row's text in lines no wider than $3, the first after $1, the others after the indent (and $2 before each, for a
# grey row). The text is split at spaces; a word wider than a line is clipped, so that a line never wraps by itself.
ui_wrap() {
    _pre=$1
    _cpre=$2
    _w=$3
    _text=$4
    _ind=${5:-$UI_IND}
    _line=""
    _first=1
    set -f
    for _wd in $_text; do
        if [ "${#_wd}" -gt "$_w" ]; then
            _wd=$(printf '%s\n' "$_wd" | awk -v n="$_w" '{ print substr($0, 1, n - 3) "..." }')
        fi
        if [ -z "$_line" ]; then
            _line=$_wd
        elif [ $((${#_line} + 1 + ${#_wd})) -le "$_w" ]; then
            _line="$_line $_wd"
        else
            ui_wrap_line
            _line=$_wd
        fi
    done
    set +f
    ui_wrap_line
}

ui_wrap_line() {
    if [ "$_first" = 1 ]; then
        ui_line "$_pre$_line$RST"
        _first=0
    else
        ui_line "$_ind$_cpre$_line$RST"
    fi
}

# ui_row STATE NAME TEXT (the name padded to 13)
ui_row() {
    case "$1" in
        done) _g="${GREEN}${G_DONE}${RST}" ;;
        active) ui_spin; _g="${CYAN}${SPIN}${RST}" ;;
        pending) _g="${DIM}${G_PEND}${RST}" ;;
        warn) _g="${YELLOW}${G_WARN}${RST}" ;;
        *) _g="${RED}${G_FAIL}${RST}" ;;
    esac
    if [ "$1" = pending ]; then
        _p="    $_g  $DIM$2 "
        _c=$DIM
    else
        _p="    $_g  $BOLD$2$RST "
        _c=""
    fi
    case "$3" in
        *"$ESC"*) ui_line "$_p$3" ;;   # the bar: laid out by ui_build_tick to fit the line
        *) ui_wrap "$_p" "$_c" $((UI_TW - UI_PAD - 1)) "$3" ;;
    esac
}

# Draws the block, over the last frame when there is one.
ui_draw() {
    [ "$UI" = tty ] || return 0
    UI_DRAWING=1
    ui_cols
    if [ "$UI_COLS" != "$UI_LAST_COLS" ]; then
        [ "$UI_LINES" = 0 ] || printf '\n'
        UI_LINES=0
        UI_LAST_COLS=$UI_COLS
    fi
    ui_geom
    _prev=$UI_LINES
    [ "$_prev" = 0 ] || printf '%s[%sA\r' "$ESC" "$_prev"
    UI_LINES=0
    ui_edge top
    [ "$UI_BOX" = 1 ] && ui_line ""
    ui_line "  ${BOLD}STP/TPW Launcher${UI_VERSION:+ $UI_VERSION}${RST}"
    ui_line ""
    _r=1
    while [ "$_r" -le "$UI_ROWS" ]; do
        eval "_n=\$UI_P_$_r"
        eval "_s=\$UI_S_$_r"
        eval "_t=\$UI_T_$_r"
        ui_row "$_s" "$_n" "$_t"
        _r=$((_r + 1))
    done
    ui_line ""
    ui_wrap "  " "" $((UI_TW - 3)) "$UI_FOOTER" "  "
    [ "$UI_BOX" = 1 ] && ui_line ""
    ui_edge bottom
    # a frame shorter than the one before: what is left of the old one is cleared
    if [ "$UI_LINES" -lt "$_prev" ]; then
        _k=$UI_LINES
        while [ "$_k" -lt "$_prev" ]; do printf '%s\n' "$CLR"; _k=$((_k + 1)); done
        printf '%s[%sA\r' "$ESC" "$((_prev - UI_LINES))"
    fi
    UI_DRAWING=0
    if [ -n "$UI_SIGNAL" ]; then
        _sig=$UI_SIGNAL
        UI_SIGNAL=""
        stopped "$_sig"
    fi
}

# The bar for $1 percent -> BAR (and its width in cells -> BAR_W).
ui_bar() {
    BAR_W=20
    [ "$UI_TW" -ge 72 ] || BAR_W=10
    _f=$(($1 * BAR_W / 100))
    BAR=$CYAN
    _k=0
    while [ "$_k" -lt "$_f" ]; do BAR="$BAR$B_ON"; _k=$((_k + 1)); done
    BAR="$BAR$DIM"
    while [ "$_k" -lt "$BAR_W" ]; do BAR="$BAR$B_OFF"; _k=$((_k + 1)); done
    BAR="$BAR$RST"
}

# Where the build is, from the log: UI_PCT (the last progress line's percentage; empty before the first one), UI_FILE
# (the source file being compiled, or "linking tpw_launcher") and UI_STAGE, what the build is doing before the
# compiler's first progress line (0 nothing yet, 1 cmake configures, 2 the compiler is starting), which only advances.
ui_build_status() {
    _p=$(tail -n 80 "$LOG" 2>/dev/null | LC_ALL=C awk '
        /^\[ *[0-9]+%\]/ {
            p = $0; sub(/^\[ */, "", p); sub(/%\].*/, "", p)
            t = $0; sub(/^\[[^]]*\] */, "", t)
            if (t ~ /^Building .* object /) {
                sub(/^Building .* object /, "", t); sub(/CMakeFiles\/[^\/]*\.dir\//, "", t); sub(/\.o$/, "", t); f = t
            } else if (t ~ /^Linking /) {
                sub(/^Linking [^ ]* [^ ]* /, "", t); f = "linking " t
            }
            pct = p + 0
        }
        /^==> Configuring/ || /^-- / { if (s < 1) s = 1 }
        /^-- (Configuring|Generating) done/ || /^-- Build files have been written/ || /^==> Building/ || /^Scanning dependencies/ { if (s < 2) s = 2 }
        END { print pct "|" (s + 0) "|" f }')
    UI_PCT=${_p%%|*}
    _p=${_p#*|}
    _s=${_p%%|*}
    UI_FILE=${_p#*|}
    case "$UI_PCT" in *[!0-9]*) UI_PCT="" ;; esac
    [ -z "$UI_PCT" ] || [ "$UI_PCT" -le 100 ] || UI_PCT=100
    [ "$_s" -le "$UI_STAGE" ] 2>/dev/null || UI_STAGE=$_s
}

# The build's row at every frame. Until the compiler's first percentage is in the log: the words of what the build is
# doing (a "0 %" that stays through the configure step reads as stuck), no bar, no time left. Then the bar, the
# percentage, the time left (from the pace so far, once 10 points are done) and the file being compiled, in what is
# left of the line.
# shellcheck disable=SC2329  # called through UI_TICK
ui_build_tick() {
    ui_build_status
    if [ -z "$UI_PCT" ] || [ "$UI_PCT" = 0 ]; then
        if [ -n "$UI_PCT" ] && [ -n "$UI_FILE" ]; then
            _t="compiling $UI_FILE"
        else
            case "$UI_STAGE" in
                0) _t="preparing the build" ;;
                1) _t="configuring the build" ;;
                *) _t="starting the compiler" ;;
            esac
        fi
        ui_set build active "$_t"
        return 0
    fi
    _now=$(date +%s)
    if [ "$UI_BUILD_T0" = 0 ]; then
        UI_BUILD_T0=$_now
        UI_BUILD_P0=$UI_PCT
    fi
    ui_bar "$UI_PCT"
    if [ "$UI_PCT" -lt 10 ]; then _pc=" $UI_PCT"; else _pc=$UI_PCT; fi
    _t="$BAR  $_pc %"
    _used=$((BAR_W + 6))
    _gain=$((UI_PCT - UI_BUILD_P0))
    if [ "$UI_TW" -ge 72 ] && [ "$_gain" -ge 10 ] && [ $((_now - UI_BUILD_T0)) -ge 5 ] && [ "$UI_PCT" -lt 100 ]; then
        fmt_dur $(((_now - UI_BUILD_T0) * (100 - UI_PCT) / _gain))
        _t="$_t   about $DUR left"
        _used=$((_used + 3 + 6 + ${#DUR} + 5))
    fi
    _room=$((UI_TW - UI_PAD - _used - 4))
    if [ -n "$UI_FILE" ] && [ "$_room" -ge 8 ]; then
        _f=$UI_FILE
        if [ "${#_f}" -gt "$_room" ]; then
            _f=$(printf '%s\n' "$_f" | awk -v n="$_room" '{ print "..." substr($0, length($0) - n + 4) }')
        fi
        _t="$_t   ${DIM}$_f${RST}"
    fi
    ui_set build active "$_t"
}

# Waits for the background job $1, redrawing the block a few times a second (the spinner, the build's bar).
ui_wait() {
    while kill -0 "$1" 2>/dev/null; do
        UI_FRAME=$((UI_FRAME + 1))
        if [ -n "$UI_TICK" ]; then $UI_TICK; else ui_draw; fi
        sleep 0.25
    done
    wait "$1"
}

# Prints the notes (the lines say kept) under the block, in $1.
# The notes (the lines say kept) under the block, in $1 (a colour, or ""): a line that starts with a space (a command,
# a list item) as it is; a line that does not end a sentence is joined to the next; each paragraph wrapped to the
# block's text width and indented two spaces, with a blank line only between paragraphs (a word wider than a line, a
# path, is kept whole).
ui_notes() {
    [ -n "$UI_NOTES" ] || return 0
    printf '\n'
    # shellcheck disable=SC2030  # the paragraph is gathered and printed (ui_note_flush) inside this one pipeline
    printf '%s\n' "$UI_NOTES" | {
        _para=""
        _gap=0
        _any=0
        while IFS= read -r _l; do
            case "$_l" in
                "") ui_note_flush "$1"; [ "$_any" = 0 ] || _gap=1; continue ;;
                " "*) ui_note_flush "$1"; _para=$_l; ui_note_flush "$1" raw; continue ;;
            esac
            _l=$(tilde "$_l")
            _para="${_para:+$_para }$_l"
            case "$_l" in *[.:?!\"]) ui_note_flush "$1" ;; esac
        done
    }
}

# ui_note_flush COLOUR [raw]: the paragraph gathered so far, if any, wrapped (or as it is when raw). It runs inside
# ui_notes's pipeline, where the paragraph is.
# shellcheck disable=SC2031
ui_note_flush() {
    [ -n "$_para" ] || return 0
    [ "$_gap" = 0 ] || printf '\n'
    _gap=0
    _any=1
    if [ "$2" = raw ]; then
        printf '  %s%s%s\n' "$1" "$(tilde "$_para")" "$RST"
    else
        _w=$((UI_TW - 2))
        _line=""
        set -f
        for _wd in $_para; do
            if [ -z "$_line" ]; then
                _line=$_wd
            elif [ $((${#_line} + 1 + ${#_wd})) -le "$_w" ]; then
                _line="$_line $_wd"
            else
                printf '  %s%s%s\n' "$1" "$_line" "$RST"
                _line=$_wd
            fi
        done
        set +f
        [ -z "$_line" ] || printf '  %s%s%s\n' "$1" "$_line" "$RST"
    fi
    _para=""
}

# The last lines of the log and where it is, after a failure of the downloads or the build. Only once this run started
# the log (LOG_STARTED, set where the log is truncated): before that the file holds an earlier run's build, which has
# nothing to do with what went wrong now (a failure before any download, such as no release to install, showed the
# last successful build's output and asked for a bug report about it).
ui_log_tail() {
    [ "$LOG_STARTED" = 1 ] || return 0
    [ -s "$LOG" ] || return 0
    printf '\n  The last lines of its output:\n'
    tail -n 15 "$LOG" | while IFS= read -r _l; do
        printf '      %s%s%s\n' "$DIM" "$_l" "$RST"
    done
    printf '\n  The whole output is in %s (it holds nothing personal).\n' "$(tilde "$LOG")"
    printf '  Please attach it to a bug report: https://github.com/ThemeParkWorldDecomp/tpw-port/issues\n'
    printf '  Run the line again with --plain to see everything.\n'
}

# The block's last frame, with the cursor back. $1: the state and text of the row that was running (none: left as is).
ui_close() {
    if [ -n "$1" ] && ui_active_row; then
        eval "UI_S_$UI_I=\$1"
        eval "UI_T_$UI_I=\$2"
    fi
    if [ "$UI_ROWS" -gt 0 ] || [ "$UI_LINES" -gt 0 ]; then
        ui_draw
    fi
    printf '%s[?25h' "$ESC"
}

# A pause in the view for something that writes on the terminal itself (sudo's password question, on Linux): the block
# as it is now, the cursor back, and the next frame drawn afresh below what was written. ui_resume hides the cursor
# again.
ui_break() {
    ui_draw
    printf '%s[?25h\n' "$ESC"
    UI_LINES=0
}

ui_resume() {
    printf '\n%s[?25l' "$ESC"
    ui_draw
}

# What went wrong: the running row turns red with the first sentence of the reason, then the notes, then the log's
# last lines when a download or the build failed.
ui_fail() {
    if [ "$UI_FAIL_DONE" = 1 ]; then
        ui_notes ""
        return 0
    fi
    _reason=$1
    _short=${_reason%%. *}
    _short=${_short%.}
    if ui_active_row; then
        eval "_name=\$UI_N_$UI_I"
        ui_close fail "${UI_FAIL_TEXT:-$(tilde "$_short")}"
    else
        _name=""
        ui_close
        printf '\n    %s%s%s  %s\n' "$RED" "$G_FAIL" "$RST" "$(tilde "$_short")"
    fi
    ui_notes ""
    case "$_name" in source | build | newest) ui_log_tail ;; esac
    printf '\n'
}

# The run worked: the last frame, the notes (yellow) and the closing line (green).
ui_finish() {
    ui_close
    ui_notes "$YELLOW"
    printf '\n  %s%s%s\n\n' "$GREEN" "$(tilde "$UI_CLOSING")" "$RST"
}

# shellcheck disable=SC2329  # called by stopped
ui_stopped() {
    # The block stays as it was and the text goes under it. (No last frame: a Ctrl+C that lands while a line of the
    # frame is being written makes the shell write the end of that line twice, so the block can be a line taller than
    # drawn, and moving up to redraw it would miss by one.)
    printf '%s[?25h\r%s\n' "$ESC" "$CLR"
    printf '  %sStopped. Nothing is half installed: the new build was in its own staging folder%s\n' "$YELLOW" "$RST"
    printf '  %sand the old launcher is as it was. Run the line again to continue.%s\n\n' "$YELLOW" "$RST"
}

# Ends everything this script started that still runs (a download, the build with its compilers): the updater stops
# only the script itself, and Ctrl+C reaches only the commands in the foreground. Each is held still first, and the list
# made again until nothing new is on it: a program started after the list was made would live on, and the log's filter
# could then print make's last words after the RESULT line.
# shellcheck disable=SC2329  # called by stopped
stop_children() {
    kids=""
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        more=""
        for p in $(ps -A -o pid= -o ppid= 2>/dev/null | awk -v top="$$" '
            { parent[$1] = $2 }
            END {
                do {
                    n = 0
                    for (p in parent) if (!(p in mine) && (parent[p] == top || parent[p] in mine)) { mine[p] = 1; n++ }
                } while (n)
                for (p in mine) print p
            }'); do
            case " $kids " in *" $p "*) continue ;; esac
            # the list's own ps and awk are on it, and have ended
            if kill -STOP "$p" 2>/dev/null; then more="$more $p"; fi
        done
        [ -n "$more" ] || break
        kids="$kids$more"
    done
    # shellcheck disable=SC2086  # one number per word
    [ -z "$kids" ] || { kill -TERM $kids; kill -CONT $kids; } 2>/dev/null
}

# Runs a long command (a download, the build) in the background and waits for it. A stop (the updater's TERM, Ctrl+C)
# then runs stopped at once, which ends the command, instead of only after the command finished by itself.
wait_for() {
    "$@" &
    if [ "$UI" = tty ]; then
        ui_wait "$!"
    else
        wait "$!"
    fi
}

# A download, with its output on the screen in plain mode and only in the log in the progress view.
fetch_logged() {
    if [ "$UI" = tty ]; then
        wait_for logged "$@"
    else
        wait_for "$@"
    fi
}

# Runs a command with its output appended to the log, scrubbed, and nothing on the screen; its exit code in $RC and
# as the result.
# shellcheck disable=SC2329  # called through wait_for
logged() {
    rm -f -- "$RC"   # on a full disk the new one cannot be written, and the last one must not be read in its place
    { "$@" </dev/null 2>&1; echo $? >"$RC"; } | scrub_tee "$LOG" >/dev/null
    [ "$(cat "$RC" 2>/dev/null)" = 0 ]
}

# A lost connection, said the same way wherever it shows up.
no_network() {
    say "$*"
    say "The launcher in use was not changed."
    die "Couldn't reach GitHub, try again later."
}

# ---- paths

# True when $1 must never be the install folder.
unsafe_path() {
    case "$1" in
        "" | / | . | .. | */.. | */../* | ./* | */./* | *"
"*) return 0 ;;
    esac
    [ "$1" = "$HOME" ] && return 0
    case "$1" in
        /usr | /bin | /sbin | /etc | /var | /tmp | /opt | /private | /System | /Library | /Applications | /Users | /Volumes | /cores | /dev | /home)
            return 0 ;;
    esac
    if [ "$OS" = linux ]; then
        case "$1" in
            /root | /boot | /lib | /lib32 | /lib64 | /libx32 | /proc | /sys | /run | /srv | /mnt | /media | /snap)
                return 0 ;;
        esac
    fi
    return 1
}

# Deletes DIR/build-next or DIR/build-prev and nothing else (a build folder holds the launcher's own application
# bundle and the games' it wrote, STP:TPW Launcher.app, Sim Theme Park.app and Theme Park World.app, which go with
# it). This and remove_old_apps are the only places an install or update deletes a folder (--uninstall: remove_entry
# and UNINSTALLING).
remove_own() {
    case "$1" in
        build-next | build-prev) ;;
        *) die "Internal error: this script never deletes \"$1\"." ;;
    esac
    unsafe_path "$DIR" && die "Internal error: refusing to delete inside \"$DIR\"."
    target="$DIR/$1"
    if [ -L "$target" ]; then
        die "$target is a link. This script does not delete links. Remove it yourself and run this again."
    fi
    [ -e "$target" ] || return 0
    [ -d "$target" ] || die "$target is not a folder. Remove it yourself and run this again."
    rm -rf -- "$target" || die "Couldn't remove $target. Close anything using it and try again."
}

# Deletes the application bundles the launcher wrote in DIR/build-prev, by their three names, and nothing else there:
# the old launcher itself stays (build-prev/tpw_launcher). Left in place, macOS can still open them (a Dock tile follows
# an application that was moved), and a player then runs the old launcher without knowing. Run after every switch, and
# when there is nothing to switch, which clears what an older installer left. Never by --stage: the launcher that asked
# for it may be running from one. Nor while anything still runs from build-prev (a second old launcher, or a game it
# started): the next run clears them. Never fails the run.
remove_old_apps() {
    unsafe_path "$DIR" && return 0
    { [ -d "$DIR/build-prev" ] && [ ! -L "$DIR/build-prev" ]; } || return 0
    case "$(app_processes)" in *old:*) return 0 ;; esac
    for old_app in "STP:TPW Launcher.app" "Sim Theme Park.app" "Theme Park World.app"; do
        target="$DIR/build-prev/$old_app"
        { [ -d "$target" ] && [ ! -L "$target" ]; } || continue
        rm -rf -- "$target" || say "Couldn't remove the old application $target. You can delete it yourself."
    done
}

# The value of KEY in a file of KEY=value lines (install-info.txt in a build folder).
info_get() {
    [ -f "$1" ] || return 0
    sed -n "s/^$2=//p" "$1" | head -n 1 | tr -d '\r'
}

read_channel() {
    sed -n '1p' "$DIR/channel.txt" 2>/dev/null | tr -d '\r'
}

write_channel() {
    # shellcheck disable=SC2015  # either failing is the failure
    printf '%s\n' "$1" >"$DIR/channel.txt.tmp" && mv -f "$DIR/channel.txt.tmp" "$DIR/channel.txt" \
        || die "Couldn't write $DIR/channel.txt."
}

# ---- 1. this computer

check_computer() {
    if [ "$OS" = linux ]; then
        check_linux
        return 0
    fi
    if [ "$(uname -s)" != Darwin ]; then
        say "This installer is for macOS and Linux. On Windows, use install.ps1 (see the README)."
        die "This installer is for macOS and Linux only."
    fi
    case "$(uname -m)" in
        arm64 | x86_64) ;;
        *) die "This needs a Mac with Apple Silicon or an Intel processor." ;;
    esac
    macos=$(sw_vers -productVersion 2>/dev/null || echo 0)
    case "${macos%%.*}" in
        '' | *[!0-9]*) macos_major=0 ;;
        *) macos_major=${macos%%.*} ;;
    esac
    if [ "$macos_major" -lt 11 ]; then
        say "This needs macOS 11 or newer. This Mac has macOS $macos."
        die "macOS 11 or newer is needed."
    fi
    info "macOS $macos, $(uname -m)"

    # Apple's Command Line Tools bring git, make, the compiler and Python 3. Ask xcode-select first: with the tools
    # missing, running git or make would pop up Apple's installer window in the middle of this script.
    missing=""
    if ! xcode-select -p >/dev/null 2>&1 || ! xcrun --find clang >/dev/null 2>&1; then
        missing="Apple's Command Line Tools"
    else
        for tool in git make python3 curl; do
            command -v "$tool" >/dev/null 2>&1 || missing="${missing:+$missing, }$tool"
        done
    fi
    if [ -n "$missing" ]; then
        UI_FAIL_TEXT="not installed: $missing"
        say "Missing: $missing."
        say "Apple's Command Line Tools have all of these (git, make, the compiler and Python 3). To get them:"
        say "  1. Run: xcode-select --install"
        say "  2. Click Install in the window that opens, and wait until it finishes."
        say "  3. Run this command again."
        say "Nothing was changed."
        die "Missing: $missing. Run xcode-select --install, wait for it to finish, then run this again."
    fi
    info "Command Line Tools: $(xcode-select -p)"
    check_space
}

# The source is about 150 MB and a build folder about 150 MB (more with a fetched CMake), and an update keeps three
# build folders for a while (build, build-next, build-prev).
check_space() {
    probe="$DIR"
    while [ ! -d "$probe" ] && [ "$probe" != / ]; do probe=$(dirname "$probe"); done
    free_kb=$(df -Pk "$probe" 2>/dev/null | awk 'NR == 2 { print $4 }')
    case "$free_kb" in '' | *[!0-9]*) free_kb="" ;; esac
    if [ -n "$free_kb" ] && [ "$free_kb" -lt 1000000 ]; then
        say "There is only $((free_kb / 1024)) MB free where $DIR goes. The install needs about 1 GB free."
        say "Nothing was changed."
        die "Not enough free space on the disk (about 1 GB is needed)."
    fi
}

# ---- 1. this computer, on Linux (LINUX above)

# The build's packages under each package manager's names: the build workflow's linux job's list without its test-only
# packages (xvfb, mesa-vulkan-drivers, glslang-tools, libclang-18-dev), and the Vulkan loader, which the launcher opens
# at run time. Fedora's GCC keeps the static C++ library, which the launcher links in, in a package of its own. Arch
# does not split headers from libraries: its names are the packages that hold the headers (libglvnd the GL ones,
# libibus and libpipewire theirs), and pacman -T reads them as dependencies, so a package that provides one counts.
PKGS_APT="build-essential cmake ninja-build python3 git libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev
libxfixes-dev libxss-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl1-mesa-dev
libgl1-mesa-dev libdrm-dev libgbm-dev libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev
libibus-1.0-dev libvulkan1"
PKGS_DNF="gcc gcc-c++ libstdc++-static make cmake ninja-build python3 git libX11-devel libXext-devel libXrandr-devel
libXcursor-devel libXi-devel libXfixes-devel libXScrnSaver-devel libxkbcommon-devel wayland-devel
wayland-protocols-devel libdecor-devel mesa-libEGL-devel mesa-libGL-devel libdrm-devel mesa-libgbm-devel alsa-lib-devel
pulseaudio-libs-devel pipewire-devel dbus-devel systemd-devel ibus-devel vulkan-loader"
PKGS_PACMAN="gcc make cmake ninja python git pkgconf libx11 libxext libxrandr libxcursor libxi libxfixes libxss
libxkbcommon wayland wayland-protocols libdecor libglvnd mesa libdrm alsa-lib libpulse libpipewire dbus systemd-libs
libibus vulkan-icd-loader"

# The C++ compiler the build will use (CMake takes $CXX, else c++): GCC 13 or clang 18, or newer, the oldest that
# compile the port (the README's Building on Linux). Checked before any package is installed or sudo asks for a
# password, since an older one would fail the build only after both. With no compiler yet, the one apt would install is
# checked (apt-cache policy, which needs no root); dnf's and pacman's are checked once the package step has installed
# them ($1 = after). Stops with what to do when it is too old; says nothing new when it cannot tell. An install built
# with CXX set keeps it (install-info.txt's cxx, verify_next), so that its updates, the Update button's too, use it.
linux_compiler() { # [after]
    [ -z "${COMPILER_OK:-}" ] || return 0
    if [ -z "${CXX:-}" ]; then
        CXX=$(info_get "$DIR/build/install-info.txt" cxx)
        [ -z "$CXX" ] || export CXX
    fi
    _cxx=${CXX:-}
    if [ -z "$_cxx" ]; then
        for _c in c++ g++ clang++; do
            if command -v "$_c" >/dev/null 2>&1; then
                _cxx=$_c
                break
            fi
        done
    fi
    _kind=""
    _major=""
    _from=""
    if [ -n "$_cxx" ] && command -v "$_cxx" >/dev/null 2>&1; then
        _v=$("$_cxx" --version 2>/dev/null </dev/null)
        case "$_v" in
            *clang*) _kind=clang ;;
            *"Free Software Foundation"*) _kind=GCC ;;
        esac
        _major=$("$_cxx" -dumpversion 2>/dev/null </dev/null | sed -n '1p' | sed 's/[^0-9].*//')
        _from="$_cxx"
    elif [ -z "${CXX:-}" ] && [ -z "${1:-}" ] && command -v apt-cache >/dev/null 2>&1; then
        # the candidate's version, without its epoch: 4:11.2.0-1ubuntu1 is GCC 11
        _cand=$(apt-cache policy g++ 2>/dev/null </dev/null | sed -n 's/^ *Candidate: *//p' | sed -n '1p')
        case "$_cand" in
            "" | "(none)") ;;
            *)
                _kind=GCC
                _major=$(printf '%s\n' "$_cand" | sed 's/^[0-9]*://; s/[^0-9].*//')
                _from="the g++ that apt-get would install ($_cand)"
                ;;
        esac
    fi
    [ -n "$_kind" ] && [ -n "$_major" ] || return 0
    _need=13
    [ "$_kind" = GCC ] || _need=18
    if [ "$_major" -ge "$_need" ]; then
        info "The C++ compiler: $_kind $_major ($_from)."
        COMPILER_OK=1
        return 0
    fi
    # a newer one beside it, which CXX can name
    _other=""
    for _c in g++-16 g++-15 g++-14 g++-13 clang++-21 clang++-20 clang++-19 clang++-18; do
        if command -v "$_c" >/dev/null 2>&1; then
            _other=$_c
            break
        fi
    done
    _line="curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh |"
    UI_FAIL_TEXT="the C++ compiler is $_kind $_major; the build needs GCC 13 or clang 18"
    say "The build needs a C++ compiler of GCC 13 or clang 18, or newer, and $_from is $_kind $_major."
    if [ -n "$_other" ]; then
        say "This Linux also has $_other. To build with it, run the line with CXX=$_other in front of sh:"
        say "  $_line CXX=$_other sh"
    else
        say "Install GCC 13 or clang 18 (or newer) from your distribution, then run the line again with CXX set to it in"
        say "front of sh, for example:"
        say "  $_line CXX=g++-13 sh"
    fi
    if [ "${1:-}" = after ]; then
        say "The build's packages were installed; nothing else was changed."
    else
        say "Nothing was changed."
    fi
    die "The C++ compiler is $_kind $_major; the build needs GCC 13 or clang 18, or newer."
}

check_linux() {
    case "$(uname -m)" in
        x86_64 | aarch64 | arm64) ;;
        *) die "This needs a 64-bit Linux on an x86-64 or Arm (AArch64) processor; this one is $(uname -m)." ;;
    esac
    distro=$(sed -n 's/^PRETTY_NAME=//p' /etc/os-release 2>/dev/null | tr -d '"' | sed -n '1p')
    [ -n "$distro" ] || distro="an unknown distribution"
    info "Linux: $distro, $(uname -m)"
    # The space first: a full disk is found before anything is installed. Then the compiler, before the packages.
    check_space
    if [ -n "${TPW_INSTALL_STUB:-}" ] || [ "${TPW_INSTALL_PACKAGES:-}" = skip ]; then
        info "The build's packages: not looked for (TPW_INSTALL_PACKAGES=skip, or a test build)."
        TOOLS_FOUND="the build's packages were not looked for"
        [ -n "${TPW_INSTALL_STUB:-}" ] || linux_compiler
    else
        linux_compiler
        linux_packages
        linux_compiler after
    fi
    # What the script and the Makefile's first steps run (the compiler and CMake are the Makefile's to name).
    missing=""
    for tool in git make python3; do
        command -v "$tool" >/dev/null 2>&1 || missing="${missing:+$missing, }$tool"
    done
    if [ -n "$missing" ]; then
        UI_FAIL_TEXT="not installed: $missing"
        say "Missing: $missing. Install your distribution's packages of them, then run this again."
        say "Nothing was changed."
        die "Missing: $missing. Install them, then run this again."
    fi
}

# The package manager: PM (apt, dnf or pacman, or empty) and its list of the build's packages, PKGS.
linux_package_manager() {
    PM=""
    PKGS=""
    if command -v apt-get >/dev/null 2>&1 && command -v dpkg-query >/dev/null 2>&1; then
        PM=apt
        PKGS=$PKGS_APT
    elif command -v dnf >/dev/null 2>&1 && command -v rpm >/dev/null 2>&1; then
        PM=dnf
        PKGS=$PKGS_DNF
    elif command -v pacman >/dev/null 2>&1; then
        PM=pacman
        PKGS=$PKGS_PACMAN
    fi
    PKGS=$(printf '%s\n' "$PKGS" | tr '\n' ' ' | sed 's/  */ /g; s/ $//')
}

# The build's packages that are not installed, one line with a space between them (empty when none is missing).
linux_missing_packages() {
    case "$PM" in
        apt)
            # shellcheck disable=SC2086  # one name per word
            dpkg-query -W -f='${Package} ${Status}\n' $PKGS 2>/dev/null </dev/null | awk -v want="$PKGS" '
                $NF == "installed" { have[$1] = 1 }
                END { n = split(want, w, " "); for (i = 1; i <= n; i++) if (!(w[i] in have)) printf "%s%s", (out++ ? " " : ""), w[i] }'
            ;;
        dnf)
            _m=""
            for _p in $PKGS; do
                rpm -q "$_p" >/dev/null 2>&1 </dev/null || _m="${_m:+$_m }$_p"
            done
            printf '%s' "$_m"
            ;;
        pacman)
            # shellcheck disable=SC2086  # one name per word
            pacman -T $PKGS 2>/dev/null </dev/null | tr '\n' ' ' | sed 's/ $//'
            ;;
    esac
}

# The command that installs the packages $1 (as root: $2 is "sudo " or empty), as the player would type it.
linux_install_line() {
    case "$PM" in
        apt) printf '%sapt-get update && %sapt-get install --no-install-recommends %s\n' "$2" "$2" "$1" ;;
        dnf) printf '%sdnf install %s\n' "$2" "$1" ;;
        pacman) printf '%spacman -S --needed %s\n' "$2" "$1" ;;
    esac
}

# Runs the package manager as root on the packages $1, its output on the screen in plain mode (in the progress view, in
# the scratch file PM_OUT). As root as it is, else through sudo, which linux_root_ready has made sure needs no password
# now. Answers no question (it has been told what to install).
linux_install_packages() {
    _sudo=""
    [ "$(id -u)" = 0 ] || _sudo="sudo -n"
    case "$PM" in
        apt)
            # The package lists first. A list that cannot be read (a third-party source that is gone, say) makes
            # apt-get update fail without harming the others, so the install is tried with the lists as they are.
            # shellcheck disable=SC2086  # one name per word; _sudo is two words or none
            $_sudo env DEBIAN_FRONTEND=noninteractive apt-get update </dev/null \
                || echo "(apt-get update did not finish: installing from the package lists as they are)"
            # shellcheck disable=SC2086
            $_sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends $1 </dev/null
            ;;
        dnf)
            # shellcheck disable=SC2086
            $_sudo dnf install -y $1 </dev/null
            ;;
        pacman)
            # shellcheck disable=SC2086
            $_sudo pacman -S --needed --noconfirm $1 </dev/null
            ;;
    esac
}

# shellcheck disable=SC2329  # called through wait_for
linux_install_logged() {
    linux_install_packages "$1" >"$PM_OUT" 2>&1
}

# Whether the package manager can run as root now: this is root, or sudo needs no password, or there is a terminal
# for sudo to ask the password on, and it was given (asked here, once). Never asks when the output is not a terminal:
# the launcher's Update button reads it through a pipe, and a question there would wait for an answer nobody can give.
linux_root_ready() {
    [ "$(id -u)" = 0 ] && return 0
    command -v sudo >/dev/null 2>&1 || return 1
    sudo -n true >/dev/null 2>&1 </dev/null && return 0
    { [ -t 1 ] || [ -t 2 ]; } || return 1
    (: </dev/tty) 2>/dev/null || return 1
    if [ "$UI" = tty ]; then
        ui_break
        printf '  The build needs these packages, which are not installed: %s\n' "$1"
        printf '  sudo asks for your password to install them with %s:\n' "$PM_NAME"
    else
        info "sudo asks for your password to install them with $PM_NAME."
    fi
    # shellcheck disable=SC2024  # sudo reads the password from the terminal, not this file
    sudo -v </dev/tty
    _rc=$?
    [ "$UI" != tty ] || ui_resume
    return "$_rc"
}

# The build's packages: those missing are installed (with one password), or the player is told the command and nothing
# is changed.
linux_packages() {
    linux_package_manager
    if [ -z "$PM" ]; then
        UI_FAIL_TEXT="no apt-get, dnf or pacman to install the build's packages with"
        say "This Linux has none of apt-get, dnf and pacman, so this script cannot install what the build needs."
        say "It needs a C++ compiler (GCC 13 or newer), make, CMake 3.20 or newer, Git, Python 3, pkg-config and these"
        say "libraries with their development files (the names are Debian's):"
        say "  $(printf '%s\n' "$PKGS_APT" | tr '\n' ' ' | sed 's/^build-essential cmake ninja-build python3 git //')"
        say "Once they are installed, run the line again with TPW_INSTALL_PACKAGES=skip in front of sh."
        say "Nothing was changed."
        die "This Linux has no apt-get, dnf or pacman. Install the build's packages yourself (see above), then run this again."
    fi
    case "$PM" in apt) PM_NAME=apt-get ;; *) PM_NAME=$PM ;; esac
    missing=$(linux_missing_packages)
    if [ -z "$missing" ]; then
        info "The build's packages are installed ($PM_NAME)."
        TOOLS_FOUND="the build's packages are installed"
        return 0
    fi
    count=$(printf '%s\n' "$missing" | wc -w | tr -d ' ')
    sudo_word="sudo "
    [ "$(id -u)" != 0 ] || sudo_word=""
    line=$(linux_install_line "$missing" "$sudo_word")
    if ! linux_root_ready "$missing"; then
        UI_FAIL_TEXT="$count packages the build needs are not installed"
        say "The build needs these packages, which are not installed: $missing."
        if [ "$(id -u)" != 0 ] && ! command -v sudo >/dev/null 2>&1; then
            line=$(linux_install_line "$missing" "")
            say "There is no sudo here to install them with. As root, run:"
        else
            say "To install them, run:"
        fi
        say "  $line"
        say "then run this again. Nothing was changed."
        die "Missing packages: $missing. Install them ($line), then run this again."
    fi
    info "The build needs these packages, which are not installed: $missing"
    info "Installing them with $PM_NAME."
    ui_active tools "installing $count packages with $PM_NAME"
    if [ "$UI" = tty ]; then
        PM_OUT=$(mktemp "${TMPDIR:-/tmp}/tpw-packages.XXXXXX") || die "Couldn't make a scratch file for the package manager's output."
        wait_for linux_install_logged "$missing"
        _rc=$?
    else
        linux_install_packages "$missing"
        _rc=$?
    fi
    if [ "$_rc" != 0 ]; then
        if [ "$UI" = tty ]; then
            UI_FAIL_TEXT="$PM_NAME could not install them"
            say "$PM_NAME could not install the packages. Its last lines:"
            # not a pipe: the progress view keeps say's lines in a variable, which a pipe's subshell would lose
            while IFS= read -r _l; do say "      $_l"; done <<EOF
$(tail -n 15 "$PM_OUT")
EOF
            rm -f "$PM_OUT"
        fi
        if [ "$PM" = pacman ]; then
            say "When pacman cannot find a package, the system's package lists are older than the mirror's: update the"
            say "system first (sudo pacman -Syu), then run this again."
        fi
        say "The launcher was not built and nothing else was changed. To install the packages yourself:"
        say "  $line"
        die "Installing the build's packages with $PM_NAME failed. Nothing else was changed."
    fi
    [ "$UI" != tty ] || rm -f "$PM_OUT"
    still=$(linux_missing_packages)
    if [ -n "$still" ]; then
        say "After $PM_NAME ran, these packages are still not installed: $still."
        die "The packages $still are still missing after $PM_NAME ran. Nothing else was changed."
    fi
    info "Installed: $missing"
    TOOLS_FOUND="installed $count packages the build needs with $PM_NAME"
}

# ---- 2. the downloads

# Which release or commit to install. Sets TAG (stable only) and checks GitHub answers, before anything is made.
pick_target() {
    if [ "$CHANNEL" = dev ]; then
        TAG=""
        out=$(git ls-remote "$REPO" refs/heads/main 2>&1 </dev/null) || no_network "$out"
        [ -n "$out" ] || die "The repository has no main branch."
        return 0
    fi
    out=$(git ls-remote --tags --refs "$REPO" 2>&1 </dev/null) || no_network "$out"
    # Releases are the tags vX.Y.Z. The highest by number, not by letters (v0.0.10 comes after v0.0.9).
    newest=$(printf '%s\n' "$out" \
        | awk '{ n = $2; sub(/^refs\/tags\//, "", n); if (n ~ /^v[0-9]+\.[0-9]+\.[0-9]+$/) print substr(n, 2) }' \
        | sort -t. -k1,1n -k2,2n -k3,3n | tail -n 1)
    if [ -z "$newest" ]; then
        if [ "$switching" = 1 ]; then
            # a dev install, run without --dev before any release exists: it stays on main, and that is no bug
            ui_warn installed "this install follows main (${old_version:-unknown}); there is no release to switch it to yet"
            say "No release has been published yet. This install follows main (the development version); to update it, run:"
            say "  themepark update --dev"
            say "Nothing was changed."
            die "No release has been published yet. This install follows main; run themepark update --dev to update it."
        fi
        say "No release has been published yet, so there is nothing to install by default."
        say "To try the version that is being made (it can have bugs), run the same command with --dev:"
        say "  curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh -s -- --dev"
        say "Nothing was changed."
        die "No release has been published yet. Use --dev to install the development version."
    fi
    TAG="v$newest"
    info "Newest release: $newest"
    UI_VERSION=$newest
}

git_src() {
    git -C "$SRC" "$@" </dev/null
}

# Clones or fetches the source and checks out the wanted commit, submodules included. Sets COMMIT and VERSION.
get_source() {
    if [ -d "$SRC/.git" ]; then
        git_src remote set-url origin "$REPO" || die "Couldn't use the source folder $SRC."
    elif [ -e "$SRC" ] || [ -L "$SRC" ]; then
        say "$SRC exists but is not a git clone, so this script cannot use it. Move it away and run this again."
        die "$SRC is in the way. Move it away and run this again."
    else
        info "Downloading the source (a clone of $REPO)"
        ui_active "$UI_SRC" "downloading tpw-port"
        fetch_logged git clone --no-checkout "$REPO" "$SRC" </dev/null || no_network "The download of the source did not finish."
    fi

    if [ "$CHANNEL" = dev ]; then
        info "Fetching main"
        ui_active "$UI_SRC" "fetching main"
        fetch_logged git_src fetch --force --no-tags origin "+refs/heads/main:refs/remotes/origin/main" \
            || no_network "The download of the source did not finish."
        ref="refs/remotes/origin/main"
    else
        info "Fetching $TAG"
        ui_active "$UI_SRC" "fetching $TAG"
        fetch_logged git_src fetch --force --no-tags origin "+refs/tags/$TAG:refs/tags/$TAG" \
            || no_network "The download of the source did not finish."
        ref="refs/tags/$TAG"
    fi
    COMMIT=$(git_src rev-parse --verify "$ref^{commit}" 2>/dev/null) || die "The source has no $ref."
    # the view's title names the version as soon as the commit is known (the checkout and the submodules take a while);
    # VERSION itself is read from the checkout below, and a version that does not parse is left to that check
    if [ "$UI" = tty ]; then
        _v=$(git_src show "$COMMIT:launcher/VERSION.txt" 2>/dev/null | sed -n '1p' | tr -d '\r')
        case "$_v" in [0-9]*.[0-9]*.[0-9]* | [0-9]*.[0-9]*.[0-9]*-dev) UI_VERSION=$_v ;; esac
    fi

    # The source is this script's own. A change somebody made in it would be lost by the checkout: stop instead. A
    # clone not checked out yet has no index (and git would call every file deleted). Submodules are left out of the
    # check: they differ from the pinned commits between a checkout and their update.
    # A checkout that was ended half way (a kill, a power cut) left files of both versions and git's lock behind, and the
    # marker says so: those are not somebody's changes, and the checkout is made again over them.
    afresh=""
    if [ -f "$SRC/.git/tpw-checkout" ]; then
        info "The last update was ended while it unpacked the source: unpacking it again"
        find "$SRC/.git" -name index.lock -type f -exec rm -f {} +
        afresh=-f
    elif [ -f "$SRC/.git/index" ] && [ -n "$(git_src status --porcelain --ignore-submodules=all 2>/dev/null)" ]; then
        say "$SRC has changes that this script did not make, and switching versions would overwrite them."
        say "Move that folder away (or the changes out of it) and run this again."
        die "The source folder has changes of its own: $SRC"
    fi
    printf '' >"$SRC/.git/tpw-checkout" || die "Couldn't write in the source folder $SRC."
    # shellcheck disable=SC2086  # an option or nothing
    git_src checkout -q $afresh --detach "$COMMIT" || die "Couldn't switch the source to $COMMIT."
    git_src submodule sync -q --recursive || die "Couldn't read the source's submodules."
    info "Downloading the submodules"
    ui_active "$UI_SRC" "downloading the submodules"
    fetch_logged git_src submodule update --init --recursive --force \
        || no_network "The download of the submodules did not finish."
    rm -f -- "$SRC/.git/tpw-checkout"

    VERSION=$(sed -n '1p' "$SRC/launcher/VERSION.txt" 2>/dev/null | tr -d '\r')
    case "$VERSION" in
        [0-9]*.[0-9]*.[0-9]* | [0-9]*.[0-9]*.[0-9]*-dev) ;;
        *) die "The source does not name its version (launcher/VERSION.txt)." ;;
    esac
    # A release names its version in its tag too, and release.yml refuses a tag that does not match.
    if [ "$CHANNEL" = stable ] && [ "v$VERSION" != "$TAG" ]; then
        die "The release $TAG says it is version $VERSION. Not installing it."
    fi
    info "Source: $COMMIT (version $VERSION)"
    UI_VERSION=$VERSION
}

# Makes an empty DIR/build-next and fetches the build's tools into it, so that a lost connection shows up now. A CMake
# the current build fetched is copied over first (the same pinned one, unless the Makefile's pin changed, and then the
# build fetches the new one).
# make TARGET in the source, into build-next, its output on the screen (as it is) and in the log (with nothing personal
# in it, see scrub_tee), its exit code in $RC.
# shellcheck disable=SC2329  # called through wait_for
make_logged() {
    rm -f -- "$RC"   # as in logged
    if [ "$UI" = tty ]; then
        { make -C "$SRC" BUILD="$NEXT" "$1" </dev/null 2>&1; echo $? >"$RC"; } | scrub_tee "$LOG" >/dev/null
    else
        { make -C "$SRC" BUILD="$NEXT" "$1" </dev/null 2>&1; echo $? >"$RC"; } | scrub_tee "$LOG"
    fi
}

# Reads the build's output on stdin: it goes unchanged to the screen, and a copy with nothing personal in it is
# appended to the log $1 (the log is what a player is asked to send; the screen is theirs). The rules are those of
# platform/log_scrub.h, whose head says what becomes what and what stays: homes, drives, account, person's and computer
# names, network addresses, e-mail addresses, passwords and tokens, in every spelling (any case, \ for /, separators
# written twice, %20, "\ ", and git's \303\274). Not here, since no program prints them on a Mac or a Linux: \\SERVER\SHARE,
# Windows SIDs and disk numbers. Scrubbing again changes nothing. devtools/test_install_log_scrub.sh tests it.
scrub_tee() {
    TPW_S_LOG=$1 \
        TPW_S_HOMES="$(printf '%s\n%s\n' "$HOME" "$(cd "$HOME" 2>/dev/null && pwd -P)")" \
        TPW_S_ACCOUNTS="$(for d in /Users/* /home/*; do [ -d "$d" ] && printf '%s\n' "$d"; done 2>/dev/null)" \
        TPW_S_USERS="$(printf '%s\n' "${USER:-}" "${LOGNAME:-}" "${SUDO_USER:-}" "$(id -un 2>/dev/null)")" \
        TPW_S_PERSON="${TPW_INSTALL_PERSON:-$(person_name 2>/dev/null)}" \
        TPW_S_HOSTS="${TPW_INSTALL_HOSTNAME:-$(host_names 2>/dev/null)}" \
        TPW_S_VOLUMES="$(ls /Volumes 2>/dev/null)" \
        TPW_S_MOUNTS="$(for m in /run/media/*/* /media/*/*; do [ -d "$m" ] && printf '%s\n' "$m"; done 2>/dev/null)" \
        LC_ALL=C awk '
function isword(c) { return c ~ /[A-Za-z0-9_-]/ || c >= "\200" }
function isname(c) { return c == "." || isword(c) }
function isletter(c) { return c ~ /[A-Za-z]/ || c >= "\200" }
function last(s) { return substr(s, length(s), 1) }
# TEXT as a pattern that finds each of its spellings, in any case.
function spelled(text,   out, i, c, d, k) {
    out = ""
    for (i = 1; i <= length(text); i++) {
        c = substr(text, i, 1)
        if (c == "/" || c == "\\") {
            out = out SEP
        } else if (c == " ") {
            out = out "(\\\\? |%20)"
        } else if (c ~ /[A-Za-z]/) {
            out = out "[" tolower(c) toupper(c) "]"
        } else if (c == "\303" && i < length(text)) {   # an accented letter: either case, composed or not, and in Latin-1
            i++
            d = ORD[substr(text, i, 1)] % 32
            k = substr("aaaaaa.ceeeeiiii.nooooo..uuuuy..", d + 1, 1)
            out = out "(" byte(195) "(" byte(128 + d) "|" byte(160 + d) ")|" sprintf("%c", 192 + d) "|" sprintf("%c", 224 + d)
            if (k != ".") out = out "|[" k toupper(k) "](\314|%[Cc][Cc]|\\\\314)([\200-\277]|%[89ABab][0-9A-Fa-f]|\\\\2[0-7][0-7])"
            out = out ")"
        } else if (c >= "\200") {
            out = out byte(ORD[c])
        } else if (c ~ /[0-9_-]/) {
            out = out c
        } else if (c == "^") {
            out = out "\\^"
        } else {
            out = out "[" c "]"
        }
    }
    return out
}
# A byte beyond ASCII: itself, of a URL, or as git writes it.
function byte(n,   hex) {
    hex = sprintf("%02x", n)
    return "(" sprintf("%c", n) "|%" either(hex) "|\\\\" sprintf("%o", n) ")"
}
function either(word,   out, i, c) {
    out = ""
    for (i = 1; i <= length(word); i++) {
        c = substr(word, i, 1)
        out = out (c ~ /[A-Za-z]/ ? "[" tolower(c) toupper(c) "]" : c == " " ? "[ ]" : c)
    }
    return out
}
# The longest run of plain letters and digits in TEXT, small: a line without it holds no spelling of TEXT.
function cue(text,   best, run) {
    best = ""
    text = tolower(text)
    while (match(text, /[a-z0-9]+/)) {
        run = substr(text, RSTART, RLENGTH)
        if (length(run) > length(best)) best = run
        text = substr(text, RSTART + RLENGTH)
    }
    return best
}
# Each place of s where RE is and fits(HOW) says yes becomes REP (which fits may change, as it may the length it takes, LEN).
function each(s, re, how, rep,   out, was, start, size) {
    out = was = ""
    while (match(s, re)) {
        start = RSTART
        size = RLENGTH
        if (size < 1) break
        was = was substr(s, 1, start - 1)
        out = out substr(s, 1, start - 1)
        s = substr(s, start)
        REP = rep
        LEN = size
        if (fits(how, was, substr(s, 1, size), substr(s, size + 1))) {
            out = out REP
        } else {
            LEN = 1
            out = out substr(s, 1, 1)
        }
        was = was substr(s, 1, LEN)
        s = substr(s, LEN + 1)
    }
    return out s
}
# Whether a path may begin after WAS: nothing of a longer path or a name before it, but for the letters of an option (-I).
function begins(was,   c) {
    if (was == "") return 1
    c = last(was)
    if (!(isname(c) || c == "/" || c == "\\" || c == "~")) return 1
    return was ~ /(^|[^A-Za-z0-9_.-])-[A-Za-z]+$/ || was ~ /\\[nrt]$/ || was ~ /\033\[[0-9;]*m$/
}
# Whether a name ends before POST (a final dot is the end of a sentence).
function ends(post) {
    sub(/^\.+/, "", post)
    return post == "" || !isname(substr(post, 1, 1))
}
# How long the name of a folder at the start of T is. In quotes it may hold spaces; else words that lead to a separator
# belong to it.
function segment(t, quoted,   n, words) {
    if (!match(t, quoted ? SEGQ : SEG)) return 0
    n = RLENGTH
    for (words = 0; !quoted && words < 2 && match(substr(t, n + 1), WORDS); words++) {
        match(substr(t, n + 1), /^ [^ \/\\%]+/)
        n += RLENGTH
    }
    while (n > 1 && substr(t, n, 1) == ".") n--
    return n
}
# Whether a name between WAS and POST is a whole folder of a path that begins at a root, a drive, a home or a dot.
function infolder(was, post,   closed) {
    if (was !~ (SEP "$")) return 0
    if (was ~ /%[25][FfCc]$/) return 1
    closed = post ~ ("^" SEP)
    if (!closed && !ends(post)) return 0
    sub(/.*["|*?]/, "", was)
    if (closed) sub(/.*[,;:] /, "", was)
    else sub(/.* /, "", was)
    if (was ~ ("(^|[^A-Za-z0-9_.\200-\377-])(~|[.][.]?|[A-Za-z]:|%[A-Za-z]+%)[/\\\\]")) return 1
    if (was ~ (ROOT "[/\\\\]+[^/\\\\]")) return 1
    return closed && was ~ (ROOT "[/\\\\]+$")
}
# Whether HIT stands as a word: a capital after a small letter begins one (AlexPC), and an s ends one.
function alone(was, hit, post,   before, after) {
    before = last(was)
    after = substr(post, 1, 1)
    if (hit !~ /[^\200-\377]/ && length(hit) >= 4) return 1
    if (isletter(before) && !(before ~ /[a-z]/ && hit ~ /^[A-Z]/) && was !~ /\\[nrt]$/ && was !~ /\033\[[0-9;]*m$/) return 0
    if (!isletter(after) || (hit ~ /[a-z]$/ && after ~ /[A-Z]/) || post ~ /^\342\200\231/) return 1
    return post ~ /^[sS]($|[^A-Za-z\200-\377])/
}
# The value at the start of POST after a key that ended in HIT (its " or none), to the end of the line or not.
function value(hit, post, line,   quote, n) {
    quote = last(hit)
    if (quote == "\"") n = hit ~ /\\"$/ ? match(post, /^[^"\\]+/) : match(post, /^[^"]+/)
    else if (quote == "\047") n = match(post, /^[^\047]+/)
    else if (line) n = match(post, /^[^"]+/)
    else n = match(post, /^[^ \t",;&)}]+/)
    return n && post !~ /^[<*]/ ? RLENGTH : 0
}
function fits(how, was, hit, post,   n, low, c, parts, k, groups) {
    c = last(was)
    if (how == "root") return begins(was) && ends(post)
    if (how == "users" || how == "home") {
        n = segment(post, c ~ /["\047]/)
        low = tolower(substr(post, 1, n))
        if (n == 0 || low == "shared" || low == "public" || low == "default" || low == "all") return 0
        if (how == "users" && hit ~ /^[A-Za-z]/ && !begins(was)) return 0
        LEN = length(hit) + n
        if (begins(was)) REP = hit ~ /^[\/%]/ && hit !~ /^%5/ ? "~" : "%USERPROFILE%"
        else REP = hit "<user>"
        return how == "users" || begins(was) || was ~ /\/(var|export|usr)$/
    }
    if (how == "volume") {
        n = segment(post, c ~ /["\047]/)
        LEN = length(hit) + n
        REP = hit "<volume>"
        return n > 0 && (begins(was) || was ~ /\/Cryptexes\/OS$/)
    }
    if (how == "mount") {
        n = segment(post, c ~ /["\047]/)
        if (n == 0 || !begins(was) || !match(substr(post, n + 1), "^" SEP)) return 0
        n += RLENGTH
        k = segment(substr(post, n + 1), c ~ /["\047]/)
        LEN = length(hit) + n + k
        REP = hit "<user>/<volume>"
        return k > 0
    }
    if (how == "disk") {
        n = segment(post, c ~ /["\047]/)
        LEN = length(hit) + n
        REP = hit "<id>"
        return n > 0
    }
    if (how == "yes") return 1
    if (how == "mac") return !isword(c) && c != ":" && post !~ /^([0-9A-Fa-f]|[:-][0-9A-Fa-f])/
    if (how == "ip4") return c !~ /[A-Za-z0-9.-]/ && post !~ /^([0-9]|\.[0-9])/ && hit !~ /^127\./ && hit != "0.0.0.0"
    if (how == "ip6") {
        if (isname(c) || c == ":" || hit !~ /[0-9]/) return 0
        if (post != "" && isword(substr(post, 1, 1))) return 0
        if (hit ~ /[^:]:$/) {   # the colon is the text around it
            hit = substr(hit, 1, length(hit) - 1)
            LEN = length(hit)
        }
        groups = 0
        n = split(hit, parts, ":")
        for (k = 1; k <= n; k++) {
            if (length(parts[k]) > 4) return 0
            if (parts[k] != "") groups++
        }
        k = gsub(/::/, "::", hit)
        if (match(post, /^%[A-Za-z0-9_-]+/)) LEN += RLENGTH
        return k == 0 ? groups == 8 : k == 1 && hit !~ /:::/ && groups >= 2 && groups <= 7
    }
    if (how == "token") return length(hit) >= 20
    if (how == "email") {
        if (isname(c) || c == "+" || hit ~ /^\./ || tolower(hit) ~ /^git(@|%40)/ || hit ~ /@[0-9]x\./) return 0
        while (match(hit, /[.-]$/)) hit = substr(hit, 1, length(hit) - 1)
        LEN = length(hit)
        return hit ~ /\.[A-Za-z][A-Za-z]+$/
    }
    if (how == "key") {
        if (c ~ /[A-Za-z0-9]/ || c >= "\200" || (hit ~ / $/ && hit !~ /[=:]/ && was !~ /--$/)) return 0
        low = tolower(hit)
        n = value(hit, post, low ~ /^(cookie|authorization)/)
        LEN = length(hit) + n
        REP = hit (low ~ /^(ssid|serial|machine)/ ? "<id>" : "<secret>")
        return n > 0
    }
    if (how == "variable") {
        n = value(hit, post, 0)
        LEN = length(hit) + n
        REP = hit (hit ~ /^(USER|LOGNAME|USERNAME|SUDO_USER)=/ ? "<user>" : "<computer>")
        return n > 0 && !isword(c)
    }
    if (how == "after") {   # user=NAME
        if (isname(c) || !ends(post)) return 0
        match(hit, AFTER)
        REP = substr(hit, 1, RLENGTH) "<user>"
        return 1
    }
    if (how == "host") {
        if (isword(c) || (post != "" && isword(substr(post, 1, 1)))) return 0
        return c == "@" || (length(NOW) >= 6 || (length(NOW) >= 4 && hit == NOW))
    }
    # an account or a person
    if (ALONE && alone(was, hit, post)) return 1
    if (isname(c)) return 0
    return post ~ /^(@|%40)([A-Za-z<]|[0-9]+\.[0-9]+\.)/ || (FOLDER && infolder(was, post))
}
function scrub(s,   k, low) {
    gsub(/[Ff][Ii][Ll][Ee]:\/\//, "&\001", s)   # (the two are no part of the path after them)
    gsub(/\/\/\001/, "\001", s)
    low = tolower(s)
    if (low ~ /users/) s = each(s, "[A-Za-z](:|%3[Aa])" SEP either("users") SEP, "users", "")
    for (k = 1; k <= NR_; k++) if (index(low, RC[k])) s = each(s, R[k], "root", RR[k])
    if (low ~ /user|login|logname|owner|account/)
        for (k = 1; k <= NU; k++) if (index(low, UC[k])) s = each(s, AFTER UR[k], "after", "")
    if (low ~ /users/) s = each(s, SEP either("users") SEP, "users", "")
    if (s ~ /home/) s = each(s, SEP "home" SEP, "home", "")
    if (low ~ /volumes/) s = each(s, SEP either("volumes") SEP, "volume", "")
    if (low ~ /media/) s = each(s, "(" SEP "run)?" SEP "media" SEP, "mount", "")
    if (s ~ /folders/) s = each(s, SEP "var" SEP "folders" SEP "[A-Za-z0-9_]+" SEP "[A-Za-z0-9_]+", "yes", "/var/folders/<id>")
    if (s ~ /\/dev\/disk\/by-/) s = each(s, "/dev/disk/by-[a-z]+/", "disk", "")
    if (low ~ /onedrive/) s = each(s, either("onedrive") "(\\\\? |%20)*-[^/\\\\\"\047]*", "yes", "OneDrive")
    if (low ~ /[0-9a-f][0-9a-f][:-][0-9a-f][0-9a-f][:-][0-9a-f][0-9a-f][:-]/) {
        s = each(s, HH ":" HH ":" HH ":" HH ":" HH ":" HH, "mac", "<mac>")
        s = each(s, HH "-" HH "-" HH "-" HH "-" HH "-" HH, "mac", "<mac>")
    }
    if (s ~ /[0-9]\.[0-9]+\.[0-9]+\.[0-9]/) s = each(s, D "[.]" D "[.]" D "[.]" D, "ip4", "<ip>")
    if (s ~ /::|[0-9A-Fa-f]:[0-9A-Fa-f]+:[0-9A-Fa-f]+:[0-9A-Fa-f]+:/) s = each(s, "[0-9A-Fa-f]*:[0-9A-Fa-f:]+", "ip6", "<ip>")
    if (s ~ /:\/\/[^\/\\@ \t"<]+@/) s = each(s, "://[^/\\\\@ \t\"<]+@", "yes", "://<user>@")
    if (s ~ /gh[pousr]_|github_pat_/) s = each(s, "(gh[pousr]|github_pat)_[A-Za-z0-9_]+", "token", "<secret>")
    if (low ~ /passw|passph|token|secret|key|ses[s]ion|cookie|authoriz|ssid|serial|machine/) s = each(s, KEYS, "key", "")
    if (s ~ /(USER|NAME|DOMAIN|SERVER)=/) s = each(s, VARIABLES, "variable", "")
    if (s ~ /@|%40/) s = each(s, "[A-Za-z0-9_.+%\200-\377-]+(@|%40)[A-Za-z0-9.-]+", "email", "<email>")
    low = tolower(s)
    for (k = 1; k <= NC; k++) {
        NOW = CT[k]
        if (index(low, CC[k])) s = each(s, CR[k], "host", "<computer>")
    }
    for (k = 1; k <= NU; k++) {
        ALONE = UA[k]
        FOLDER = UF[k]
        if (index(low, UC[k])) s = each(s, UR[k], "user", "<user>")
    }
    gsub(/\001/, "//", s)
    return s
}
function root(text, rep) {
    while (length(text) > 1 && text ~ /\/$/) text = substr(text, 1, length(text) - 1)
    if (length(text) < 3) return
    NR_++
    RTEXT[NR_] = text
    RR[NR_] = rep
}
function user(text,   k, low) {
    low = tolower(text)
    if (text == "" || (low in SEEN)) return
    SEEN[low] = 1
    NU++
    UT[NU] = text
}
function host(text,   low) {
    low = tolower(text)
    if (text == "" || (low in NOHOST) || (low in SEENHOST)) return
    SEENHOST[low] = 1
    NC++
    CT[NC] = text
}
function words(text, into,   list, n, k) {
    n = split(text, list, " ")
    for (k = 1; k <= n; k++) into[list[k]] = 1
}
BEGIN {
    for (k = 1; k < 256; k++) ORD[sprintf("%c", k)] = k
    SEP = "(/|\\\\|%2[Ff]|%5[Cc])+"
    HH = "[0-9A-Fa-f][0-9A-Fa-f]"
    D = "(25[0-5]|2[0-4][0-9]|1[0-9][0-9]|[1-9]?[0-9])"
    NAMED = "\\\\ |\047[A-Za-z]|%[013-46-9A-Fa-f][0-9A-Fa-f]|%2[0-9A-Ea-e]|%5[0-9ABD-Fabd-f])+"
    SEG = "^([^]/\\\\ \t\"\047<>|:*?,;(){}%[]|" NAMED
    SEGQ = "^([^]/\\\\\t\"\047<>|:*?,;(){}%[]|" NAMED
    WORDS = "^ [A-Za-z0-9_\200-\377][A-Za-z0-9_.\047\200-\377-]*( [A-Za-z0-9_\200-\377][A-Za-z0-9_.\047\200-\377-]*)?(/|\\\\|%2[Ff]|%5[Cc])"
    ROOT = "(^|[^A-Za-z0-9_.~>/\\\\\200-\377-]|(^|[^A-Za-z0-9_.-])-[A-Za-z]+)"
    AFTER = "(" either("username") "|" either("user name") "|" either("user") "|" either("login") "|" either("logname") "|" either("owner") "|" either("account") ")[\"\047]?[ \t]*[=:][ \t]*[\"\047]?"
    n = split("password passwd passphrase token secret apikey api_key api-key access_key access-key private_key cookie authorization ssid serial_number serialnumber machine-id machine_id machineguid", key, " ")
    KEYS = either("serial number") "|" either("ses" "sion") "[ _-]?" either("id")
    for (k = 1; k <= n; k++) KEYS = KEYS "|" either(key[k])
    KEYS = "(" KEYS ")(\\\\?[\"\047]? *[=:] *\\\\?[\"\047]?| )"
    VARIABLES = "(USER|LOGNAME|USERNAME|SUDO_USER|HOSTNAME|COMPUTERNAME|USERDOMAIN|USERDNSDOMAIN|LOGONSERVER)=[\"\047]?"
    # the lists of platform/log_scrub.h (devtools/check_log_privacy.py compares them)
    words("home users user root media volumes run mnt opt usr var tmp temp bin lib lib64 etc srv local share shared public system library applications windows games game data init logs saves mods music sound movies downloads documents desktop steam wine src source build include tools test backup disk drive", FOLDERS)
    FOLDERS["program files"] = 1
    words("user users player owner guest admin administrator account computer laptop office home work personal private public share shared local system desktop documents downloads library applications media volumes disk drive backup folder file files path root data temp test tests tool tools source build include release debug dev main master version code game games launcher theme park world sim sam gold ride rides mod mods save saves log logs music sound audio video movie movies font fonts language english german french spanish italian dutch swedish united kingdom states steam wine deck linux ubuntu debian fedora arch mac macos windows win apple intel nvidia radeon amd mesa vulkan opengl metal microsoft dell the and for from with not will may can don per yes off none true false new old real full long short little part list line page text frame case max min mark major count total size space price power value val len time date day days screen display window mouse key keys device driver card memory process thread module server client host name names online network open read write play exit error failed skip update install installer import export edition settings setting resolution unknown default trying think those shadow art black white green brown gray grey red blue van von der den del los las volume secret email", ORDINARY)
    words("localhost localdomain local host computer desktop laptop server macbook imac windows unknown default user admin linux ubuntu debian fedora arch archlinux steamdeck bazzite nobara manjaro mint raspberrypi workgroup launcher game", NOHOST)

    n = split(ENVIRON["TPW_S_HOMES"], in_, "\n")
    for (k = 1; k <= n; k++) {
        root(in_[k], "~")
        if (length(in_[k]) >= 3) { sub(/\/+$/, "", in_[k]); sub(/.*\//, "", in_[k]); user(in_[k]) }
    }
    n = split(ENVIRON["TPW_S_ACCOUNTS"], in_, "\n")
    for (k = 1; k <= n; k++) if (in_[k] !~ /\/(Shared|Guest|lost[+]found)$/) root(in_[k], "~")
    n = split(ENVIRON["TPW_S_VOLUMES"], in_, "\n")
    for (k = 1; k <= n; k++) if (in_[k] != "") root("/Volumes/" in_[k], "/Volumes/<volume>")
    n = split(ENVIRON["TPW_S_MOUNTS"], in_, "\n")
    for (k = 1; k <= n; k++) root(in_[k], (substr(in_[k], 1, 5) == "/run/" ? "/run" : "") "/media/<user>/<volume>")
    n = split(ENVIRON["TPW_S_USERS"], in_, "\n")
    for (k = 1; k <= n; k++) user(in_[k])
    user(ENVIRON["TPW_S_PERSON"])
    n = split(ENVIRON["TPW_S_PERSON"], in_, /[ \t,()]+/)
    for (k = 1; k <= n; k++) if (length(in_[k]) >= 3) user(in_[k])
    n = split(ENVIRON["TPW_S_HOSTS"], in_, "\n")
    for (k = 1; k <= n; k++) { host(in_[k]); sub(/\..*/, "", in_[k]); host(in_[k]) }
    # longest first
    for (k = 2; k <= NR_; k++) for (j = k; j > 1 && length(RTEXT[j]) > length(RTEXT[j - 1]); j--) {
        t = RTEXT[j]; RTEXT[j] = RTEXT[j - 1]; RTEXT[j - 1] = t
        t = RR[j]; RR[j] = RR[j - 1]; RR[j - 1] = t
    }
    for (k = 2; k <= NU; k++) for (j = k; j > 1 && length(UT[j]) > length(UT[j - 1]); j--) { t = UT[j]; UT[j] = UT[j - 1]; UT[j - 1] = t }
    for (k = 2; k <= NC; k++) for (j = k; j > 1 && length(CT[j]) > length(CT[j - 1]); j--) { t = CT[j]; CT[j] = CT[j - 1]; CT[j - 1] = t }
    for (k = 1; k <= NR_; k++) { R[k] = spelled(RTEXT[k]); RC[k] = cue(RTEXT[k]) }
    for (k = 1; k <= NC; k++) { CR[k] = spelled(CT[k]); CC[k] = cue(CT[k]) }
    for (k = 1; k <= NU; k++) {
        UR[k] = spelled(UT[k])
        UC[k] = cue(UT[k])
        t = tolower(UT[k])
        UF[k] = length(t) >= 2 && !(t in FOLDERS)
        UA[k] = length(t) >= 3 && t ~ /[^0-9]/ && !(t in FOLDERS) && !(t in ORDINARY)
    }
    out = ENVIRON["TPW_S_LOG"]
}
{
    print $0
    fflush()
    print scrub($0) >> out
    fflush(out)
}'
}

# The person's name of this account, "" when the system has none.
person_name() {
    if [ "$(uname -s)" = Darwin ]; then
        id -F
    else
        getent passwd "$(id -un)" | cut -d: -f5 | cut -d, -f1
    fi
}

# This computer's names, one on a line: the network's, and a Mac's own two.
host_names() {
    hostname || uname -n
    if [ "$(uname -s)" = Darwin ]; then
        scutil --get ComputerName
        scutil --get LocalHostName
    fi
}

prepare_next() {
    remove_own build-next
    mkdir -p "$NEXT" || die "Couldn't make $NEXT."
    if [ -d "$DIR/build/cmake" ]; then
        cp -R "$DIR/build/cmake" "$NEXT/cmake" 2>/dev/null || true
    fi
    if [ "$UI" != tty ]; then   # the progress view started the log at the downloads
        : >"$LOG"
        LOG_STARTED=1
    fi
    info "$TOOLS_STEP"
    ui_active "$UI_SRC" "$TOOLS_ROW"
    wait_for make_logged find-cmake
    if [ "$(cat "$RC" 2>/dev/null)" != 0 ]; then
        if grep -q "Could not download CMake" "$LOG"; then
            no_network "The download of CMake did not finish."
        fi
        die "Getting the build's tools failed. The output is above and in $LOG."
    fi
    [ "$UI" = tty ] && ui_done "$UI_SRC" "$UI_GOT"   # the row gets its text back
    return 0
}

# ---- 3. the build

build_next() {
    info "Compiling into $NEXT. The first time takes a few minutes."
    UI_BUILD_START=$(date +%s)
    UI_STAGE=0
    UI_TICK=ui_build_tick
    [ "$UI" = tty ] && ui_build_tick
    wait_for make_logged launcher
    UI_TICK=""
    fmt_dur $(($(date +%s) - UI_BUILD_START))
    if [ "$(cat "$RC" 2>/dev/null)" != 0 ]; then
        if [ "$UI" = tty ]; then
            ui_close fail "failed after $DUR"
            if [ -x "$DIR/build/tpw_launcher" ]; then
                printf '\n  The launcher in use (%s) is untouched and still works.\n' "$(info_get "$DIR/build/install-info.txt" version)"
            fi
            ui_log_tail
            UI_FAIL_DONE=1
        fi
        info "The build failed. Its output is above and in $LOG."
        info "The launcher in use ($DIR/build) was not changed."
        die "The build failed. The launcher in use was not changed. The output is in $LOG."
    fi
    ui_done build "done in $DUR"
}

# ---- 4. the check

# The first line of a launcher's --version: "STP/TPW Launcher v0.1.0".
version_line() {
    "$1" --version </dev/null 2>&1 | sed -n '1p' | tr -d '\r'
}

verify_next() {
    [ -x "$NEXT/tpw_launcher" ] || die "The build finished but made no tpw_launcher. The launcher in use was not changed."
    first=$(version_line "$NEXT/tpw_launcher")
    case "$first" in
        *" v$VERSION") ;;
        *)
            say "The new launcher says \"$first\", not version $VERSION."
            die "The new launcher did not answer with version $VERSION. The launcher in use was not changed."
            ;;
    esac
    info "$first"
    {
        printf 'version=%s\n' "$VERSION"
        printf 'channel=%s\n' "$CHANNEL"
        printf 'commit=%s\n' "$COMMIT"
        # Linux: the compiler named with CXX (linux_compiler reads it back at the next update)
        [ "$OS" != linux ] || [ -z "${CXX:-}" ] || printf 'cxx=%s\n' "$CXX"
    } >"$NEXT/install-info.txt" || die "Couldn't write $NEXT/install-info.txt."
}

# ---- 5. the switch

# Between the two moves of a switch there is no DIR/build. Ended just there, the one before goes back.
put_back() {
    [ "$SWITCHING" = 1 ] && [ ! -e "$DIR/build" ] && [ -d "$DIR/build-prev" ] && mv "$DIR/build-prev" "$DIR/build"
    SWITCHING=0
}

do_swap() {
    [ -f "$NEXT/install-info.txt" ] || die "There is no finished new build in $NEXT to switch to."
    new_version=$(info_get "$NEXT/install-info.txt" version)
    new_channel=$(info_get "$NEXT/install-info.txt" channel)
    case "$new_channel" in stable | dev) ;; *) die "$NEXT/install-info.txt names no channel. Nothing was switched." ;; esac
    first=$(version_line "$NEXT/tpw_launcher")
    case "$first" in
        *" v$new_version") ;;
        *) die "The new build in $NEXT does not answer with version $new_version. Nothing was switched." ;;
    esac
    if [ -L "$DIR/build" ] || { [ -e "$DIR/build" ] && [ ! -d "$DIR/build" ]; }; then
        die "$DIR/build is not a folder. Nothing was switched."
    fi
    remove_own build-prev
    had_build=0
    if [ -d "$DIR/build" ]; then
        SWITCHING=1
        mv "$DIR/build" "$DIR/build-prev" \
            || die "Couldn't move the old launcher aside. Close it and try again. Nothing was switched."
        had_build=1
    fi
    if ! mv "$NEXT" "$DIR/build"; then
        [ -d "$DIR/build-prev" ] && mv "$DIR/build-prev" "$DIR/build"
        die "Couldn't move the new launcher into place. The old one was put back."
    fi
    SWITCHING=0
    write_channel "$new_channel"
    rm -f -- "$DIR/switch-failed.txt"
    remove_old_apps
    VERSION=$new_version
    if [ "$had_build" = 1 ]; then
        info "Switched to version $VERSION. The one before is kept in $DIR/build-prev."
        ui_done swap "switched to $VERSION; the one before is kept in build-prev"
    else
        info "Installed version $VERSION."
        ui_state swap
        [ "$UI_S" = active ] && ui_done swap "installed version $VERSION"
    fi
}

# The folders a player may have played from before this script: a clone made the README's old way (in the home folder,
# or one of its usual folders, or the folder this runs in or its parent), or an install of this script in another
# folder. Prints each once, never this install or a folder in it.
old_copies() {
    here=$(cd "$DIR" 2>/dev/null && pwd -P) || return 0
    seen=""
    for c in "$HOME/tpw-port" "$HOME/Downloads/tpw-port" "$HOME/Desktop/tpw-port" "$HOME/Documents/tpw-port" \
        "$PWD" "$(dirname "$PWD")"; do
        { [ -e "$c/.git" ] && [ -f "$c/launcher/VERSION.txt" ]; } || [ -e "$c/.tpw-installer" ] || continue
        real=$(cd "$c" 2>/dev/null && pwd -P) || continue
        case "$real" in "$here" | "$here"/*) continue ;; esac
        case "$seen" in *"
$real
"*) continue ;; esac
        seen="$seen
$real
"
        printf '%s\n' "$real"
    done
}

# Tells the player about the folders old_copies finds. Nothing in them is read, changed or deleted.
tell_old_copies() {
    copies=$(old_copies)
    [ -n "$copies" ] || return 0
    say ""
    # not a pipe: the progress view keeps say's lines in a variable, which a pipe's subshell would lose
    while IFS= read -r c; do
        say "An older copy of the launcher is in $c."
    done <<EOF
$copies
EOF
    if [ "$(printf '%s\n' "$copies" | wc -l)" -gt 1 ]; then
        say "If you only used them to play, they are no longer needed: this install replaces them, and you can delete"
        say "those folders. Your games, saves and settings are not in them."
    else
        say "If you only used it to play, it is no longer needed: this install replaces it, and you can delete that"
        say "folder. Your games, saves and settings are not in it."
    fi
    say "They are in $DATA_TEXT, and this install uses them as they are."
}

# Opens the launcher: as the application in Applications when write_app put it there (one Dock tile with the one opened
# from Applications, as the player kept it in the Dock), else the program itself, from DIR. The test hook's
# application folder (TPW_INSTALL_APPS) is never opened through macOS: a test's launcher starts from DIR.
launch() {
    info "Starting $DIR/build/tpw_launcher"
    ui_active start "opening the launcher"
    if [ -n "$APP_DIR" ] && [ -z "${TPW_INSTALL_APPS:-}" ] && open "$APP_DIR/$APP_NAME" >/dev/null 2>&1 </dev/null; then
        ui_done start "the launcher is open"
    elif (cd "$DIR" && nohup "$DIR/build/tpw_launcher" >/dev/null 2>&1 </dev/null &); then
        ui_done start "the launcher is open"
    else
        say "Couldn't start the launcher. Start it yourself: $DIR/build/tpw_launcher"
        ui_warn start "the launcher did not start (see below)"
    fi
}

# ---- the themepark command

CMD_MARK="# tpw-port installer: the themepark command"

# Writes DIR/bin/themepark (again at every install and switch: it is this script's, in DIR). It finds the install from
# its own place, so it holds no path. Fails (and says why) when it cannot.
write_command() {
    cmd="$DIR/bin/themepark"
    if [ -e "$cmd" ] && ! grep -qF "$CMD_MARK" "$cmd" 2>/dev/null; then
        say "$cmd was not made by this installer, so it is left alone."
        return 1
    fi
    if ! { mkdir -p "$DIR/bin" && write_command_file "$cmd.tmp" && chmod 755 "$cmd.tmp" && mv -f "$cmd.tmp" "$cmd"; }; then
        say "Couldn't write $cmd."
        return 1
    fi
}

write_command_file() {
    cat >"$1" <<'EOF'
#!/bin/sh
# tpw-port installer: the themepark command
# The STP/TPW Launcher of this install (the folder above this one), from any folder:
#   themepark             opens the launcher and returns at once
#   themepark update      updates this install to the newest release (themepark update --dev: to main) in this window,
#                         by running the installer that came with it (source/install.sh --update), then opens it
#   themepark uninstall   removes this install and this command (source/install.sh --uninstall); your games, saves
#                         and settings are kept unless --all is added
#   themepark --version   prints the launcher's version in this window (--help: its options)
# Anything else is passed on to the launcher, which is opened detached. The installer (install.sh) writes this file.
dir=$(cd "$(dirname "$0")/.." && pwd) || exit 1
launcher="$dir/build/tpw_launcher"
cd "$dir" || exit 1
if [ "$1" = uninstall ]; then
    shift
    if [ ! -f "$dir/source/install.sh" ]; then
        echo "themepark: there is no installer in $dir/source. This line removes the install:" >&2
        echo "  curl -fsSL https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.sh | sh -s -- --uninstall --dir \"$dir\"" >&2
        exit 1
    fi
    cd / || exit 1
    exec /bin/sh "$dir/source/install.sh" --uninstall --dir "$dir" "$@"
fi
if [ "$1" = update ]; then
    shift
    if [ ! -f "$dir/source/install.sh" ]; then
        echo "themepark: there is no installer in $dir/source. Run the install line from the README again." >&2
        exit 1
    fi
    # the installer replaces build/ and opens the new launcher: one that is running must be quit first (its own
    # Update button updates it while it runs), and so must a game its Play started. The launcher runs from the
    # application bundle it keeps beside itself (build/STP:TPW Launcher.app) and a game from its own bundle there
    # (build/Sim Theme Park.app or build/Theme Park World.app, the same program hard-linked under the game's name), so
    # a process is matched by the bare program's path or by a path under a bundle's Contents/MacOS in build/. The one
    # before the last switch (build-prev/) counts, since the installer deletes that folder, and so does the application
    # in Applications when its program is a link to this launcher.
    running=$(ps -A -ww -o pid= -o command= | while read -r pid command; do
        case "$command" in
            ("$launcher" | "$launcher "* | "$dir/build/STP:TPW Launcher.app/Contents/MacOS/"*) printf '%s ' "$pid" ;;
            ("$dir/build-prev/tpw_launcher"* | "$dir/build-prev/STP:TPW Launcher.app/Contents/MacOS/"*) printf '%s ' "$pid" ;;
            (*"/STP:TPW Launcher.app/Contents/MacOS/STP-TPW-Launcher"*)
                link=$(readlink "${command%%/Contents/MacOS/*}/Contents/MacOS/STP-TPW-Launcher" 2>/dev/null)
                [ "$link" != "$launcher" ] || printf '%s ' "$pid"
                ;;
        esac
    done)
    playing=$(ps -A -ww -o pid= -o command= | while read -r pid command; do
        case "$command" in
            ("$dir/build/STP:TPW Launcher.app/"* | "$dir/build-prev/STP:TPW Launcher.app/"*) ;;
            ("$dir/build/"*".app/Contents/MacOS/"* | "$dir/build-prev/"*".app/Contents/MacOS/"*) printf '%s ' "$pid" ;;
        esac
    done)
    if [ -n "$running" ]; then
        echo "themepark: the launcher is running (process ${running% })." >&2
        echo "Quit it, or press its Update and Relaunch button, then run themepark update again." >&2
        exit 1
    fi
    if [ -n "$playing" ]; then
        echo "themepark: a game started from the launcher is running (process ${playing% })." >&2
        echo "Quit the game, then run themepark update again." >&2
        exit 1
    fi
    exec /bin/sh "$dir/source/install.sh" --update --dir "$dir" "$@"
fi
if [ ! -e "$dir/build" ] && [ -x "$dir/build-prev/tpw_launcher" ]; then
    # an update was cut off (a power cut) between its two moves: the launcher from before it goes back. One that is
    # still switching gets the time to finish first.
    sleep 2
    if [ ! -e "$dir/build" ] && mv "$dir/build-prev" "$dir/build"; then
        echo "themepark: the last update was cut off, so the launcher from before it was put back." >&2
    fi
fi
if [ ! -x "$launcher" ]; then
    echo "themepark: there is no launcher in $dir/build. Run the installer again." >&2
    exit 1
fi
case "$1" in
    --version | --help | -h) exec "$launcher" "$@" ;;
esac
nohup "$launcher" "$@" >/dev/null 2>&1 </dev/null &
EOF
}

# ---- the application (THE APPLICATION above)

APP_NAME="STP:TPW Launcher.app"
APP_MARK="# tpw-port installer: the STP/TPW Launcher application"
APP_DIR=""   # the folder write_app put the application in (empty until it has)

# The folder the application goes in: TPW_INSTALL_APPS (a test), else /Applications when this user may write there (an
# administrator), else the player's own ~/Applications, made when missing. Prints it, or nothing when there is none.
apps_folder() {
    if [ -n "${TPW_INSTALL_APPS:-}" ]; then
        mkdir -p "$TPW_INSTALL_APPS" 2>/dev/null || return 1
        printf '%s\n' "$TPW_INSTALL_APPS"
    elif [ -d /Applications ] && [ -w /Applications ]; then
        printf '%s\n' /Applications
    else
        mkdir -p "$HOME/Applications" 2>/dev/null || return 1
        [ -w "$HOME/Applications" ] || return 1
        printf '%s\n' "$HOME/Applications"
    fi
}

# The application's icon, as the .icns $2, made in the scratch folder $1: the launcher writes its icon as a PNG
# (tpw_launcher --write-icon, app_icon.h), sips scales it to the ten sizes an .icns holds and iconutil packs them.
# Returns 1 when any of that is missing (a stand-in launcher in a test): the application is then made without an icon.
make_app_icon() {
    png="$1/icon.png"
    set="$1/icon.iconset"
    command -v sips >/dev/null 2>&1 && command -v iconutil >/dev/null 2>&1 || return 1
    "$DIR/build/tpw_launcher" --write-icon "$png" >/dev/null 2>&1 </dev/null && [ -s "$png" ] || return 1
    mkdir -p "$set" || return 1
    for size in 16 32 128 256 512; do
        sips -z "$size" "$size" "$png" --out "$set/icon_${size}x${size}.png" >/dev/null 2>&1 </dev/null || return 1
        sips -z "$((size * 2))" "$((size * 2))" "$png" --out "$set/icon_${size}x${size}@2x.png" >/dev/null 2>&1 </dev/null \
            || return 1
    done
    iconutil -c icns "$set" -o "$2" >/dev/null 2>&1 </dev/null && [ -s "$2" ]
}

# Writes the application into apps_folder (again at every install, update and switch, when DIR/build has the launcher).
# Never asks for a password: says what it could not do and returns 1. APP_DIR is the folder it went in.
write_app() {
    APP_DIR=""
    apps=$(apps_folder) || apps=""
    if [ -z "$apps" ]; then
        say "There is no Applications folder this user can write to, so STP/TPW Launcher was not added to one."
        return 1
    fi
    app="$apps/$APP_NAME"
    exe="$app/Contents/MacOS/STP-TPW-Launcher"
    # another program of the same name is never replaced; one of ours (the mark in its Info.plist, or in the shell
    # program 0.1.0 wrote), or a half-written one with no program, is
    if [ -e "$app" ] && ! grep -qF "$APP_MARK" "$app/Contents/Info.plist" 2>/dev/null \
        && ! { [ ! -L "$exe" ] && grep -qF "$APP_MARK" "$exe" 2>/dev/null; } && [ -n "$(ls -A "$app/Contents/MacOS" 2>/dev/null)" ]; then
        say "$app was not made by this installer, so it is left alone."
        return 1
    fi
    if [ -e "$app" ] && [ ! -d "$app" ]; then
        say "$app is not a folder, so it is left alone."
        return 1
    fi
    work=$(mktemp -d "${TMPDIR:-/tmp}/tpw-app.XXXXXX") || work=""
    if [ -z "$work" ]; then
        say "Couldn't make a scratch folder for the application's icon."
        return 1
    fi
    icns="$work/icon.icns"
    icon=0
    make_app_icon "$work" "$icns" && icon=1
    ok=1
    mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" || ok=0
    [ "$ok" = 0 ] || { rm -f "$exe.tmp" && ln -s "$DIR/build/tpw_launcher" "$exe.tmp" && mv -f "$exe.tmp" "$exe"; } || ok=0
    [ "$ok" = 0 ] || { write_app_plist "$app/Contents/Info.plist.tmp" "$icon" && mv -f "$app/Contents/Info.plist.tmp" "$app/Contents/Info.plist"; } || ok=0
    [ "$ok" = 0 ] || { printf 'APPL????' >"$app/Contents/PkgInfo.tmp" && mv -f "$app/Contents/PkgInfo.tmp" "$app/Contents/PkgInfo"; } || ok=0
    if [ "$ok" = 1 ]; then
        if [ "$icon" = 1 ]; then
            mv -f "$icns" "$app/Contents/Resources/icon.icns" || ok=0
        else
            rm -f "$app/Contents/Resources/icon.icns"
        fi
    fi
    case "$work" in */tpw-app.??????) rm -rf "$work" ;; esac
    if [ "$ok" = 0 ]; then
        say "Couldn't write $app."
        return 1
    fi
    touch "$app"   # a changed folder: the Finder and Launchpad read the bundle again
    APP_DIR=$apps
}

# The application's Info.plist: the launcher's own name and identifier (launcher/macos/Info.plist.in), the version
# installed (its numbers: 0.2.0-dev is 0.2.0), the icon when $2 is 1, and APP_MARK in a comment (its program is a link
# to the launcher, which holds no mark).
write_app_plist() {
    numbers=${VERSION%-dev}
    case "$numbers" in [0-9]*.[0-9]*.[0-9]*) ;; *) numbers=0.0.0 ;; esac
    icon_lines=""
    [ "$2" = 1 ] && icon_lines="
	<key>CFBundleIconFile</key>
	<string>icon</string>"
    cat >"$1" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<!-- $APP_MARK
     Its program is a link to the STP/TPW Launcher in the install folder. The installer (install.sh) writes this
     application again at every install and update; themepark uninstall removes it with the install. -->
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key>
	<string>en</string>
	<key>CFBundleExecutable</key>
	<string>STP-TPW-Launcher</string>
	<key>CFBundleIdentifier</key>
	<string>org.tpw-port.launcher</string>
	<key>CFBundleInfoDictionaryVersion</key>
	<string>6.0</string>
	<key>CFBundleName</key>
	<string>STP/TPW Launcher</string>
	<key>CFBundleDisplayName</key>
	<string>STP/TPW Launcher</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleShortVersionString</key>
	<string>$numbers</string>
	<key>CFBundleVersion</key>
	<string>$numbers</string>$icon_lines
	<key>LSApplicationCategoryType</key>
	<string>public.app-category.games</string>
	<key>LSMinimumSystemVersion</key>
	<string>11.0</string>
	<key>NSHighResolutionCapable</key>
	<true/>
</dict>
</plist>
EOF
}

# The step that writes the application: its row and its lines around write_app (on Linux, the menu entry: add_entry).
add_app() {
    if [ "$OS" = linux ]; then
        add_entry
        return 0
    fi
    ui_active application "adding STP/TPW Launcher to Applications"
    if write_app; then
        info "STP/TPW Launcher is in $APP_DIR: open it from Launchpad, Spotlight or the Finder."
        if [ "$APP_DIR" = "$HOME/Applications" ] && [ -z "${TPW_INSTALL_APPS:-}" ]; then
            say "This user may not write in /Applications, so STP/TPW Launcher went into your own Applications folder,"
            say "$APP_DIR. Launchpad and Spotlight find it there too."
        fi
        ui_done application "STP/TPW Launcher, in $(tilde "$APP_DIR")"
    else
        ui_warn application "STP/TPW Launcher was not added (see below)"
    fi
}

# ---- the menu entry (Linux: THE MENU ENTRY above)

ENTRY_NAME=stp-tpw-launcher
ENTRY_MARK="# tpw-port installer: the STP/TPW Launcher menu entry"

# The first four bytes of a PNG's header after its signature and chunk header: its width.
png_width() {
    od -An -tu1 -j16 -N4 "$1" 2>/dev/null | awk 'NF == 4 { print $1 * 16777216 + $2 * 65536 + $3 * 256 + $4 }'
}

# The launcher's icon (tpw_launcher --write-icon: the game's own once a game is imported, the stand-in before), in the
# hicolor theme's folder of its size under the icons folder $1, as $ENTRY_NAME.png. A menu scales an icon by the size
# its folder names, so an icon of another size than its folder's would show too small or too large. Returns 1 when
# there is none (a stand-in launcher in a test).
write_entry_icon() {
    work=$(mktemp -d "${TMPDIR:-/tmp}/tpw-icon.XXXXXX") || return 1
    png="$work/icon.png"
    icon_ok=0
    if "$DIR/build/tpw_launcher" --write-icon "$png" >/dev/null 2>&1 </dev/null && [ -s "$png" ]; then
        size=$(png_width "$png")
        case "$size" in
            '' | *[!0-9]* | 0) ;;
            *)
                dest="$1/hicolor/${size}x${size}/apps"
                if mkdir -p "$dest" && cp "$png" "$dest/$ENTRY_NAME.png.tmp" && mv -f "$dest/$ENTRY_NAME.png.tmp" "$dest/$ENTRY_NAME.png"; then
                    icon_ok=1
                    # this script's own icon of an earlier install in another size's folder (the stand-in is 256 pixels,
                    # the game's 64) goes, or a menu would pick it for the sizes it is nearer
                    for old in "$1"/hicolor/*/apps/"$ENTRY_NAME.png"; do
                        [ "$old" = "$dest/$ENTRY_NAME.png" ] || rm -f "$old"
                    done
                    touch "$1/hicolor"   # a changed folder: the menus read the theme again
                    if [ -f "$1/hicolor/icon-theme.cache" ] && command -v gtk-update-icon-cache >/dev/null 2>&1; then
                        gtk-update-icon-cache -q -t -f "$1/hicolor" >/dev/null 2>&1 </dev/null
                    fi
                fi
                ;;
        esac
    fi
    case "$work" in */tpw-icon.??????) rm -rf "$work" ;; esac
    [ "$icon_ok" = 1 ]
}

# The desktop entry: it starts DIR/build/tpw_launcher in DIR, as the themepark command does. DIR goes in the Exec line
# between double quotes with each % doubled, the desktop entry's own quoting (the installer refuses ", $, ` and \ in
# it); TryExec hides the entry once the launcher is gone; StartupWMClass is the launcher window's own name (SDL names a
# window by its program), so that the dock and the window list show it under this entry. $2: the Icon line, or empty.
write_entry_file() {
    exec_dir=$(printf '%s\n' "$DIR" | sed 's/%/%%/g')
    {
        printf '%s\n' '[Desktop Entry]'
        printf '%s\n' "$ENTRY_MARK"
        printf '%s\n' "# Starts the STP/TPW Launcher installed in $DIR, as the themepark command does. The installer"
        printf '%s\n' "# (install.sh) writes it again at every install and update."
        printf '%s\n' 'Type=Application'
        printf '%s\n' 'Name=STP/TPW Launcher'
        printf '%s\n' 'Comment=Play Sim Theme Park and Theme Park World from your own discs'
        printf 'Exec="%s/build/tpw_launcher"\n' "$exec_dir"
        printf 'TryExec=%s/build/tpw_launcher\n' "$DIR"
        printf 'Path=%s\n' "$DIR"
        [ -z "$2" ] || printf '%s\n' "$2"
        printf '%s\n' 'Categories=Game;'
        printf '%s\n' 'Terminal=false'
        printf '%s\n' 'StartupWMClass=tpw_launcher'
    } >"$1"
}

# Writes the menu entry and its icon (again at every install, update and switch, when DIR/build has the launcher).
# Says what it could not do and returns 1. APP_DIR is the folder the entry went in.
write_entry() {
    APP_DIR=""
    apps=${TPW_INSTALL_APPS:-$(linux_share)/applications}
    if ! mkdir -p "$apps" 2>/dev/null || [ ! -w "$apps" ]; then
        say "$apps cannot be written to, so STP/TPW Launcher was not added to the applications menu."
        return 1
    fi
    entry="$apps/$ENTRY_NAME.desktop"
    if [ -e "$entry" ] && ! grep -qF "$ENTRY_MARK" "$entry" 2>/dev/null; then
        say "$entry was not made by this installer, so it is left alone."
        return 1
    fi
    if [ -e "$entry" ] && [ ! -f "$entry" ]; then
        say "$entry is not a file, so it is left alone."
        return 1
    fi
    icon_line=""
    if write_entry_icon "${apps%/*}/icons"; then
        icon_line="Icon=$ENTRY_NAME"
    elif [ -f "$entry" ]; then
        icon_line=$(grep '^Icon=' "$entry" | sed -n '1p')   # the icon of the last install stays
    fi
    if ! { write_entry_file "$entry.tmp" "$icon_line" && mv -f "$entry.tmp" "$entry"; }; then
        rm -f "$entry.tmp"
        say "Couldn't write $entry."
        return 1
    fi
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "$apps" >/dev/null 2>&1 </dev/null
    fi
    APP_DIR=$apps
}

# The step that writes the menu entry: its row and its lines around write_entry.
add_entry() {
    ui_active application "adding STP/TPW Launcher to the applications menu"
    if write_entry; then
        info "STP/TPW Launcher is in the applications menu ($APP_DIR/$ENTRY_NAME.desktop)."
        ui_done application "STP/TPW Launcher, in the applications menu"
    else
        ui_warn application "STP/TPW Launcher was not added to the menu (see below)"
    fi
}

# Makes sure PROFILE has LINE once, as its only line with CMD_MARK (or the mark $3): added at the end when there is
# none, put in place of the first and the others dropped when they differ (an install in another folder takes the
# command over).
put_line() {
    profile=$1
    line=$2
    mark=${3:-$CMD_MARK}
    if [ -e "$profile" ] && [ ! -f "$profile" ]; then
        say "$profile is not a file, so it was not changed."
        return 1
    fi
    if [ ! -f "$profile" ] || ! grep -qF "$mark" "$profile"; then
        # the line starts a line of its own even when the file does not end with a newline
        if [ -s "$profile" ] && [ -n "$(tail -c 1 "$profile")" ]; then
            printf '\n' >>"$profile" || return 1
        fi
        printf '%s\n' "$line" >>"$profile" || return 1
        info "Added to $profile: $line"
        return 0
    fi
    if [ "$(grep -cF "$mark" "$profile")" = 1 ] && grep -qxF "$line" "$profile"; then
        return 0
    fi
    # Rewritten in place (not replaced by another file), so that a ~/.zprofile that is a link stays one.
    kept=$(TPW_MARK=$mark TPW_LINE=$line awk '
        index($0, ENVIRON["TPW_MARK"]) { if (!done) print ENVIRON["TPW_LINE"]; done = 1; next }
        { print }' "$profile") || return 1
    printf '%s\n' "$kept" >"$profile" || return 1
    info "Changed in $profile: $line"
}

# The PATH line of THE THEMEPARK COMMAND for this DIR. On Linux it adds DIR/bin only when it is not on the PATH already:
# a shell there can read two of the files that hold it (~/.profile and ~/.bashrc, which Ubuntu's ~/.profile reads).
path_line() {
    if [ "$OS" = linux ]; then
        # shellcheck disable=SC2016  # $PATH is for the profile to expand
        printf 'case ":$PATH:" in *":%s/bin:"*) ;; *) export PATH="$PATH:%s/bin" ;; esac  %s\n' "$DIR" "$DIR" "$CMD_MARK"
        return 0
    fi
    # shellcheck disable=SC2016  # $PATH is for the profile to expand
    printf 'export PATH="$PATH:%s/bin"  %s\n' "$DIR" "$CMD_MARK"
}

# The file a bash login shell (a new Terminal window, when bash is the player's shell) reads: the first of these that
# exists, as bash looks for them, or a new ~/.bash_profile.
bash_login_file() {
    for name in .bash_profile .bash_login .profile; do
        if [ -f "$1/$name" ]; then
            printf '%s\n' "$1/$name"
            return 0
        fi
    done
    printf '%s\n' "$1/.bash_profile"
}

# True when a profile has this install's PATH line (an update says how to play from it).
has_path_line() {
    home=${TPW_INSTALL_HOME:-$HOME}
    for profile in "$home/.zprofile" "$(bash_login_file "$home")" "$home/.profile" "$home/.bashrc" "$home/.zshrc"; do
        grep -qxF "$(path_line)" "$profile" 2>/dev/null && return 0
    done
    return 1
}

# Writes the PATH line of THE THEMEPARK COMMAND. Fails (and says why) when it cannot add it.
setup_path() {
    case "$DIR" in
        *[\"\$\`\\]*)
            say "The install folder's name has a character a shell line cannot hold, so themepark was not added."
            return 1
            ;;
    esac
    other=$(command -v themepark 2>/dev/null)
    if [ -n "$other" ] && [ "$other" != "$DIR/bin/themepark" ] && ! grep -qF "$CMD_MARK" "$other" 2>/dev/null \
        && ! grep -qF "$FLATPAK_MARK" "$other" 2>/dev/null; then
        say "There is already a themepark command ($other) that this installer did not make, so it is left alone."
        return 1
    fi
    line=$(path_line)
    home=${TPW_INSTALL_HOME:-$HOME}
    if [ "$OS" = linux ]; then
        setup_path_linux "$line" "$CMD_MARK"
        return $?
    fi
    # zsh (macOS's shell) always. bash's login file when bash is the player's shell, or ~/.bash_profile when it exists
    # anyway. ~/.bashrc is not one: a new Terminal window starts a login shell, which does not read it.
    put_line "$home/.zprofile" "$line" || return 1
    case "${SHELL:-}" in
        */bash) put_line "$(bash_login_file "$home")" "$line" || return 1 ;;
        *) if [ -f "$home/.bash_profile" ]; then put_line "$home/.bash_profile" "$line" || return 1; fi ;;
    esac
}

# Linux (THE THEMEPARK COMMAND): ~/.profile always, for login shells (sh's, and bash's when it has no login file of its
# own) and the desktop session at the next login; then the files of the player's shell: bash's login file when it is
# another (~/.bash_profile or ~/.bash_login) and ~/.bashrc, which is all a new terminal window's bash reads; zsh's
# ~/.zprofile and ~/.zshrc; for another shell, ~/.bash_profile when it exists, as on a Mac.
# The line is $1 and its mark $2 (the Flatpak install's command has a line of its own), in the home folder $home.
setup_path_linux() {
    put_line "$home/.profile" "$1" "$2" || return 1
    case "${SHELL:-}" in
        */bash)
            login=$(bash_login_file "$home")
            [ "$login" = "$home/.profile" ] || put_line "$login" "$1" "$2" || return 1
            put_line "$home/.bashrc" "$1" "$2" || return 1
            ;;
        */zsh)
            put_line "$home/.zprofile" "$1" "$2" || return 1
            put_line "$home/.zshrc" "$1" "$2" || return 1
            ;;
        *) if [ -f "$home/.bash_profile" ]; then put_line "$home/.bash_profile" "$1" "$2" || return 1; fi ;;
    esac
}

# The self-check: does themepark work in a new Terminal window? A login shell of the player's own shell, started the way
# Terminal starts one (its profile read, a bare environment), is asked where themepark is. 20 seconds at most, in case a
# profile waits for something. What it found is kept in NEW_SHELL_FOUND. (On Linux a new terminal window's shell is not
# a login shell, but the files it reads have the same line: setup_path_linux.)
new_shell_finds_command() {
    NEW_SHELL_FOUND=""
    shell=${SHELL:-/bin/zsh}
    [ "$OS" != linux ] || shell=${SHELL:-/bin/sh}
    [ -x "$shell" ] || return 1
    found="$DIR/.themepark-check"
    env -i HOME="${TPW_INSTALL_HOME:-$HOME}" USER="${USER:-}" LOGNAME="${LOGNAME:-}" SHELL="$shell" TERM=dumb \
        PATH=/usr/bin:/bin:/usr/sbin:/sbin "$shell" -l -c 'command -v themepark' </dev/null >"$found" 2>/dev/null &
    check_pid=$!
    waited=0
    while kill -0 "$check_pid" 2>/dev/null; do
        if [ "$waited" -ge 20 ]; then
            kill "$check_pid" 2>/dev/null
            break
        fi
        sleep 1
        waited=$((waited + 1))
    done
    wait "$check_pid" 2>/dev/null
    grep -qxF "$DIR/bin/themepark" "$found" 2>/dev/null
    ok=$?
    NEW_SHELL_FOUND=$(sed -n '1p' "$found" 2>/dev/null)
    rm -f "$found"
    return "$ok"
}

# When the self-check found another install's themepark first (the Flatpak install's, in ~/.local/bin, which comes
# before DIR/bin on the PATH, or a source install in another folder), the player is told which.
other_command() {
    case "$NEW_SHELL_FOUND" in
        "" | "$DIR/bin/themepark") return 0 ;;
    esac
    if grep -qF "$FLATPAK_MARK" "$NEW_SHELL_FOUND" 2>/dev/null; then
        say "It finds the themepark command of the Flatpak install first ($NEW_SHELL_FOUND). To use this install's, delete"
        say "that file (the Flatpak install keeps working: STP/TPW Launcher in the applications menu starts it), or type"
        say "$DIR/bin/themepark."
    else
        say "It finds another themepark command first: $NEW_SHELL_FOUND."
    fi
}

# The one line that puts DIR/bin on the PATH of the player's shell, for a player to run when the self-check failed.
fix_line() {
    quoted=$(printf '%s\n' "$DIR/bin" | sed "s/'/'\\\\''/g")
    if [ "$OS" = linux ]; then
        case "${SHELL:-}" in
            */fish) printf "fish_add_path '%s'\n" "$quoted" ;;
            */bash) printf "echo 'export PATH=\"\$PATH:%s\"' >> ~/.bashrc\n" "$quoted" ;;
            */zsh) printf "echo 'export PATH=\"\$PATH:%s\"' >> \"\${ZDOTDIR:-\$HOME}/.zshrc\"\n" "$quoted" ;;
            *) printf "echo 'export PATH=\"\$PATH:%s\"' >> ~/.profile\n" "$quoted" ;;
        esac
        return 0
    fi
    case "${SHELL:-}" in
        */fish) printf "fish_add_path '%s'\n" "$quoted" ;;
        */bash) printf "echo 'export PATH=\"\$PATH:%s\"' >> %s\n" "$quoted" "$(bash_login_file "$HOME" | sed "s|^$HOME|~|")" ;;
        */zsh) printf "echo 'export PATH=\"\$PATH:%s\"' >> \"\${ZDOTDIR:-\$HOME}/.zprofile\"\n" "$quoted" ;;
        *) printf "echo 'export PATH=\"\$PATH:%s\"' >> ~/.profile\n" "$quoted" ;;
    esac
}

# ---- the test build (TPW_INSTALL_STUB=1, for the installer's CI only)

# Instead of the download and the build: a stand-in launcher that answers --version as the real one does and, run from
# DIR/build (by themepark), adds a line to DIR/stub-launch.txt, so a test can see that themepark started it.
stub_source() {
    info "Test build: nothing is downloaded."
    ui_active "$UI_SRC" "a test build: nothing is downloaded"
    mkdir -p "$DIR" || die "Couldn't make the folder $DIR."
    : >"$DIR/.tpw-installer" || die "Couldn't write in $DIR."
    VERSION=${TPW_INSTALL_STUB_VERSION:-0.0.0-dev}
    COMMIT=stub-$VERSION
    UI_VERSION=$VERSION
}

stub_build() {
    remove_own build-next
    mkdir -p "$NEXT" || die "Couldn't make $NEXT."
    info "Test build: a stand-in launcher."
    ui_active build "a test build: a stand-in launcher"
    cat >"$NEXT/tpw_launcher" <<EOF || die "Couldn't write the stand-in launcher."
#!/bin/sh
if [ "\$1" = --version ]; then printf 'STP/TPW Launcher v$VERSION\nbuild: stub\n'; fi
if [ "\$1" = --write-icon ]; then exit 1; fi   # the icon is the real launcher's: the application gets none
here=\$(cd "\$(dirname "\$0")" && pwd)
if [ "\$(basename "\$here")" = build ]; then
    printf 'STP/TPW Launcher v$VERSION args=%s cwd=%s\n' "\$*" "\$PWD" >>"\$here/../stub-launch.txt"
fi
EOF
    chmod 755 "$NEXT/tpw_launcher"
    ui_done build "a stand-in launcher (test build)"
}

wait_for_exit() {
    waited=0
    while kill -0 "$1" 2>/dev/null; do
        if [ "$waited" -ge 300 ]; then
            die "The launcher is still running after 5 minutes. Nothing was switched."
        fi
        sleep 1
        waited=$((waited + 1))
    done
}

# The processes the switch waits for, one word each. The programs that run from an application bundle in DIR/build: the
# launcher's own (build/STP:TPW Launcher.app) or a game's (build/Sim Theme Park.app, build/Theme Park World.app: the
# launcher's program hard-linked under the game's name, started by the launcher window's Play; launcher/game_app.h), any
# program under a bundle's Contents/MacOS there, whatever its name. Any program in DIR/build-prev, which the switch
# deletes: an old launcher opened there, or a game it started. And the application in Applications, when it is this
# install's: opening it while it runs only brings the running one, the old version, to the front. "launcher:PID" is a
# launcher's window, "game:PID" is a game (--play, or a game's bundle), and one from build-prev has "old:" before it.
app_processes() {
    ps -A -ww -o pid= -o command= | while read -r pid command; do
        kind=game
        case "$command" in
            ("$DIR/build/$APP_NAME/Contents/MacOS/"* | "$DIR/build-prev/$APP_NAME/Contents/MacOS/"* | "$DIR/build-prev/tpw_launcher"*)
                kind=launcher ;;
            ("$DIR/build/"*".app/Contents/MacOS/"* | "$DIR/build-prev/"*) ;;
            (*"/$APP_NAME/Contents/MacOS/STP-TPW-Launcher"*)
                # shellcheck disable=SC2015   # both must hold; nothing runs between them and "continue"
                [ "$OS" = mac ] && [ "$(app_install "${command%%/Contents/MacOS/*}")" = "$DIR" ] || continue
                kind=launcher
                ;;
            (*) continue ;;
        esac
        case "$command" in (*" --play"*) kind=game ;; esac
        case "$command" in ("$DIR/build-prev/"*) kind="old:$kind" ;; esac
        printf '%s:%s ' "$kind" "$pid"
    done
}

# Waits for every process of app_processes to end. A game the launcher's Play started plays on after the launcher that
# asked for the update has quit (moving build/ aside under it would leave the game's "back to the launcher" opening the
# old launcher from build-prev): the same 5 minutes. Another launcher's window does not close by itself, and the player
# is looking at it: 10 seconds, then the reason.
wait_for_apps() {
    waited=0
    launchers=0
    while :; do
        running=$(app_processes)
        case "$running" in
            '') return 0 ;;
            *game:*)
                launchers=0
                if [ "$waited" -ge 300 ]; then
                    die "A game started from the launcher is still running after 5 minutes. Nothing was switched."
                fi
                ;;
            *)
                if [ "$launchers" -ge 10 ]; then
                    die "Another STP/TPW Launcher is open. Close it and try again. Nothing was switched."
                fi
                launchers=$((launchers + 1))
                ;;
        esac
        sleep 1
        waited=$((waited + 1))
    done
}

# ---- the three ways to run: swap, install or update

run_swap() {
    [ -e "$DIR/.tpw-installer" ] || [ -e "$DIR/channel.txt" ] || die "There is no install in $DIR."
    STEP_TOTAL=2   # the switch and the application
    [ -z "$WAIT_PID" ] || STEP_TOTAL=$((STEP_TOTAL + 1))
    [ "$LAUNCH" = 0 ] || STEP_TOTAL=$((STEP_TOTAL + 1))
    UI_FOOTER="Your games, saves and settings are not touched by an update."
    if [ -n "$WAIT_PID" ]; then
        step "Waiting for the launcher to close"
        ui_active launcher "waiting for the launcher to close"
        wait_for_exit "$WAIT_PID"
        [ "$LAUNCH" = 0 ] || REOPEN=1
        # and for a game its Play started (its own application in build/), when there is something to switch: with nothing
        # waiting no folder moves, and the launcher in use may be open beside the old one that asked
        [ ! -f "$NEXT/install-info.txt" ] || wait_for_apps
        ui_done launcher "closed"
    fi
    step "Switching to the new version"
    ui_active swap "switching to the new version"
    if [ -f "$NEXT/install-info.txt" ]; then
        do_swap
        write_command || :
    else
        say "No new version is waiting in $NEXT, so there is nothing to switch."
        [ -x "$DIR/build/tpw_launcher" ] || die "There is no launcher in $DIR/build."
        VERSION=$(info_get "$DIR/build/install-info.txt" version)
        remove_old_apps
        ui_done swap "nothing was waiting in build-next"
    fi
    REOPEN=0
    step "$APPS_STEP"
    add_app
    if [ "$LAUNCH" = 1 ]; then
        step "Starting the launcher"
        launch
    fi
    fmt_dur $(($(date +%s) - UI_START))
    UI_CLOSING="Done in $DUR. The launcher is version ${VERSION:-unknown}."
    finish_ok "${VERSION:-unknown}"
}

run_install() {
    if [ "$UPDATE" = 1 ]; then
        { [ -e "$DIR/channel.txt" ] && [ -d "$SRC/.git" ]; } || die "There is no install in $DIR to update."
    fi
    # Only --dev on this very run gives main; --update included, channel.txt only records what is installed (ONE LINE
    # FOR EVERYONE).
    [ -n "$CHANNEL" ] || CHANNEL=stable
    # The progress view's rows. An install in place gets an "installed" row (and a swap row later) instead of the
    # tools row, as the design note draws them.
    had_build=0
    old_version=""
    if [ -x "$DIR/build/tpw_launcher" ]; then
        had_build=1
        old_version=$(info_get "$DIR/build/install-info.txt" version)
    fi
    if [ "$had_build" = 1 ]; then
        UI_FOOTER="Your games, saves and settings are not touched by an update."
        ui_active installed "version ${old_version:-unknown} found"
    else
        UI_FOOTER="All of this stays inside $(tilde "$DIR")."
        ui_active tools "$TOOLS_LOOKING"
        ui_pending "$UI_SRC" ""
        ui_pending build ""
        [ "$UPDATE" = 1 ] || ui_pending command "themepark"
        [ "$STAGE" = 1 ] || ui_pending application "STP/TPW Launcher"
        [ "$STAGE" = 1 ] || [ "$LAUNCH" = 0 ] || ui_pending start ""
    fi
    # A dev install run without --dev: the row says so at once; the plain line comes once a release is known
    # (pick_target: with none, the install stays on main, and "it now follows the newest release" would be wrong).
    switching=0
    if [ "$CHANNEL" = stable ] && [ "$(read_channel)" = dev ]; then
        switching=1
        ui_warn installed "this install follows main (${old_version:-unknown}). Without --dev the line switches it to the newest release. Add --dev to stay on main."
    fi

    # check, download, build, verify; then switch and start unless --stage
    STEP_TOTAL=4
    [ "$STAGE" = 1 ] || STEP_TOTAL=$((STEP_TOTAL + 2))   # the switch and the application
    [ "$STAGE" = 1 ] || [ "$LAUNCH" = 0 ] || STEP_TOTAL=$((STEP_TOTAL + 1))

    step "Checking this computer"
    check_computer
    [ "$had_build" = 1 ] || ui_done tools "$TOOLS_FOUND"

    step "Downloading the source and the build's tools"
    ui_active "$UI_SRC" "looking for the newest version"
    if [ -n "${TPW_INSTALL_STUB:-}" ]; then
        stub_source
    else
        pick_target
        mkdir -p "$DIR" || die "Couldn't make the folder $DIR."
        : >"$DIR/.tpw-installer" || die "Couldn't write in $DIR."
        if [ "$UI" = tty ]; then   # the log holds the downloads' output too in the progress view
            : >"$LOG"
            LOG_STARTED=1
        fi
        get_source
    fi
    [ "$switching" = 0 ] || info "This install followed main (--dev); it now follows the newest release. Add --dev to stay on main."

    built=$(info_get "$DIR/build/install-info.txt" commit)
    staged=$(info_get "$NEXT/install-info.txt" commit)
    staged_channel=$(info_get "$NEXT/install-info.txt" channel)
    current=0
    if [ -x "$DIR/build/tpw_launcher" ] && [ "$built" = "$COMMIT" ]; then
        current=1
    fi
    ready=0
    if [ "$current" = 0 ] && [ "$staged" = "$COMMIT" ] && [ "$staged_channel" = "$CHANNEL" ] \
        && [ -x "$NEXT/tpw_launcher" ]; then
        ready=1
    fi

    # The progress view, now that the version is known: an install in place is current (two rows and done), or gets
    # the rows of an update; a fresh install's source row is done.
    if [ "$UI" = tty ]; then
        if [ "$CHANNEL" = dev ]; then
            got="tpw-port main downloaded ($VERSION, $(printf '%.10s' "$COMMIT"))"
            newest="main is at $VERSION, which is installed"
        else
            got="tpw-port $VERSION downloaded"
            newest="$VERSION is the newest release"
        fi
        UI_GOT=$got
        ui_state installed
        if [ "$had_build" = 1 ] && [ "$current" = 1 ]; then
            UI_FOOTER=""   # nothing happens to the install, so nothing to promise about it
            [ "$UI_S" = warn ] || ui_done installed "$(tilde "$DIR"), version ${old_version:-$VERSION}"
            ui_rename "$UI_SRC" newest
            ui_done newest "$newest"
        elif [ "$had_build" = 1 ]; then
            [ "$UI_S" = warn ] || ui_done installed "version ${old_version:-unknown} found, updating to $VERSION"
            ui_done "$UI_SRC" "$got"
            ui_pending build ""
            ui_pending swap "the new launcher replaces the old one when the build is done"
            [ "$UPDATE" = 1 ] || ui_pending command "themepark"
            [ "$STAGE" = 1 ] || ui_pending application "STP/TPW Launcher"
            [ "$STAGE" = 1 ] || [ "$LAUNCH" = 0 ] || ui_pending start ""
        else
            ui_done "$UI_SRC" "$got"
        fi
    fi

    if [ "$current" = 1 ]; then
        info "Already up to date: version $VERSION."
        # A build staged earlier is of another commit now: drop it, so that a later --swap-and-launch cannot switch to it.
        remove_own build-next
        step "Building the launcher"
        info "Nothing to build."
        step "Checking the new launcher"
        info "Nothing to check."
        if [ "$(read_channel)" != "$CHANNEL" ]; then
            write_channel "$CHANNEL"
            sed "s/^channel=.*/channel=$CHANNEL/" "$DIR/build/install-info.txt" >"$DIR/build/install-info.tmp" \
                && mv -f "$DIR/build/install-info.tmp" "$DIR/build/install-info.txt"
        fi
    elif [ "$ready" = 1 ]; then
        info "This version was built earlier and is waiting in $NEXT."
        step "Building the launcher"
        info "Nothing to build."
        ui_done build "built earlier, waiting in build-next"
        step "Checking the new launcher"
        verify_next
    elif [ -n "${TPW_INSTALL_STUB:-}" ]; then
        step "Building the launcher (a few minutes)"
        stub_build
        step "Checking the new launcher"
        verify_next
    else
        prepare_next
        step "Building the launcher (a few minutes)"
        build_next
        step "Checking the new launcher"
        verify_next
    fi

    if [ "$STAGE" = 1 ]; then
        if [ "$current" = 0 ]; then
            info "The new version is ready in $NEXT. Nothing was switched."
            UI_CLOSING="The new version is ready in $NEXT. Nothing was switched."
        else
            UI_CLOSING="Nothing to do: version $VERSION is installed."
        fi
        finish_ok "$VERSION"
    fi
    step "Switching to the new version"
    if [ "$current" = 0 ]; then
        [ "$had_build" = 0 ] || ui_active swap "switching to the new version"
        do_swap
    else
        info "Nothing to switch."
        remove_old_apps
    fi
    # THE THEMEPARK COMMAND: the file at every switch, the PATH line only on an install
    play="Start it with: $DIR/build/tpw_launcher"
    every_window="From now on, type themepark in any new $WINDOW to play. It works from any folder."
    command_row="themepark is not set up (see below)"
    [ "$UPDATE" = 1 ] || [ "$current" = 1 ] || ui_active command "adding the themepark command"
    if write_command; then
        play="To play later, run: $DIR/bin/themepark"
        command_row="themepark, from $DIR/bin (see below)"
        if [ "$UPDATE" = 1 ]; then
            has_path_line && play=$every_window
        elif setup_path; then
            if new_shell_finds_command; then
                play=$every_window
                command_row="themepark, in any new $WINDOW"
            else
                # not a failure of the install: the launcher is in place, only the shortcut needs this
                say "A new $WINDOW does not find themepark yet (your shell is ${SHELL:-unknown})."
                other_command
                say "To fix it, run this line once, then open a new $WINDOW:"
                say "  $(fix_line)"
                command_row="themepark, once the line below is run"
            fi
        fi
    fi
    if [ "$UPDATE" = 1 ] || [ "$current" = 1 ]; then
        :
    elif [ "$command_row" = "themepark, in any new $WINDOW" ]; then
        ui_done command "$command_row"
    else
        ui_warn command "$command_row"
    fi
    # THE APPLICATION (on Linux THE MENU ENTRY): written again at every install, update and switch
    step "$APPS_STEP"
    add_app
    if [ "$LAUNCH" = 1 ]; then
        step "Starting the launcher"
        launch
    fi
    info "$play"
    [ "$UPDATE" = 1 ] || tell_old_copies
    closing=$play
    [ "$play" != "$every_window" ] || closing="Type themepark in a new $WINDOW to play."
    if [ -n "$APP_DIR" ] && [ "$play" = "$every_window" ]; then
        closing="Open STP/TPW Launcher from $APPS_IN, or type themepark in a new $WINDOW, to play."
    elif [ -n "$APP_DIR" ]; then
        closing="Open STP/TPW Launcher from $APPS_IN to play. $play"
    fi
    if [ "$current" = 1 ]; then
        UI_CLOSING="Nothing to do. $closing"
    else
        fmt_dur $(($(date +%s) - UI_START))
        UI_CLOSING="Done in $DUR. $closing"
    fi
    finish_ok "$VERSION"
}

# ---- uninstall (--uninstall, themepark uninstall: UNINSTALLING above)

# A test's answers (TPW_INSTALL_ANSWERS: "y|n|", each answer ends with |), used up one by one.
ANSWERS=${TPW_INSTALL_ANSWERS-}
YES=0
ALL=0

# Asks the question $1 (a [y/N] one) on the terminal; true on a yes. --yes answers yes without asking. A test's answers
# (TPW_INSTALL_ANSWERS, even an empty one) stand in for the terminal. When they run out, or there is no terminal (a
# pipe's output with no terminal behind it, a CI), nothing can answer: that is a no, and NO_ANSWER is 1.
ask() {
    if [ "$YES" = 1 ]; then
        printf '%s yes (--yes)\n' "$1"
        return 0
    fi
    if [ -n "${TPW_INSTALL_ANSWERS+set}" ]; then
        case "$ANSWERS" in
            *"|"*)
                reply=${ANSWERS%%|*}
                ANSWERS=${ANSWERS#*|}
                printf '%s %s\n' "$1" "$reply"
                ;;
            *)
                NO_ANSWER=1
                return 1
                ;;
        esac
    elif { : </dev/tty; } 2>/dev/null; then
        printf '%s ' "$1"
        read -r reply </dev/tty || reply=""
    else
        NO_ANSWER=1
        return 1
    fi
    case "$reply" in y | Y | yes | Yes | YES) return 0 ;; esac
    return 1
}

# The questions, all asked before anything is removed: $1 the install's, $2 the data folder's (only with --all). Stops
# the run unless every answer is yes; REMOVE_DATA is 1 when the data folder goes too.
ask_both() {
    NO_ANSWER=0
    REMOVE_DATA=0
    if ask "$1" && { [ "$ALL" = 0 ] || ask "$2"; }; then
        REMOVE_DATA=$ALL
        return 0
    fi
    [ "$NO_ANSWER" = 0 ] || die "Nothing was removed: there is no terminal to answer the question. Add --yes to remove it without asking."
    [ "$ALL" = 0 ] || say "Without --all the install is removed and your games, saves and settings are kept."
    die "Nothing was removed."
}

# Takes the line $1 (as put_line wrote it) out of the profile $2, and nothing else. The profile is rewritten in place,
# as put_line does, so that one that is a link stays one, and only when it has the line.
drop_line() {
    [ -f "$2" ] && grep -qxF "$1" "$2" 2>/dev/null || return 0
    if ! kept=$(TPW_LINE=$1 awk '$0 != ENVIRON["TPW_LINE"] { print }' "$2"); then
        say "Couldn't read $2, so its line for the themepark command is still in it."
        return 1
    fi
    if [ -n "$kept" ]; then
        printf '%s\n' "$kept" >"$2"
    else
        : >"$2"
    fi || { say "Couldn't change $2, so its line for the themepark command is still in it."; return 1; }
    info "Removed from $2: $1"
}

# Every profile a line of THE THEMEPARK COMMAND can be in, a Mac's and Linux's, one per line.
profiles() {
    home=${TPW_INSTALL_HOME:-$HOME}
    for name in .zprofile .zshrc .profile .bash_profile .bash_login .bashrc; do
        printf '%s\n' "$home/$name"
    done
}

# The folders the application can be in (apps_folder's choices), one per line.
app_folders() {
    if [ -n "${TPW_INSTALL_APPS:-}" ]; then
        printf '%s\n' "$TPW_INSTALL_APPS"
    else
        printf '%s\n' /Applications "$HOME/Applications"
    fi
}

# The install folder the application $1 starts, when it is this script's: the folder of the launcher its program links
# to (DIR/build/tpw_launcher, with APP_MARK in its Info.plist), or the dir='DIR' line of 0.1.0's program, which has the
# mark. Nothing otherwise.
app_install() {
    exe="$1/Contents/MacOS/STP-TPW-Launcher"
    { [ -d "$1" ] && [ ! -L "$1" ]; } || return 0
    if [ -L "$exe" ]; then
        grep -qF "$APP_MARK" "$1/Contents/Info.plist" 2>/dev/null || return 0
        target=$(readlink "$exe")
        case "$target" in /?*/build/tpw_launcher) printf '%s\n' "${target%/build/tpw_launcher}" ;; esac
    elif [ -f "$exe" ] && grep -qF "$APP_MARK" "$exe" 2>/dev/null; then
        sed -n "s/^dir='\\(.*\\)'\$/\\1/p" "$exe" | sed -n '1p' | sed "s/'\\\\''/'/g"
    fi
}

# The install folder of the menu entry (its Path= line), when the entry is this script's. Nothing otherwise.
entry_install() {
    entry="${TPW_INSTALL_APPS:-$(linux_share)/applications}/$ENTRY_NAME.desktop"
    { [ -f "$entry" ] && [ ! -L "$entry" ] && grep -qF "$ENTRY_MARK" "$entry" 2>/dev/null; } || return 0
    sed -n 's/^Path=//p' "$entry" | sed -n '1p'
}

# The install to remove when --dir is not given: the default folder when it is an install, else the one the
# application (a Mac) or the menu entry (Linux) starts. Nothing when there is none.
find_install() {
    if [ -e "$DEFAULT_DIR/.tpw-installer" ] || [ -e "$DEFAULT_DIR/channel.txt" ]; then
        printf '%s\n' "$DEFAULT_DIR"
    elif [ "$OS" = linux ]; then
        entry_install
    else
        app_folders | while IFS= read -r folder; do
            found=$(app_install "$folder/$APP_NAME")
            if [ -n "$found" ]; then
                printf '%s\n' "$found"
                break
            fi
        done
    fi
}

# The processes of the install in DIR: its launcher and the games its Play started (a program in build/, build-next/
# or build-prev/, the bare one or in a bundle there), and the application in Applications when it is this install's.
install_processes() {
    ps -A -ww -o pid= -o command= | while read -r pid command; do
        case "$command" in
            ("$DIR/build/"* | "$DIR/build-next/"* | "$DIR/build-prev/"*) printf '%s ' "$pid" ;;
            (*"/$APP_NAME/Contents/MacOS/"*)
                if [ "$OS" = mac ] && [ "$(app_install "${command%%/Contents/MacOS/*}")" = "$DIR" ]; then
                    printf '%s ' "$pid"
                fi
                ;;
        esac
    done
}

# What this script puts in DIR (the list at the top of this file, the scratch files of a run and the stand-in
# launcher's record in a test), and nothing else: anything not on the list is kept, and DIR with it.
OWN_ENTRIES="source build build-next build-prev bin channel.txt channel.txt.tmp last-build.log .last-build-status switch-failed.txt .themepark-check stub-launch.txt .tpw-installer"

# Removes DIR/$1, one of OWN_ENTRIES, as itself: a link is unlinked and never followed, and a folder is deleted with
# what it holds (rm -r does not follow the links inside it either).
remove_entry() {
    case " $OWN_ENTRIES " in *" $1 "*) ;; *) die "Internal error: this script never deletes \"$1\"." ;; esac
    target="${DIR:?}/$1"
    if [ -d "$target" ] && [ ! -L "$target" ]; then
        rm -rf -- "$target"
    elif [ -e "$target" ] || [ -L "$target" ]; then
        rm -f -- "$target"
    fi
    if [ -e "$target" ] || [ -L "$target" ]; then
        say "Couldn't remove $target."
        return 1
    fi
}

# The menu entry and its icons (Linux), when the entry starts this install.
remove_entry_file() {
    apps=${TPW_INSTALL_APPS:-$(linux_share)/applications}
    if [ "$(entry_install)" != "$DIR" ]; then
        info "There is no menu entry of this install."
        return 0
    fi
    rm -f -- "${apps:?}/$ENTRY_NAME.desktop" && info "Removed $apps/$ENTRY_NAME.desktop"
    icons="${apps%/*}/icons"
    for icon in "$icons"/hicolor/*/apps/"$ENTRY_NAME.png"; do
        [ -f "$icon" ] || continue
        rm -f -- "$icon" && info "Removed $icon"
    done
    if [ -d "$icons/hicolor" ]; then
        touch "$icons/hicolor"   # a changed folder: the menus read the theme again
        if [ -f "$icons/hicolor/icon-theme.cache" ] && command -v gtk-update-icon-cache >/dev/null 2>&1; then
            gtk-update-icon-cache -q -t -f "$icons/hicolor" >/dev/null 2>&1 </dev/null
        fi
    fi
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "$apps" >/dev/null 2>&1 </dev/null
    fi
}

# The application (a Mac), in each folder it can be in, when it starts this install.
remove_app() {
    gone=0
    while IFS= read -r folder; do
        app="$folder/$APP_NAME"
        [ "$(app_install "$app")" = "$DIR" ] || continue
        if rm -rf -- "${app:?}"; then
            info "Removed $app"
            gone=1
        else
            say "Couldn't remove $app."
        fi
    done <<EOF
$(app_folders)
EOF
    [ "$gone" = 1 ] || info "There is no STP/TPW Launcher of this install in Applications."
}

# --uninstall: removes the install in DIR (without --dir, the one find_install finds) and what this script made for it
# outside DIR: the application or the menu entry with its icons, and the PATH lines. The launcher's data folder is kept
# unless --all.
run_uninstall() {
    [ -z "$NOT_UNINSTALL" ] || die "$NOT_UNINSTALL does not go with --uninstall."
    if [ "$OS" = linux ]; then
        DATA="$(linux_share)/STP-TPW Launcher"
    else
        DATA="$HOME/Library/Application Support/STP-TPW Launcher"
    fi
    if [ -z "$DIR" ]; then
        DIR=$(find_install)
        if [ -z "$DIR" ]; then
            if [ "$OS" = linux ] && grep -qF "$FLATPAK_MARK" "${TPW_INSTALL_HOME:-$HOME}/.local/bin/themepark" 2>/dev/null; then
                say "The Flatpak install is removed by themepark uninstall, or by this script with --flatpak --uninstall."
            fi
            die "There is no install in $DEFAULT_DIR (--dir names another folder)."
        fi
    fi
    full_dir
    unsafe_path "$DIR" && die "Not removing \"$(printf '%s' "$DIR" | tr '\n' ' ')\": it is not an install folder."
    [ ! -L "$DIR" ] || die "$DIR is a link, not an install folder, so nothing was removed."
    [ -d "$DIR" ] || die "There is no install in $DIR."
    real=$(cd "$DIR" && pwd -P) || die "Couldn't open $DIR."
    unsafe_path "$real" && die "Not removing \"$DIR\": it is not an install folder."
    { [ -e "$DIR/.tpw-installer" ] || [ -e "$DIR/channel.txt" ]; } \
        || die "$DIR is not an install made by this script, so nothing was removed."
    # never the data folder, a folder in it or a folder that holds it
    data_real=$DATA
    if [ -d "$DATA" ]; then data_real=$(cd "$DATA" && pwd -P) || data_real=$DATA; fi
    for d in "$DIR" "$real"; do
        for e in "$DATA" "$data_real"; do
            case "$d/" in "$e/"*) die "$DIR is the launcher's data folder or in it, so nothing was removed." ;; esac
            case "$e/" in "$d/"*) die "$DIR holds the launcher's data folder, so nothing was removed." ;; esac
        done
    done
    running=$(install_processes)
    [ -z "$running" ] || die "The launcher or a game of this install is running (process ${running% }). Quit it, then run this again."

    ask_both "Remove STP-TPW Launcher from $DIR? [y/N]" \
        "Also delete your games, saves and settings in $DATA? This cannot be undone. [y/N]"
    cd / || die "Couldn't leave $DIR."   # themepark uninstall runs in DIR
    STEP_TOTAL=3
    [ "$REMOVE_DATA" = 0 ] || STEP_TOTAL=4

    if [ "$OS" = linux ]; then
        step "Removing STP/TPW Launcher from the applications menu"
        remove_entry_file
    else
        step "Removing STP/TPW Launcher from Applications"
        remove_app
    fi

    step "Removing the themepark command"
    # this DIR's line, a Mac's and Linux's (each profile has at most one line with CMD_MARK: put_line)
    # shellcheck disable=SC2016  # $PATH is for the profile to expand
    mac_line=$(printf 'export PATH="$PATH:%s/bin"  %s' "$DIR" "$CMD_MARK")
    # shellcheck disable=SC2016  # $PATH is for the profile to expand
    linux_line=$(printf 'case ":$PATH:" in *":%s/bin:"*) ;; *) export PATH="$PATH:%s/bin" ;; esac  %s' "$DIR" "$DIR" "$CMD_MARK")
    while IFS= read -r profile; do
        drop_line "$mac_line" "$profile"
        drop_line "$linux_line" "$profile"
    done <<EOF
$(profiles)
EOF

    step "Removing the install folder"
    failed=0
    for name in $OWN_ENTRIES; do
        remove_entry "$name" || failed=1
    done
    if rmdir -- "$DIR" 2>/dev/null; then
        info "Removed $DIR"
    elif [ -d "$DIR" ]; then
        say "These were not made by this installer, so they were kept, and $DIR with them:"
        for left in "$DIR"/* "$DIR"/.[!.]* "$DIR"/..?*; do
            if [ -e "$left" ] || [ -L "$left" ]; then say "  $left"; fi
        done
    fi
    [ "$failed" = 0 ] || die "Some of $DIR could not be removed (above). Close anything using it and run this again."

    if [ "$REMOVE_DATA" = 1 ]; then
        step "Deleting your games, saves and settings"
        if [ -L "$DATA" ]; then
            rm -f -- "${DATA:?}" || die "Couldn't remove the link $DATA."
            say "Removed the link $DATA (the folder it points to is kept)."
        elif [ -d "$DATA" ]; then
            rm -rf -- "${DATA:?}" || die "Couldn't delete $DATA."
            say "Deleted $DATA."
        else
            say "There was no data folder ($DATA)."
        fi
        say "STP/TPW Launcher is removed, with your games, saves and settings."
    else
        say "STP/TPW Launcher is removed. Your games, saves and settings are kept in $DATA,"
        say "where a new install finds them. To remove them too, delete that folder, or run this again with --all."
    fi
    say "New ${WINDOW}s have no themepark command (this one may still know it until it is closed)."
    finish_ok uninstalled
}

# ---- Linux: the Flatpak install (--flatpak)
#
# The other way to install on Linux: the release's Flatpak (flatpak/, devtools/flatpak.sh), the one file
# STP-TPW-Launcher-<version>-linux-<arch>.flatpak of each release. This asks GitHub for the newest release, downloads
# that file, checks it against the release's SHA256SUMS.txt and `flatpak install --user`s it; an update is the same
# install of the newer file, and nothing is compiled or kept, so there is no DIR: --dir, --dev, --stage and
# --swap-and-launch are refused (the Flatpak follows the releases; a build of main is a bundle among the Actions page's
# artifacts). Its themepark command goes in ~/.local/bin, a few lines of shell that `flatpak run` the launcher, and
# `themepark update` there fetches this script from the newest release and runs it with --flatpak; that folder is put on
# the PATH with a line of its own (FLATPAK_MARK), so that it and an install built from source never take each other's
# line. The launcher in the sandbox cannot run this script, so its Update button says to type themepark update, when it
# finds the FLATPAK_MARK line in that command (launcher/ui/updater.cpp, FindFlatpak: change both together). The game's
# files, saves and settings are the launcher's own, in the application's data folder
# (~/.var/app/io.github.ThemeParkWorldDecomp.Launcher/data/STP-TPW Launcher); nothing here touches them, but for
# --uninstall --all. `themepark uninstall` there fetches this script too and runs it with --flatpak --uninstall, which
# asks as UNINSTALLING does, then runs flatpak uninstall --user (--delete-data with --all) and removes its themepark
# command and PATH line (flatpak_uninstall). The output is
# plain mode's lines (STEP n/N, RESULT ok VERSION, RESULT fail REASON), the same contract as above.
#
# Test hooks (the maintainers' tests): TPW_INSTALL_BUNDLE=FILE installs that bundle in place of the download,
# TPW_INSTALL_RELEASE=URL asks that address in place of GitHub's releases/latest API, TPW_INSTALL_HOME the home folder
# that holds .local/bin and the profiles, TPW_INSTALL_FLATPAK=COMMAND stands in for flatpak.

FLATPAK_APP=io.github.ThemeParkWorldDecomp.Launcher
FLATPAK_MARK="# tpw-port installer: the Flatpak's themepark command"

flatpak_cmd() {
    "${TPW_INSTALL_FLATPAK:-flatpak}" "$@"
}

# The repository's owner/name (TPW_INSTALL_REPO stands in for tests, as for the source install).
flatpak_slug() {
    slug=${REPO#https://github.com/}
    slug=${slug%.git}
    printf '%s\n' "${slug%/}"
}

# One field of a release's JSON, a line per value (GitHub writes each field on a line of its own).
flatpak_json_field() {
    sed -n "s/.*\"$1\":[[:space:]]*\"\\([^\"]*\\)\".*/\\1/p"
}

# The newest release's bundle for this machine: "OK VERSION NAME URL SUMS-URL" on one line, or "ERR why" (it runs in a
# subshell, so the answer is the only way out).
flatpak_find_release() {
    api=${TPW_INSTALL_RELEASE:-https://api.github.com/repos/$(flatpak_slug)/releases/latest}
    answer=$(mktemp) || { echo "ERR A temporary file could not be made."; return 0; }
    if ! code=$(curl -fsSL -H 'Accept: application/vnd.github+json' -o "$answer" -w '%{http_code}' "$api" 2>/dev/null); then
        rm -f "$answer"
        case "$code" in
            404) echo "ERR There is no release yet ($api answered 404)." ;;
            000 | "") echo "ERR GitHub did not answer at $api (no internet connection?)." ;;
            *) echo "ERR GitHub answered $code at $api." ;;
        esac
        return 0
    fi
    json=$(cat "$answer")
    rm -f "$answer"
    tag=$(printf '%s\n' "$json" | flatpak_json_field tag_name | head -n 1)
    [ -n "$tag" ] || { echo "ERR The answer from $api names no release."; return 0; }
    version=${tag#v}
    arch=$(flatpak_cmd --default-arch 2>/dev/null || uname -m)
    name="STP-TPW-Launcher-$version-linux-$arch.flatpak"
    urls=$(printf '%s\n' "$json" | flatpak_json_field browser_download_url)
    url=$(printf '%s\n' "$urls" | grep -F "/$name" | head -n 1)
    [ -n "$url" ] || { echo "ERR The release $tag has no Linux bundle for $arch ($name)."; return 0; }
    sums=$(printf '%s\n' "$urls" | grep -F "/SHA256SUMS.txt" | head -n 1)
    printf 'OK %s %s %s %s\n' "$version" "$name" "$url" "$sums"
}

# The installed launcher's version, from the launcher itself ("" when it is not installed).
flatpak_installed_version() {
    flatpak_cmd info --user "$FLATPAK_APP" >/dev/null 2>&1 || return 0
    flatpak_cmd run "$FLATPAK_APP" --version 2>/dev/null | sed -n '1s/.* v//p'
}

# Writes ~/.local/bin/themepark (again at every install: it is this script's). A themepark command this script did not
# make is never shadowed.
flatpak_write_cmd() {
    home=${TPW_INSTALL_HOME:-$HOME}
    bin="$home/.local/bin"
    cmd="$bin/themepark"
    other=$(command -v themepark 2>/dev/null)
    if [ -n "$other" ] && [ "$other" != "$cmd" ] && ! grep -qF "$CMD_MARK" "$other" 2>/dev/null \
        && ! grep -qF "$FLATPAK_MARK" "$other" 2>/dev/null; then
        say "There is already a themepark command ($other) that this installer did not make, so it is left alone."
        return 1
    fi
    if [ -e "$cmd" ] && ! grep -qF "$FLATPAK_MARK" "$cmd" 2>/dev/null; then
        say "$cmd was not made by this installer, so it is left alone."
        return 1
    fi
    mkdir -p "$bin" || return 1
    installer="https://github.com/$(flatpak_slug)/releases/latest/download/install.sh"
    cat >"$cmd.new" <<EOF
#!/bin/sh
$FLATPAK_MARK
#   themepark             opens the launcher and returns at once
#   themepark update      updates to the newest release: the installer is fetched from it and run in this window
#   themepark uninstall   removes the Flatpak and this command, with the same installer (--all: your games and saves too)
#   themepark --version   prints the launcher's version in this window (--help: its options)
# Anything else goes to the launcher, which then runs in this window until it quits.
app=$FLATPAK_APP
case "\${1:-}" in
    update)
        shift
        curl -fsSL "$installer" | sh -s -- --flatpak --update "\$@"
        ;;
    uninstall)
        shift
        curl -fsSL "$installer" | sh -s -- --flatpak --uninstall "\$@"
        ;;
    "")
        if command -v setsid >/dev/null 2>&1; then
            setsid -f flatpak run "\$app" >/dev/null 2>&1
        else
            flatpak run "\$app" >/dev/null 2>&1 &
        fi
        ;;
    *) exec flatpak run "\$app" "\$@" ;;
esac
EOF
    # shellcheck disable=SC2015  # either failing is the failure
    chmod +x "$cmd.new" && mv -f "$cmd.new" "$cmd" || return 1
    info "Written: $cmd"
}

# The PATH line for ~/.local/bin (in front: a distribution that has it on the PATH puts it there too).
flatpak_path_line() {
    # shellcheck disable=SC2016  # $HOME and $PATH are for the profile to expand
    printf 'case ":$PATH:" in *":$HOME/.local/bin:"*) ;; *) export PATH="$HOME/.local/bin:$PATH" ;; esac  %s\n' "$FLATPAK_MARK"
}

flatpak_main() {
    UI=plain
    REPO=${TPW_INSTALL_REPO:-https://github.com/ThemeParkWorldDecomp/tpw-port.git}
    UPDATE=0
    LAUNCH=1
    UNINSTALL=0
    NOT_UNINSTALL=""
    while [ $# -gt 0 ]; do
        case "$1" in
            --flatpak | --plain) ;;
            --stable) NOT_UNINSTALL=$1 ;;
            --update) UPDATE=1 NOT_UNINSTALL=$1 ;;
            --no-launch) LAUNCH=0 NOT_UNINSTALL=$1 ;;
            --uninstall) UNINSTALL=1 ;;
            --all) ALL=1 ;;
            --yes) YES=1 ;;
            --dev) die "The Flatpak follows the releases only (a build of main is a bundle among the Actions page's artifacts)." ;;
            --dir | --dir=* | --stage | --swap-and-launch | --wait-pid | --wait-pid=*)
                die "$1 is an option of the install built from source: the Flatpak has no install folder." ;;
            -h | --help)
                usage
                exit 0
                ;;
            *) die "Unknown option $1 (--help lists them)." ;;
        esac
        shift
    done
    [ "$UNINSTALL" = 0 ] || flatpak_uninstall
    [ "$ALL$YES" = 00 ] || die "--all and --yes go with --uninstall."
    arm_traps
    STEP_TOTAL=4
    step "Checking what is needed"
    command -v "${TPW_INSTALL_FLATPAK:-flatpak}" >/dev/null 2>&1 ||
        die "Flatpak is not installed. Install your distribution's flatpak package (Debian and Ubuntu: sudo apt install flatpak; Fedora has it; Arch: sudo pacman -S flatpak), then run this line again."
    command -v curl >/dev/null 2>&1 || die "curl is not installed. Install your distribution's curl package, then run this line again."
    flatpak_cmd remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo ||
        die "Flathub could not be added as a Flatpak remote (the runtime comes from it)."
    before=$(flatpak_installed_version)

    step "Finding the newest release"
    tmp=""
    if [ -n "${TPW_INSTALL_BUNDLE:-}" ]; then
        bundle=$TPW_INSTALL_BUNDLE
        version=""
        [ -f "$bundle" ] || die "There is no bundle at $bundle."
        info "Installing the bundle $bundle (TPW_INSTALL_BUNDLE)"
    else
        release=$(flatpak_find_release)
        case "$release" in
            OK\ *) ;;
            ERR\ *) die "${release#ERR }" ;;
            *) die "The newest release could not be found." ;;
        esac
        # shellcheck disable=SC2086  # the five fields
        set -- $release
        version=$2
        name=$3
        url=$4
        sums=${5:-}
        if [ -n "$before" ] && [ "$before" = "$version" ]; then
            info "The newest release, $version, is installed already."
        fi
        info "The newest release is $version."
        tmp=$(mktemp -d) || die "A temporary folder could not be made."
        bundle="$tmp/$name"
        info "Downloading $url"
        curl -fL --progress-bar -o "$bundle" "$url" || die "The bundle could not be downloaded from $url."
        if [ -n "$sums" ] && command -v sha256sum >/dev/null 2>&1; then
            curl -fsSL -o "$tmp/SHA256SUMS.txt" "$sums" || die "The release's SHA256SUMS.txt could not be downloaded."
            (cd "$tmp" && grep -F " $name" SHA256SUMS.txt | sha256sum -c --quiet) || die "The downloaded bundle does not match the release's SHA-256."
            info "The bundle matches the release's SHA-256."
        fi
    fi

    step "Installing the launcher${version:+ $version}"
    # The same version installed again is not an error (running the install line twice is not): --reinstall for the
    # Flatpaks that take it with a bundle (1.15 and newer), and the older ones' refusal is read as "installed already".
    if ! out=$(flatpak_cmd install --user -y --noninteractive --reinstall --bundle "$bundle" 2>&1); then
        printf '%s\n' "$out"
        case "$out" in
            *"already installed"*) info "That version is installed already." ;;
            *) die "flatpak install failed (its lines above say why)." ;;
        esac
    else
        printf '%s\n' "$out"
    fi
    [ -z "$tmp" ] || rm -rf "$tmp"
    [ -n "$version" ] || version=$(flatpak_installed_version)
    [ -n "$version" ] || version=unknown

    step "Making the themepark command"
    if flatpak_write_cmd; then
        home=${TPW_INSTALL_HOME:-$HOME}
        if [ "$UPDATE" = 1 ] || setup_path_linux "$(flatpak_path_line)" "$FLATPAK_MARK"; then
            say "From now on, type themepark in any new terminal window to play. It works from any folder."
        else
            say "themepark is in ~/.local/bin, which your shell does not look in yet: add it to your PATH, or type ~/.local/bin/themepark."
        fi
    else
        say "The launcher is installed: flatpak run $FLATPAK_APP starts it."
    fi
    say "STP/TPW Launcher $version is installed. It is also in your applications menu."
    if [ "$LAUNCH" = 1 ]; then
        if command -v setsid >/dev/null 2>&1; then
            setsid -f "${TPW_INSTALL_FLATPAK:-flatpak}" run "$FLATPAK_APP" >/dev/null 2>&1
        else
            "${TPW_INSTALL_FLATPAK:-flatpak}" run "$FLATPAK_APP" >/dev/null 2>&1 &
        fi
    fi
    finish_ok "$version"
}

# --flatpak --uninstall (and the Flatpak's themepark uninstall): runs flatpak uninstall --user for the launcher (with
# --delete-data under --all, which deletes its data folder ~/.var/app/APP), then removes the themepark command in
# ~/.local/bin when it is this script's and the PATH line written for it (FLATPAK_MARK).
flatpak_uninstall() {
    [ -z "$NOT_UNINSTALL" ] || die "$NOT_UNINSTALL does not go with --uninstall."
    home=${TPW_INSTALL_HOME:-$HOME}
    cmd="$home/.local/bin/themepark"
    data="$home/.var/app/$FLATPAK_APP"
    installed=0
    if command -v "${TPW_INSTALL_FLATPAK:-flatpak}" >/dev/null 2>&1 && flatpak_cmd info --user "$FLATPAK_APP" >/dev/null 2>&1; then
        installed=1
    fi
    ours=0
    grep -qF "$FLATPAK_MARK" "$cmd" 2>/dev/null && ours=1
    if [ "$installed" = 0 ] && [ "$ours" = 0 ]; then
        if [ -e "$(linux_share)/STP-TPW-Launcher/.tpw-installer" ] || [ -e "$(linux_share)/STP-TPW-Launcher/channel.txt" ]; then
            say "The install built from source is removed by themepark uninstall, or by this script with --uninstall."
        fi
        die "The Flatpak $FLATPAK_APP is not installed for this user."
    fi
    ask_both "Remove STP-TPW Launcher (the Flatpak $FLATPAK_APP)? [y/N]" \
        "Also delete your games, saves and settings in $data? This cannot be undone. [y/N]"
    STEP_TOTAL=2
    step "Removing the Flatpak"
    if [ "$installed" = 0 ]; then
        info "The Flatpak is not installed: only its themepark command is left."
    elif [ "$REMOVE_DATA" = 1 ]; then
        flatpak_cmd uninstall --user -y --noninteractive --delete-data "$FLATPAK_APP" \
            || die "flatpak uninstall failed (its lines above say why)."
    else
        flatpak_cmd uninstall --user -y --noninteractive "$FLATPAK_APP" \
            || die "flatpak uninstall failed (its lines above say why)."
    fi
    step "Removing the themepark command"
    if [ "$ours" = 1 ]; then
        rm -f -- "${cmd:?}" && info "Removed $cmd"
    fi
    while IFS= read -r profile; do
        drop_line "$(flatpak_path_line)" "$profile"
    done <<EOF
$(profiles)
EOF
    if [ "$REMOVE_DATA" = 1 ]; then
        say "STP/TPW Launcher is removed, with your games, saves and settings."
    else
        say "STP/TPW Launcher is removed. Your games, saves and settings are kept in $data, where a new"
        say "install finds them. To remove them too, run this again with --all (flatpak uninstall --delete-data $FLATPAK_APP)."
    fi
    finish_ok uninstalled
}

# ---- main

# The folder the shared data (and the menu entry) go in on Linux: $XDG_DATA_HOME when it is set (to a full path, as
# the specification asks), else ~/.local/share, as SDL names the launcher's data folder.
linux_share() {
    case "${XDG_DATA_HOME:-}" in
        /?*) printf '%s\n' "${XDG_DATA_HOME%/}" ;;
        *) printf '%s\n' "$HOME/.local/share" ;;
    esac
}

# The places and words that differ between a Mac and Linux.
platform_words() {
    if [ "$OS" = linux ]; then
        DEFAULT_DIR="$(linux_share)/STP-TPW-Launcher"
        DATA_TEXT="$(tilde "$(linux_share)")/STP-TPW Launcher"
        WINDOW="terminal window"
        APPS_STEP="Adding STP/TPW Launcher to the applications menu"
        APPS_IN="the applications menu"
        TOOLS_LOOKING="looking for the packages the build needs"
        TOOLS_FOUND="the build's packages are installed"
        TOOLS_STEP="Checking the build's tools (CMake)"
        TOOLS_ROW="checking the build's tools (CMake)"
    else
        DEFAULT_DIR="$HOME/Applications/STP-TPW-Launcher"
        # shellcheck disable=SC2088  # the ~ is for people to read
        DATA_TEXT="~/Library/Application Support/STP-TPW Launcher"
        WINDOW="Terminal window"
        APPS_STEP="Adding STP/TPW Launcher to Applications"
        APPS_IN="Applications"
        TOOLS_LOOKING="looking for the Xcode command line tools"
        TOOLS_FOUND="Xcode command line tools found"
        TOOLS_STEP="Getting the build's tools (CMake, if this Mac has none)"
        TOOLS_ROW="getting the build's tools (CMake, if this Mac has none)"
    fi
}

# DIR as a full path: --dir . and --dir ./name mean the current folder and a folder in it, another relative one is in
# the current folder, and a / or /. at the end goes ("$HOME/." is the home folder, which unsafe_path refuses).
full_dir() {
    while :; do
        case "$DIR" in ./?*) DIR=${DIR#./} ;; *) break ;; esac
    done
    case "$DIR" in /*) ;; *) DIR="$PWD/$DIR" ;; esac
    while :; do
        case "$DIR" in
            ?*/) DIR=${DIR%/} ;;
            ?*/.) DIR=${DIR%/.} ;;
            *) break ;;
        esac
    done
}

main() {
    # Test hook: the text on standard input, scrubbed, is appended to the file TPW_INSTALL_SCRUB (and shown as it is).
    if [ -n "${TPW_INSTALL_SCRUB:-}" ]; then
        scrub_tee "$TPW_INSTALL_SCRUB"
        return $?
    fi
    REPO=${TPW_INSTALL_REPO:-https://github.com/ThemeParkWorldDecomp/tpw-port.git}
    DIR=""
    CHANNEL=""
    UPDATE=0
    STAGE=0
    SWAP=0
    WAIT_PID=""
    LAUNCH=1
    PLAIN=0
    UNINSTALL=0
    NOT_UNINSTALL=""   # the last option given that --uninstall does not take
    GIT_TERMINAL_PROMPT=0   # a wrong address must fail, never wait for a password nobody sees
    export GIT_TERMINAL_PROMPT
    # A Mac or Linux (any other system is refused by check_computer, in the Mac's words), and on Linux --flatpak, which
    # is an install of its own (flatpak_main below).
    OS=mac
    [ "$(uname -s 2>/dev/null)" != Linux ] || OS=linux
    # A test's home folder keeps the application in it as well: a test that forgets TPW_INSTALL_APPS must not replace the
    # one in this Mac's /Applications.
    if [ "$OS" = mac ] && [ -n "${TPW_INSTALL_HOME:-}" ] && [ -z "${TPW_INSTALL_APPS:-}" ]; then
        TPW_INSTALL_APPS=$TPW_INSTALL_HOME/Applications
    fi
    platform_words
    for arg in "$@"; do
        [ "$arg" = --flatpak ] || continue
        [ "$OS" = linux ] || die "--flatpak is for Linux. On a Mac the launcher is built from its source."
        flatpak_main "$@"
        return $?
    done
    arm_traps

    while [ $# -gt 0 ]; do
        case "$1" in
            --dev) CHANNEL=dev NOT_UNINSTALL=--dev ;;
            --stable) CHANNEL=stable NOT_UNINSTALL=--stable ;;
            --uninstall) UNINSTALL=1 ;;
            --all) ALL=1 ;;
            --yes) YES=1 ;;
            --dir)
                [ $# -ge 2 ] || die "--dir needs a folder."
                DIR=$2
                shift
                ;;
            --dir=*) DIR=${1#--dir=} ;;
            --update) UPDATE=1 NOT_UNINSTALL=--update ;;
            --stage) STAGE=1 NOT_UNINSTALL=--stage ;;
            --swap-and-launch) SWAP=1 NOT_UNINSTALL=--swap-and-launch ;;
            --wait-pid)
                [ $# -ge 2 ] || die "--wait-pid needs a process number."
                WAIT_PID=$2 NOT_UNINSTALL=--wait-pid
                shift
                ;;
            --wait-pid=*) WAIT_PID=${1#--wait-pid=} NOT_UNINSTALL=--wait-pid ;;
            --no-launch) LAUNCH=0 NOT_UNINSTALL=--no-launch ;;
            --plain) PLAIN=1 ;;
            -h | --help)
                usage
                exit 0
                ;;
            *) die "Unknown option $1 (--help lists them)." ;;
        esac
        shift
    done
    # an uninstall is plain mode's lines and its questions, never the progress view
    [ "$UNINSTALL" = 0 ] || run_uninstall
    [ "$ALL$YES" = 00 ] || die "--all and --yes go with --uninstall."
    ui_start
    [ "$STAGE" = 0 ] || [ "$UPDATE" = 1 ] || die "--stage goes with --update."
    [ "$SWAP" = 0 ] || [ "$UPDATE" = 0 ] || die "--swap-and-launch does not go with --update."
    [ -z "$WAIT_PID" ] || [ "$SWAP" = 1 ] || die "--wait-pid goes with --swap-and-launch."
    case "$WAIT_PID" in *[!0-9]*) die "--wait-pid needs a process number." ;; esac

    [ -n "$DIR" ] || DIR=$DEFAULT_DIR
    full_dir
    # (a line break in the name must not split the one RESULT line)
    unsafe_path "$DIR" && die "Not using \"$(printf '%s' "$DIR" | tr '\n' ' ')\" as the install folder. Choose another with --dir."
    # make and the shell lines of the Makefile cannot hold these in a folder name: the build would fail after the download
    case "$DIR" in
        *[\"\$\`\\]*) die "Not using \"$DIR\" as the install folder: a double quote, \$, backtick or backslash in its name breaks the build. Choose another with --dir." ;;
    esac
    # On Linux these too: CMake cannot configure a folder with ; # * ? [ ] or a comma in its name, and the shell lines of
    # SDL's Wayland step (its protocol headers, which are not made on a Mac) hold the folder unquoted, where ' ( ) & or
    # : breaks them. A Linux account's name, and so its home folder, has none of them.
    if [ "$OS" = linux ]; then
        for c in "'" "(" ")" "&" ":" ";" "#" "*" "?" "[" "]" ","; do
            case "$DIR" in
                *"$c"*) die "Not using \"$DIR\" as the install folder: on Linux a $c in its name breaks the build. Choose another with --dir." ;;
            esac
        done
    fi

    SRC="$DIR/source"
    NEXT="$DIR/build-next"
    LOG="$DIR/last-build.log"
    RC="$DIR/.last-build-status"

    # A folder that exists, has things in it and is not this script's is somebody else's (a clone to work in, for
    # example, which has its own build/). Never write into it.
    if [ -d "$DIR" ] && [ ! -e "$DIR/.tpw-installer" ] && [ ! -e "$DIR/channel.txt" ] \
        && [ -n "$(ls -A "$DIR" 2>/dev/null)" ]; then
        say "$DIR exists and was not made by this installer, so it is left alone."
        say "Choose another place with --dir, for example: --dir \"$DIR-installed\""
        die "$DIR is not empty and not an install made by this script. Choose another folder with --dir."
    fi

    if [ "$SWAP" = 1 ]; then
        run_swap
    else
        run_install
    fi
}

main "$@"; exit $?
