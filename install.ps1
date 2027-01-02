# Installs or updates the STP/TPW Launcher (tpw-port) on Windows. It downloads the source and compiles it here.
#
#   irm https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.ps1 | iex
#   & ([scriptblock]::Create((irm https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.ps1))) -Dev
#
# The second line is how to pass options through a download. The launcher's updater runs the file itself:
#   powershell -NoProfile -ExecutionPolicy Bypass -File install.ps1 -Update -Stage
#
# Options (install.sh on a Mac takes the same ones as --dev, --dir and so on):
#   -Dev              follow main (the next version, still being made) instead of the newest release
#   -Stable           follow the newest release (the default; switches an install made with -Dev back)
#   -Dir PATH         the install folder (default: %LOCALAPPDATA%\STP-TPW-Launcher, which no clone uses); without it
#                     a fresh install run in a console asks (THE INSTALL FOLDER)
#   -Yes              do not ask anything: install in the default folder, or -Dir
#   -Update           update an existing install without asking anything (to the newest release unless -Dev)
#   -Stage            with -Update: build the new version into DIR\build-next and stop there
#   -SwapAndLaunch    switch DIR\build-next in as DIR\build (the old one is kept as DIR\build-prev), then start it
#   -WaitPid PID      with -SwapAndLaunch: first wait for that process (the running launcher) to exit
#   -NoLaunch         do not start the launcher at the end
#   -Help             this text
#
# The folder it makes (DIR):
#   source\          the git clone, with its submodules. It belongs to this script: do not edit it.
#   build\           the launcher in use (build\tpw_launcher.exe), with the build's tools in build\tools
#   build-next\      a new build being made, or made and waiting to be switched in
#   build-prev\      the build before the last switch, kept until the next one
#   tools\MinGit\    a portable Git (MinGit), fetched here only when the PC has no Git on its PATH (see SAFETY)
#   bin\themepark.cmd the themepark command: starts build\tpw_launcher.exe from any folder, and themepark update runs
#                    this script from source\ (see THE THEMEPARK COMMAND)
#   icon.ico         the launcher's icon, written by build\tpw_launcher.exe --write-icon at every install and switch,
#                    for the Start menu shortcut (see THE START MENU SHORTCUT)
#   channel.txt      "stable" or "dev": the launcher reads it to know that this script installed it; it records what
#                    is installed and never chooses what an update gets
#   last-build.log   the output of the last build, with no user name, profile folder or PC name in it
#   switch-failed.txt  why a switch the launcher asked for failed; the launcher says it once and deletes the file
#   .tpw-installer   marks the folder as this script's, so that it never writes into a folder that is somebody else's
# Game files and saves are not in DIR (they are in the launcher's data folder, %APPDATA%\STP-TPW Launcher), and this
# script never touches them.
#
# THE INSTALL FOLDER. A fresh install that a person runs in a console asks where to install, as Windows installers do,
# before anything is done: the default folder is shown, Enter keeps it, or the player types another (checked by
# Test-ChosenFolder: not a drive or one of the folders Windows keeps, not inside Program Files or Windows, which need
# administrator rights, not the launcher's data folder, not a folder that has other files in it and is not an
# install, which gives FOLDER\STP-TPW-Launcher as the next suggestion, and a folder that can be made; a refusal says
# why and asks again; spaces and non-ASCII letters are fine). Nothing records the choice but the folder itself: the
# themepark command, the launcher's Update button (launcher/ui/updater.cpp, from the folder of the program that runs)
# and the Start menu shortcut all follow the folder they are in, and DIR\bin is the Path entry. So a run without -Dir
# looks for an install in this order: the default folder, when it is an install; else the folder the Start menu
# shortcut points at (DIR\build\tpw_launcher.exe), when it is an install with its clone (it is written again at every
# run, so it is the newest); else it is a fresh install. An install that is found is updated, never asked about.
# Never asked: -Dir, -Update, -Stage, -SwapAndLaunch, -Yes, the CI (CI set), input or output that is not a console
# (the updater, a pipe, a log), or a PowerShell that is not interactive; those take the default folder. Moving an
# install is not done: install again elsewhere and delete the old folder.
#
# ONE LINE FOR EVERYONE. The same line installs, and run again it updates. Without -Dev it always follows the newest
# release, also on an install made with -Dev, which it switches back and says so (the maintainer, 2026-10-25: a player is on main
# only by asking for it each time). -Update, the launcher's Update button, does the same: without -Dev on that run it
# gets the newest release, whatever channel.txt says, and the launcher never passes -Dev. A clone that a player made
# earlier to play from (the README's old way, usually %USERPROFILE%\tpw-port) is never touched or used; at the end the
# player is told it is no longer needed.
#
# THE CONTRACT. The launcher's updater runs this script and reads its output, so these never change:
#   STEP n/N some plain words     one line as each step starts
#   RESULT ok VERSION             the last line when it worked, and the exit code is 0 (VERSION: 0.1.0, 0.2.0-dev)
#   RESULT fail SOME REASON       the last line when it did not, and the exit code is not 0
# Exactly one RESULT line is printed, last. Other lines are for people and may change. Options are only ever added.
# Run through iex (no file) the script never calls exit, which would close the PowerShell window; it sets
# $LASTEXITCODE instead.
#
# These are the lines of plain mode, which is what the updater gets (the output is a pipe). Run in a console the script
# shows the same run as a progress view instead (see "output in a console" below), and -Plain asks for the lines in a
# console too. The build's whole output goes to DIR\last-build.log either way; plain mode shows it as well.
#
# WHY IT BUILDS FROM SOURCE. A program downloaded from the internet is blocked by Windows (SmartScreen) and macOS
# (Gatekeeper) unless its maker signed it with a paid certificate. A program the PC compiled itself is not marked as
# downloaded, so there is nothing to block and nothing to sign. The price is a few minutes of compiling.
#
# WHY NOTHING IS SWITCHED UNTIL THE END (stage, then swap). The launcher in use is DIR\build. A new version is built in
# another folder, DIR\build-next, and is switched in only after it built and answered --version with the right version.
# Whatever goes wrong before that (no internet, a compiler error, a full disk, a power cut) leaves the working launcher
# as it was. The switch itself is two renames. Windows cannot rename the folder of a program that is running, so the
# updater stages first, then quits and lets -SwapAndLaunch -WaitPid switch and start the new one.
#
# WHY THE DOWNLOADS COME FIRST. The clone and the submodules finish before the build starts, and the build
# (devtools\win\build.ps1) fetches all its tools (the compiler, CMake, Ninja, Python, about 250 MB the first time) before
# it compiles anything. A lost connection is then found early, said in plain words, and costs nothing. The tools of the
# build in use are copied into the new build folder first, so an update downloads them again only when their pinned
# versions changed.
#
# THE THEMEPARK COMMAND. Players start the game by typing themepark in any PowerShell or Command Prompt window.
# DIR\bin\themepark.cmd starts DIR\build\tpw_launcher.exe (where the Update button is) and returns at once. Four
# arguments are different: `themepark update` runs this script from DIR\source in the foreground (-Update -Dir DIR, any
# further options passed on, so `themepark update -Dev` follows main), with the progress view in the window, and first
# refuses when a launcher is running (the Update button updates a running launcher; this run would fail at the switch
# and would start a second one); `themepark uninstall` runs it the same way with -Uninstall -Dir DIR (UNINSTALLING
# below; -All and -Yes passed on); `themepark --version` and `themepark --help` run the launcher in the foreground
# through a pipe (it has no console of its own), so that its answer shows in the window. DIR\bin is
# added to the user's Path (HKCU\Environment, no administrator rights), once, and Windows is told so that new windows
# see it. Through irm | iex the script runs in the player's own window, so DIR\bin goes on that window's Path too and
# themepark works there at once. At the end a new PowerShell, with the Path a new window gets, checks that it finds
# themepark, and if it does not the player is given the one line that fixes it (the install has still succeeded). Only
# an install (not -Update or -SwapAndLaunch) changes the Path: an update never brings back an entry the player removed.
# A themepark command this script did not make is never shadowed: the Path is then left as it was and the player is
# told the full path instead.
#
# THE START MENU SHORTCUT. Players also open the game from an icon, as on a Mac (install.sh puts STP/TPW Launcher in
# Applications). Every install, update and switch (not -Stage) writes the shortcut "STP-TPW Launcher" into the user's
# own Programs folder of the Start menu (%APPDATA%\Microsoft\Windows\Start Menu\Programs, where [Environment]::
# GetFolderPath('Programs') points; no administrator rights, nothing for all users), so the Start menu and its search
# have it. It points at DIR\build\tpw_launcher.exe, started in DIR\build, with the launcher's icon: first the launcher
# writes DIR\icon.ico (--write-icon: the game's own icon once a game is imported, the launcher's stand-in before) and
# the shortcut shows that file; when the launcher cannot write it (a stand-in launcher of a test build), the shortcut
# shows the program's own icon. Between installs the launcher keeps DIR\icon.ico up to date itself (as the Mac's
# application: launcher/installed_icon.h), so the shortcut shows the game's icon as soon as a game is imported, as the
# taskbar does while the launcher runs. A shortcut of that name that points at some other program is left alone and
# the player is told. The shortcut not being written never fails the run (the launcher is in place; the player is
# told). -Uninstall removes it (UNINSTALLING below); one the player deletes by hand comes back at the next install or
# update. The step is "Adding STP/TPW Launcher to the Start menu", after the command and before the start;
# the progress view's row is startmenu. There are no application bundles on Windows: the game plays in the launcher's
# own process, and nothing answers the two bundles the Mac launcher writes inside its build folder (Sim Theme Park.app
# and Theme Park World.app; install.sh, THE APPLICATION), so the running check and Remove-Own have nothing more to see.
#
# SAFETY. No administrator rights, nothing written outside DIR but that Path entry and the Start menu shortcut (one
# file, STP-TPW Launcher.lnk, in the user's own Programs folder, THE START MENU SHORTCUT above; the launcher is started
# at the end, from DIR\build). The only folders an install or update deletes are DIR\build-next, DIR\build-prev and
# DIR\tools\MinGit (with its .tmp), by Remove-Own below, which refuses any other name, an odd install folder and a link
# or junction; -Uninstall deletes what UNINSTALLING says and nothing else. Nothing is installed on the PC: a Git on the
# PATH is used as it is, and when there is none a portable Git (MinGit, the zip of a pinned Git for Windows release,
# checked against its SHA-256 below) is fetched into DIR\tools\MinGit and run from there. No winget, no setup program,
# no registry key, no Path entry for it; it goes with DIR.
#
# UNINSTALLING. `themepark uninstall`, or -Uninstall (with -Dir DIR, or the default folder, or the install the Start
# menu shortcut points at) for an install whose command is gone, removes what this script made and nothing else: the
# Start menu shortcut when it points at DIR's launcher; DIR\bin in the user's Path (the rest of it as it was, of the
# same kind) and in this window's; in DIR only the entries it puts there ($OwnEntries: source\, build\, bin\, tools\
# and the files beside them), each as itself (a link or junction is removed, never followed; cmd's rd removes the ones
# inside a folder without following them either), then DIR when that leaves it empty (anything else in it is kept and
# named). It refuses a folder without the install's mark (.tpw-installer or channel.txt), a link or junction, a folder
# Test-UnsafePath names, the launcher's data folder or a folder in it or holding it, and an install whose launcher is
# running. It asks "Remove STP-TPW Launcher from DIR? [y/N]" unless -Yes; with nothing to answer it (a pipe, a CI) and
# no -Yes, nothing is removed. The data folder (%APPDATA%\STP-TPW Launcher) is kept and named at the end, so that a new
# install finds the games and saves; -All deletes it too after a second question (a link: only the link).
# themepark.cmd leaves DIR (cd /d %SystemRoot%) and runs this script on a line that ends with exit /b, so that cmd
# reads nothing more from the file this run deletes. What Windows keeps in use (a window whose current folder is in
# DIR, as when themepark uninstall is typed there, or a file open in it) is left to a hidden Windows PowerShell started
# at the end (Start-LaterRemoval), which removes it, then DIR when it is empty, once that ends (two minutes at most).
# The output is plain mode's lines, the last RESULT ok uninstalled. The release's zip installs nothing: deleting its
# folder removes it.
#
# Test hooks (for the maintainers' tests, not for players): TPW_INSTALL_REPO replaces the repository URL, and
# TPW_INSTALL_STUB=1 puts a stand-in launcher in place of the download and the build (the installer's CI tests the
# themepark command with it; Git is still looked for, and fetched when there is none, so the CI tests the fetch with
# it too), of version TPW_INSTALL_STUB_VERSION when set (a newer one stands in for a new release).
# TPW_INSTALL_VIEW=plain, lines or vt forces that view of the output, whatever the output is (the CI runs the progress
# view through a pipe with it). TPW_INSTALL_PROGRAMS names the folder the Start menu shortcut goes in, so that a test
# never writes the Start menu of the account it runs under. TPW_INSTALL_ANSWERS asks the install folder's question
# whatever the console is (not with -Yes or the options that never ask), with the typed lines taken from it instead
# of the keyboard: each answer ends with |, so "|" is Enter once and "D:\Games|" types D:\Games; when they run out the
# run fails. It answers -Uninstall's questions the same way ("y|n|"); set but empty, they find nothing to answer them.
# TPW_INSTALL_SCRUB names a text file: nothing is installed, and what last-build.log would keep of it is written beside it
# with .out after its name (devtools/test_install_log_scrub.ps1). TPW_INSTALL_PERSON stands in for the person's name.
#
# This file is plain ASCII on purpose: Windows PowerShell reads a file without a byte order mark as ANSI.

[CmdletBinding(PositionalBinding = $false)]
param(
    [switch]$Dev,
    [switch]$Stable,
    [string]$Dir = '',
    [switch]$Update,
    [switch]$Stage,
    [switch]$SwapAndLaunch,
    [string]$WaitPid = '',
    [switch]$NoLaunch,
    [switch]$Plain,
    [switch]$Yes,
    [switch]$Uninstall,
    [switch]$All,
    [switch]$Help,
    # anything else, refused below with a RESULT line
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Rest
)

# Run as a file (the updater, or a saved copy) the exit code is set with exit. Run through iex or a scriptblock there is
# no file, and exit would close the window.
$TpwInstallFromFile = -not [string]::IsNullOrEmpty($MyInvocation.MyCommand.Path)

# Everything happens in this block, so that its functions and variables do not stay behind in the window after iex. Its
# last output is the exit code.
$TpwInstallCode = @(& {
    $ErrorActionPreference = 'Continue'   # a native program's stderr must not stop the script; exit codes decide
    $ProgressPreference = 'SilentlyContinue'

    $Repo = 'https://github.com/ThemeParkWorldDecomp/tpw-port.git'
    if ($env:TPW_INSTALL_REPO) { $Repo = $env:TPW_INSTALL_REPO }
    $Stub = [bool]$env:TPW_INSTALL_STUB
    # How often Move-Folder and Remove-Own try, half a second apart: half a minute.
    $HeldTries = 60
    # A wrong address must fail, never wait for a password nobody sees, in a terminal or a window.
    $env:GIT_TERMINAL_PROMPT = '0'
    $env:GCM_INTERACTIVE = 'never'

    # The state the functions share (a hashtable, so that a function's change is seen by all): the step counter, whether
    # the RESULT line is out, what is being installed, and which git runs the git commands (Git: git.exe from the PATH,
    # or the fetched DIR\tools\MinGit\cmd\git.exe; GitFetched: this run fetched it).
    $St = @{ StepNo = 0; StepTotal = 0; Done = $false; Channel = ''; Tag = ''; Commit = ''; Version = ''; Git = 'git.exe'; GitFetched = $false; LogStarted = $false; Reopen = $false }
    # Every git command gets these: files kept with their line endings as stored (as the build expects), paths longer
    # than 260 characters allowed, and no credential window.
    $GitCfg = @('-c', 'core.autocrlf=false', '-c', 'core.longpaths=true', '-c', 'credential.helper=')
    # The portable Git fetched when the PC has none (Get-MinGit below): MinGit is Git for Windows without the GUI,
    # Perl and Bash (it has sh, which git submodule needs). The 64-bit one runs on Windows on Arm too, emulated, as the
    # build's tools do. To move it on: the newest release's MinGit-VERSION-64-bit.zip, with the size and the SHA-256
    # the release page shows for it.
    $MinGit = @{
        Version = '2.56.0.4'
        Url     = 'https://github.com/git-for-windows/git/releases/download/v2.56.0.windows.4/MinGit-2.56.0.4-64-bit.zip'
        Sha256  = 'e3bf78351fe777fba47ddee5950082f8a98bb0f02604fdc7ba3ee2cb68ffa877'
        Size    = '38 MB'
    }

    function Show-Usage {
        Write-Host 'Installs or updates the STP/TPW Launcher, compiled on this PC from its source.'
        Write-Host ''
        Write-Host '  irm https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.ps1 | iex'
        Write-Host '  & ([scriptblock]::Create((irm https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.ps1))) -Dev'
        Write-Host ''
        Write-Host 'Options:'
        Write-Host '  -Dev             follow main (the next version, still being made) instead of the newest release'
        Write-Host '  -Stable          follow the newest release (the default; switches an install made with -Dev back)'
        Write-Host '  -Dir PATH        the install folder (default: %LOCALAPPDATA%\STP-TPW-Launcher; a fresh install asks)'
        Write-Host '  -Update          update an existing install without asking anything (to the newest release unless -Dev)'
        Write-Host '  -Stage           with -Update: build the new version into DIR\build-next and stop there'
        Write-Host '  -SwapAndLaunch   switch DIR\build-next in as DIR\build (the old one is kept as DIR\build-prev), then start it'
        Write-Host '  -WaitPid PID     with -SwapAndLaunch: first wait for that process (the running launcher) to exit'
        Write-Host '  -NoLaunch        do not start the launcher at the end'
        Write-Host '  -Yes             do not ask anything: install in the default folder, or -Dir (with -Uninstall: remove)'
        Write-Host '  -Uninstall       remove the install (DIR, its themepark command and its Start menu shortcut); your games,'
        Write-Host '                   saves and settings are kept (themepark uninstall does the same)'
        Write-Host '  -All             with -Uninstall: also delete your games, saves and settings (it asks a second time)'
        Write-Host '  -Plain           one line per step and the build''s whole output, no colour, no redrawing (what a file gets)'
        Write-Host '  -Help            this text'
        Write-Host ''
        Write-Host 'After installing, type themepark in any PowerShell window to play, from any folder.'
        Write-Host 'Run the same line again, or type themepark update, to update. Both follow the newest release unless -Dev is'
        Write-Host "added each time; so does the launcher's Update and Relaunch button, which never adds -Dev."
        Write-Host 'Type themepark uninstall to remove it.'
    }

    # ---- output: the lines the launcher reads (plain mode)
    #
    # Two ways of showing the same run. Plain mode ($Ui.Mode plain: the output is not a console, -Plain, NO_COLOR,
    # TERM=dumb or a window narrower than 60 columns) prints the lines below and the build's output as it comes: that is
    # what the updater, the CI and a log get, and it never changes. In a console the same run is one block that redraws
    # in place (the progress view further down): a row per stage, a bar for the build, the build's output only in the
    # log.

    function Step([string]$text) {
        $St.StepNo += 1
        if ($Ui.Mode -eq 'plain') { Write-Host "STEP $($St.StepNo)/$($St.StepTotal) $text" }
    }

    # A line for people. In the progress view it is kept and shown under the block at the end (a notice, or what went
    # wrong).
    function Say([string]$text) {
        if ($Ui.Mode -eq 'plain') { Write-Host $text } else { [void]$Ui.Notes.Add($text) }
    }

    # A line of plain mode only: the progress view shows the same thing in its rows.
    function Info([string]$text) {
        if ($Ui.Mode -eq 'plain') { Write-Host $text }
    }

    # A switch that fails once the launcher that asked for it has closed (St.Reopen, Invoke-Swap) opens the one that is
    # still in build\ again, which says why from switch-failed.txt. It switches nothing without another press of its
    # button, so this cannot go round.
    function Open-Again([string]$reason) {
        if (-not $St.Reopen) { return }
        $St.Reopen = $false
        if (-not (Test-Path -LiteralPath (Join-Path $Dir 'build\tpw_launcher.exe'))) { return }
        try { Write-Text (Join-Path $Dir 'switch-failed.txt') "$reason`n" } catch {}
        Start-Launcher
    }

    # Prints the one RESULT fail line (the progress view: what went wrong, under the block) and unwinds to the end of
    # the block.
    function Fail([string]$reason) {
        Open-Again $reason
        if ($Ui.Mode -eq 'plain') { Write-Host "RESULT fail $reason" } else { Show-UiFail $reason }
        $St.Done = $true
        throw 'tpw-install-failed'
    }

    function Finish-Ok([string]$version) {
        if ($Ui.Mode -eq 'plain') { Write-Host "RESULT ok $version" } else { Finish-Ui }
        $St.Done = $true
    }

    # A lost connection, said the same way wherever it shows up.
    function Fail-Network([string]$detail) {
        if ($detail) { Say $detail }
        Say 'The launcher in use was not changed.'
        Fail "Couldn't reach GitHub, try again later."
    }

    # ---- output in a console: the progress view
    #
    # One block, redrawn in place inside a frame of box-drawing characters (rounded corners, grey): a blank line, the
    # title with the version ("STP/TPW Launcher 0.1.0", as soon as the source's commit is known), a row per stage (a
    # green check when done, a spinner while it runs, grey while it waits, a yellow ! for a notice, a red x when it
    # failed), a blank line, a footer and a blank line, with two blank columns inside each side. The build's row says
    # what the build is doing until the compiler reports a percentage (fetching a tool, configuring the build,
    # starting the compiler, compiling the first file), then a bar with the percentage, the time left and the file
    # being compiled, read from build.ps1's output as it comes (ninja's "[12/345] Building CXX object ..." lines). The
    # cursor is hidden while the block redraws and shown again before anything else is printed. Rows are only ever
    # added; the names are those of the design note (tools, source, build, command, start; installed, newest, swap on
    # an update). Two console modes: vt (Windows Terminal, PowerShell 7, or the console host once SetConsoleMode
    # turned its escape codes on) and lines (a console host without them: every finished row on its own line in
    # colour, the running one in Write-Progress, nothing redrawn, no frame, ASCII glyphs; its title is printed once,
    # so the finished rows wait until the version is known and the title can name it). The width is read again at
    # every frame: the frame is one column narrower than the window and at most 110 wide; inside it, under 72
    # columns, the bar is 10 cells and the time left is dropped; under 60 columns there is no frame. After a resize
    # the block starts afresh below the old one rather than drawing over the wrong lines.

    $Ui = @{ Mode = 'plain'; Rows = (New-Object System.Collections.ArrayList); Lines = 0; Cols = 80; LastCols = 0
             Frame = 0; Pad = 20; Version = ''; Footer = ''; Closing = ''; Box = $false; In = 0; TW = 80
             Notes = (New-Object System.Collections.ArrayList); FailText = ''; FailDone = $false
             Start = (Get-Date); BuildStart = (Get-Date); BuildT0 = $null; BuildP0 = 0; Pct = $null; File = ''
             Stage = 0; Words = ''; Held = (New-Object System.Collections.ArrayList); Flush = $false
             Src = 'source'; Got = ''; LastDraw = [DateTime]::MinValue; Header = $false; Progress = ''
             G = @{ done = '[x]'; pending = '[ ]'; warn = '[!]'; fail = '[x]'; on = '#'; off = '.'
                    h = '-'; v = '|'; tl = '+'; tr = '+'; bl = '+'; br = '+' }
             Spin = @('[>]') }
    # The escape codes of vt mode (empty in the other modes, so that the same text serves all of them).
    $C = @{ Esc = [string][char]27; Rst = ''; Bold = ''; Dim = ''; Green = ''; Cyan = ''; Yellow = ''; Red = ''; Clr = '' }

    # The console host's escape codes (ENABLE_VIRTUAL_TERMINAL_PROCESSING), turned on with one SetConsoleMode call.
    # Windows Terminal and PowerShell 7 have them on already. False when the console refuses (an old Windows, or the
    # legacy console).
    function Enable-UiVt {
        try {
            if (-not ('TpwInstall.Con' -as [type])) {
                Add-Type -Namespace TpwInstall -Name Con -MemberDefinition @'
[DllImport("kernel32.dll", SetLastError = true)] public static extern IntPtr GetStdHandle(int nStdHandle);
[DllImport("kernel32.dll", SetLastError = true)] public static extern bool GetConsoleMode(IntPtr hConsoleHandle, out uint lpMode);
[DllImport("kernel32.dll", SetLastError = true)] public static extern bool SetConsoleMode(IntPtr hConsoleHandle, uint dwMode);
'@
            }
            $handle = [TpwInstall.Con]::GetStdHandle(-11)
            $mode = [uint32]0
            if (-not [TpwInstall.Con]::GetConsoleMode($handle, [ref]$mode)) { return $false }
            if (($mode -band 4) -ne 0) { return $true }
            return [bool][TpwInstall.Con]::SetConsoleMode($handle, [uint32]($mode -bor 4))
        } catch { return $false }
    }

    # The console's width in columns: the window's, else 80.
    function Get-UiCols {
        $w = 0
        try { $w = [int]$Host.UI.RawUI.WindowSize.Width } catch {}
        if ($w -le 0) { try { $w = [int][Console]::WindowWidth } catch {} }
        if ($w -le 0) { $w = 80 }
        return $w
    }

    # The frame's width from the console's: one column narrower than the window, at most 110, with two columns of
    # padding inside each side (vt mode, 60 columns or more; otherwise no frame and the text has the whole width).
    # TW is the width the text may use.
    function Set-UiGeometry {
        if ($Ui.Mode -eq 'vt' -and $Ui.Cols -ge 60) {
            $outer = $Ui.Cols - 1
            if ($outer -gt 110) { $outer = 110 }
            $Ui.Box = $true
            $Ui.In = $outer - 2
            $Ui.TW = $Ui.In
        } else {
            $Ui.Box = $false
            $Ui.In = 0
            $Ui.TW = $Ui.Cols
        }
    }

    # The columns $text takes on the screen: its length without the escape codes.
    function Get-UiWidth([string]$text) {
        return ([regex]::Replace($text, '\x1b\[[0-9;?]*[A-Za-z]', '')).Length
    }

    # $text as one line of the frame: a grey bar each side, padded to the frame's inner width.
    function Format-UiBoxed([string]$text) {
        $w = Get-UiWidth $text
        $fill = ''
        if ($w -lt $Ui.In) { $fill = ' ' * ($Ui.In - $w) }
        return $C.Dim + $Ui.G.v + $C.Rst + $text + $fill + $C.Dim + $Ui.G.v + $C.Rst
    }

    # Chooses the view, once the options are read, and sets up the colours and glyphs of the console view.
    function Start-Ui {
        $Ui.Mode = 'plain'
        $want = "$env:TPW_INSTALL_VIEW"
        if ($Plain -or $want -eq 'plain') { return }
        if ($want -ne 'vt' -and $want -ne 'lines') {
            $want = ''
            if ($env:NO_COLOR -or $env:TERM -eq 'dumb') { return }
            try { if ([Console]::IsOutputRedirected) { return } } catch { return }
            if ($Host.Name -ne 'ConsoleHost' -and -not $Host.UI.SupportsVirtualTerminal) { return }
        }
        $Ui.Cols = Get-UiCols
        if (-not $want -and $Ui.Cols -lt 60) { return }
        $vt = $false
        if ($want -eq 'vt') { $vt = $true }
        elseif (-not $want) {
            if ($Host.UI.SupportsVirtualTerminal) { $vt = $true } else { $vt = Enable-UiVt }
        }
        $Ui.LastCols = $Ui.Cols
        $Ui.Start = Get-Date
        if ($vt) {
            $Ui.Mode = 'vt'
            $e = $C.Esc
            $C.Rst = $e + '[0m'; $C.Bold = $e + '[1m'; $C.Dim = $e + '[38;5;243m'; $C.Green = $e + '[32m'
            $C.Cyan = $e + '[36m'; $C.Yellow = $e + '[33m'; $C.Red = $e + '[31m'; $C.Clr = $e + '[K'
            # the glyphs of the design note, which Consolas and Cascadia have (no emoji): a check, a middle dot, an x,
            # the blocks of the bar, the braille spinner, the frame's lines and rounded corners
            $Ui.G = @{ done = [string][char]0x2714; pending = [string][char]0x00B7; warn = '!'
                       fail = [string][char]0x2716; on = [string][char]0x2588; off = [string][char]0x2591
                       h = [string][char]0x2500; v = [string][char]0x2502; tl = [string][char]0x256D
                       tr = [string][char]0x256E; bl = [string][char]0x2570; br = [string][char]0x256F }
            $Ui.Spin = @(@(0x280B, 0x2819, 0x2839, 0x2838, 0x283C, 0x2834, 0x2826, 0x2827, 0x2807, 0x280F) | ForEach-Object { [string][char]$_ })
            Write-Host -NoNewline ($e + '[?25l')
        } else {
            $Ui.Mode = 'lines'
        }
        # the text column: 4 spaces, the glyph, 2 spaces, the name in 13, a space
        $Ui.Pad = 4 + $Ui.G.done.Length + 2 + 13 + 1
        Set-UiGeometry
    }

    # $seconds as "48 s", "3 min 40 s" or "3 min".
    function Format-Duration([int]$seconds) {
        if ($seconds -lt 60) { return "$seconds s" }
        $min = [math]::Floor($seconds / 60)
        if ($seconds % 60 -eq 0) { return "$min min" }
        return "$min min $($seconds % 60) s"
    }

    # The seconds since $from, whole.
    function Get-Elapsed($from) { return [int][math]::Floor(((Get-Date) - $from).TotalSeconds) }

    # $text with the profile folder written ~, for the rows (the log and plain mode keep paths as they are).
    function ConvertTo-Tilde([string]$text) {
        $profileDir = "$env:USERPROFILE"
        if ($profileDir.Length -le 3) { return $text }
        return [regex]::Replace($text, '(?i)' + [regex]::Escape($profileDir.TrimEnd('\')), '~')
    }

    # The row named $name, or $null.
    function Get-UiRow([string]$name) {
        foreach ($row in $Ui.Rows) { if ($row.Name -eq $name) { return $row } }
        return $null
    }

    # Set-UiRow NAME STATE TEXT: the row's state (done, active, pending, warn, fail) and text; a new row goes at the
    # end.
    function Set-UiRow([string]$name, [string]$state, [string]$text) {
        if ($Ui.Mode -eq 'plain') { return }
        $row = Get-UiRow $name
        if ($null -eq $row) {
            $row = @{ Name = $name; State = ''; Text = ''; Shown = '' }
            [void]$Ui.Rows.Add($row)
        }
        $row.State = $state
        $row.Text = $text
        if ($Ui.Mode -eq 'vt') { Write-UiFrame } else { Write-UiRowLine $row }
    }

    function Set-UiActive([string]$name, [string]$text) { Set-UiRow $name 'active' $text }
    function Set-UiDone([string]$name, [string]$text) { Set-UiRow $name 'done' $text }
    function Set-UiPending([string]$name, [string]$text) { Set-UiRow $name 'pending' $text }
    function Set-UiWarn([string]$name, [string]$text) { Set-UiRow $name 'warn' $text }

    # The state of the row named $name ('' when there is none).
    function Get-UiState([string]$name) {
        $row = Get-UiRow $name
        if ($null -eq $row) { return '' }
        return $row.State
    }

    # The row named $name is called $new from now on.
    function Rename-UiRow([string]$name, [string]$new) {
        $row = Get-UiRow $name
        if ($null -ne $row) { $row.Name = $new }
    }

    # The row that runs now (the last one), or $null.
    function Get-UiActiveRow {
        for ($i = $Ui.Rows.Count - 1; $i -ge 0; $i--) {
            if ($Ui.Rows[$i].State -eq 'active') { return $Ui.Rows[$i] }
        }
        return $null
    }

    # $text in lines no wider than $width, split at spaces; a word wider than a line is clipped, so that a line never
    # wraps by itself.
    function Get-UiWrapped([int]$width, [string]$text) {
        if ($width -lt 8) { $width = 8 }
        $lines = New-Object System.Collections.ArrayList
        $line = ''
        foreach ($word in ($text -split ' ')) {
            if (-not $word) { continue }
            if ($word.Length -gt $width) { $word = $word.Substring(0, $width - 3) + '...' }
            if (-not $line) { $line = $word }
            elseif ($line.Length + 1 + $word.Length -le $width) { $line = $line + ' ' + $word }
            else { [void]$lines.Add($line); $line = $word }
        }
        [void]$lines.Add($line)
        return ,$lines
    }

    # A row of vt mode: its lines (the name padded to 13; the text wrapped, or the bar as the build laid it out).
    function Format-UiRow($row) {
        switch ($row.State) {
            'done' { $g = $C.Green + $Ui.G.done + $C.Rst }
            'active' { $g = $C.Cyan + $Ui.Spin[$Ui.Frame % $Ui.Spin.Count] + $C.Rst }
            'pending' { $g = $C.Dim + $Ui.G.pending + $C.Rst }
            'warn' { $g = $C.Yellow + $Ui.G.warn + $C.Rst }
            default { $g = $C.Red + $Ui.G.fail + $C.Rst }
        }
        $name = $row.Name.PadRight(13)
        if ($row.State -eq 'pending') { $first = '    ' + $g + '  ' + $C.Dim + $name + ' '; $more = $C.Dim }
        else { $first = '    ' + $g + '  ' + $C.Bold + $name + $C.Rst + ' '; $more = '' }
        $out = New-Object System.Collections.ArrayList
        if ($row.Text.Contains($C.Esc)) {
            [void]$out.Add($first + $row.Text)
            return ,$out
        }
        $indent = ' ' * $Ui.Pad
        $i = 0
        foreach ($l in (Get-UiWrapped ($Ui.TW - $Ui.Pad - 1) $row.Text)) {
            if ($i -eq 0) { [void]$out.Add($first + $l + $C.Rst) } else { [void]$out.Add($indent + $more + $l + $C.Rst) }
            $i++
        }
        return ,$out
    }

    # Draws the block, over the last frame when there is one (vt mode).
    function Write-UiFrame {
        if ($Ui.Mode -ne 'vt') { return }
        $Ui.Cols = Get-UiCols
        Set-UiGeometry
        $sb = New-Object System.Text.StringBuilder
        if ($Ui.Cols -ne $Ui.LastCols) {
            if ($Ui.Lines -gt 0) { [void]$sb.Append("`r`n") }
            $Ui.Lines = 0
            $Ui.LastCols = $Ui.Cols
        }
        $prev = $Ui.Lines
        if ($prev -gt 0) { [void]$sb.Append($C.Esc + '[' + $prev + 'A' + "`r") }
        $inner = New-Object System.Collections.ArrayList
        $title = '  ' + $C.Bold + 'STP/TPW Launcher'
        if ($Ui.Version) { $title = $title + ' ' + $Ui.Version }
        [void]$inner.Add($title + $C.Rst)
        [void]$inner.Add('')
        foreach ($row in $Ui.Rows) { foreach ($l in (Format-UiRow $row)) { [void]$inner.Add($l) } }
        [void]$inner.Add('')
        foreach ($l in (Get-UiWrapped ($Ui.TW - 3) $Ui.Footer)) { [void]$inner.Add('  ' + $l) }
        $lines = New-Object System.Collections.ArrayList
        if ($Ui.Box) {
            $rule = $Ui.G.h * $Ui.In
            [void]$lines.Add($C.Dim + $Ui.G.tl + $rule + $Ui.G.tr + $C.Rst)
            [void]$lines.Add((Format-UiBoxed ''))
            foreach ($l in $inner) { [void]$lines.Add((Format-UiBoxed $l)) }
            [void]$lines.Add((Format-UiBoxed ''))
            [void]$lines.Add($C.Dim + $Ui.G.bl + $rule + $Ui.G.br + $C.Rst)
        } else {
            $lines = $inner
        }
        foreach ($l in $lines) { [void]$sb.Append($l).Append($C.Clr).Append("`r`n") }
        # a frame shorter than the one before: what is left of the old one is cleared
        if ($lines.Count -lt $prev) {
            for ($k = $lines.Count; $k -lt $prev; $k++) { [void]$sb.Append($C.Clr).Append("`r`n") }
            [void]$sb.Append($C.Esc + '[' + ($prev - $lines.Count) + 'A' + "`r")
        }
        $Ui.Lines = $lines.Count
        $Ui.LastDraw = Get-Date
        Write-Host -NoNewline $sb.ToString()
    }

    # The title, once, before the first line of lines mode.
    function Write-UiHeader {
        if ($Ui.Header) { return }
        $Ui.Header = $true
        $title = 'STP/TPW Launcher'
        if ($Ui.Version) { $title = $title + ' ' + $Ui.Version }
        Write-Host ('  ' + $title) -ForegroundColor White
        Write-Host ''
    }

    function Complete-UiProgress {
        if (-not $Ui.Progress) { return }
        $ProgressPreference = 'Continue'
        try { Write-Progress -Id 1 -Activity $Ui.Progress -Completed } catch {}
        $Ui.Progress = ''
    }

    # The finished rows of lines mode that wait for the version (so that the title, printed once, names it): written
    # now, in order, as they are now.
    function Write-UiHeld {
        if ($Ui.Held.Count -eq 0) { return }
        $held = @($Ui.Held)
        $Ui.Held.Clear()
        foreach ($row in $held) { $row.Shown = ''; Write-UiRowLine $row }
    }

    # A row of lines mode: a finished row (done, warn, fail) on its own line, once, after the version is known (or at
    # the close, whatever is known); the running one in Write-Progress.
    function Write-UiRowLine($row) {
        if ($row.State -eq 'active') {
            if ($Ui.Version -or $Ui.Flush) { Write-UiHeld }
            $ProgressPreference = 'Continue'
            $status = $row.Text
            if (-not $status) { $status = '...' }
            try {
                if ($row.Name -eq 'build' -and $null -ne $Ui.Pct -and $Ui.Pct -gt 0) {
                    Write-Progress -Id 1 -Activity $row.Name -Status $status -PercentComplete $Ui.Pct
                } else {
                    Write-Progress -Id 1 -Activity $row.Name -Status $status
                }
                $Ui.Progress = $row.Name
            } catch {}
            return
        }
        if ($row.State -eq 'pending') { return }
        $key = $row.State + '|' + $row.Text
        if ($row.Shown -eq $key) { return }
        $row.Shown = $key
        if (-not $Ui.Header -and -not $Ui.Version -and -not $Ui.Flush) {
            if (-not $Ui.Held.Contains($row)) { [void]$Ui.Held.Add($row) }
            return
        }
        if ($Ui.Held.Count -gt 0 -and -not $Ui.Held.Contains($row)) { Write-UiHeld }
        Complete-UiProgress
        Write-UiHeader
        switch ($row.State) {
            'done' { $g = $Ui.G.done; $colour = 'Green' }
            'warn' { $g = $Ui.G.warn; $colour = 'Yellow' }
            default { $g = $Ui.G.fail; $colour = 'Red' }
        }
        $i = 0
        foreach ($l in (Get-UiWrapped ($Ui.Cols - $Ui.Pad - 1) $row.Text)) {
            if ($i -eq 0) {
                Write-Host -NoNewline '    '
                Write-Host -NoNewline $g -ForegroundColor $colour
                Write-Host -NoNewline ('  ' + $row.Name.PadRight(13) + ' ') -ForegroundColor White
                Write-Host $l
            } else {
                Write-Host ((' ' * $Ui.Pad) + $l)
            }
            $i++
        }
    }

    # The build row's text. Until the compiler reports a percentage of at least 1 (no bare "0 %"): what the build is
    # doing, in words (fetching a tool, configuring the build, starting the compiler, compiling the first file). Then
    # the bar (20 cells, 10 under 72 columns of text), the percentage, the time left (from the pace so far, once 10
    # points and 5 seconds are done) and the file being compiled, in what is left of the line. Lines mode has no bar
    # of its own (Write-Progress draws one): the percentage, the time left and the file.
    function Format-UiBuild {
        $pct = $Ui.Pct
        if ($null -eq $pct -or $pct -lt 1) {
            if ($null -ne $pct -and $Ui.File -and $Ui.File -notmatch '^linking ') { return 'compiling ' + $Ui.File }
            if ($Ui.Words) { return $Ui.Words }
            if ($Ui.Stage -ge 2) { return 'starting the compiler' }
            if ($Ui.Stage -ge 1) { return 'configuring the build' }
            return 'preparing the build'
        }
        $left = ''
        if ($null -ne $Ui.BuildT0 -and $pct -lt 100) {
            $gain = $pct - $Ui.BuildP0
            $spent = ((Get-Date) - $Ui.BuildT0).TotalSeconds
            if ($gain -ge 10 -and $spent -ge 5) {
                $left = 'about ' + (Format-Duration ([int][math]::Floor($spent * (100 - $pct) / $gain))) + ' left'
            }
        }
        $pc = "$pct".PadLeft(2) + ' %'
        if ($Ui.Mode -ne 'vt') {
            $t = $pc
            if ($left) { $t = $t + '   ' + $left }
            if ($Ui.File) { $t = $t + '   ' + $Ui.File }
            return $t
        }
        $w = 20
        if ($Ui.TW -lt 72) { $w = 10; $left = '' }
        $on = [int][math]::Floor($pct * $w / 100)
        $bar = $C.Cyan + ($Ui.G.on * $on) + $C.Dim + ($Ui.G.off * ($w - $on)) + $C.Rst
        $t = $bar + '  ' + $pc
        $used = $w + 6
        if ($left) { $t = $t + '   ' + $left; $used = $used + 3 + $left.Length }
        $room = $Ui.TW - $Ui.Pad - $used - 4
        if ($Ui.File -and $room -ge 8) {
            $f = $Ui.File
            if ($f.Length -gt $room) { $f = '...' + $f.Substring($f.Length - $room + 3) }
            $t = $t + '   ' + $C.Dim + $f + $C.Rst
        }
        return $t
    }

    # The build's row from a line of build.ps1's output: the percentage (ninja's "[12/345]", or make's "[ 58%]"), the
    # file being compiled or linked, and before the first percentage the stage the build is in (the tools being
    # fetched, by name; cmake configuring; the compiler starting), which only ever advances; redrawn a few times a
    # second at most.
    function Update-UiBuild([string]$line) {
        $changed = $false
        $now = $false
        $rest = $null
        if ($line -match '^\[\s*(\d+)/(\d+)\]\s*(.*)$') {
            $a = [int]$Matches[1]
            $b = [int]$Matches[2]
            $rest = $Matches[3]
            if ($b -gt 0) { $Ui.Pct = [int][math]::Floor($a * 100 / $b) }
            $changed = $true
        } elseif ($line -match '^\[\s*(\d+)%\]\s*(.*)$') {
            $Ui.Pct = [int]$Matches[1]
            $rest = $Matches[2]
            $changed = $true
        } elseif ($line -match '^==> Fetching (\S+)(?: (\S+))?') {
            $Ui.Words = 'fetching ' + $Matches[1]
            if ($Matches[2]) { $Ui.Words = $Ui.Words + ' ' + $Matches[2] }
            $changed = $true; $now = $true
        } elseif ($line -match '^-- (Configuring|Generating) done|^-- Build files have been written|^==> Building|^Scanning dependencies') {
            if ($Ui.Stage -lt 2) { $Ui.Stage = 2; $Ui.Words = ''; $changed = $true; $now = $true }
        } elseif ($line -match '^==> Configuring|^==> Build folder|^-- ') {
            if ($Ui.Stage -lt 1) { $Ui.Stage = 1; $Ui.Words = ''; $changed = $true; $now = $true }
        }
        if ($null -ne $rest) {
            if ($rest -match '^Building .*? object (.*)$') {
                $Ui.File = ($Matches[1] -replace 'CMakeFiles[\\/][^\\/]*\.dir[\\/]', '') -replace '\.(o|obj)$', ''
            } elseif ($rest -match '^Linking \S+ \S+ (.*)$') {
                $Ui.File = 'linking ' + $Matches[1]
            }
        }
        if ($null -ne $Ui.Pct) {
            if ($Ui.Pct -gt 100) { $Ui.Pct = 100 }
            if ($Ui.Pct -ge 1 -and $null -eq $Ui.BuildT0) { $Ui.BuildT0 = Get-Date; $Ui.BuildP0 = $Ui.Pct }
        }
        if (-not $changed) { return }
        # the stage's few changes are drawn at once; the percentage a few times a second
        if (-not $now -and ((Get-Date) - $Ui.LastDraw).TotalMilliseconds -lt 200 -and ($null -eq $Ui.Pct -or $Ui.Pct -lt 100)) { return }
        $Ui.Frame += 1
        Set-UiActive 'build' (Format-UiBuild)
        $Ui.LastDraw = Get-Date
    }

    # A line under the block, in colour ($colour: Green, Yellow, Red, Dim or '').
    function Write-UiText([string]$text, [string]$colour) {
        if (-not $colour) { Write-Host $text; return }
        if ($Ui.Mode -eq 'vt') { Write-Host ($C[$colour] + $text + $C.Rst); return }
        $fg = $colour
        if ($colour -eq 'Dim') { $fg = 'DarkGray' }
        Write-Host $text -ForegroundColor $fg
    }

    # $text in lines no wider than $width where its words allow (a word wider than a line, a path, is kept whole).
    function Get-UiNoteLines([int]$width, [string]$text) {
        $lines = New-Object System.Collections.ArrayList
        $line = ''
        foreach ($word in ($text -split ' ')) {
            if (-not $word) { continue }
            if (-not $line) { $line = $word }
            elseif ($line.Length + 1 + $word.Length -le $width) { $line = $line + ' ' + $word }
            else { [void]$lines.Add($line); $line = $word }
        }
        if ($line) { [void]$lines.Add($line) }
        return ,$lines
    }

    # The notes (the lines Say kept) under the block, in $colour ('' for none): a line that starts with a space (a
    # command, a list item) as it is; a line that does not end a sentence is joined to the next; each paragraph
    # wrapped to the block's text width and indented two spaces, with a blank line only between paragraphs.
    function Write-UiNotes([string]$colour) {
        if ($Ui.Notes.Count -eq 0) { return }
        $items = New-Object System.Collections.ArrayList
        $para = ''
        foreach ($n in (@($Ui.Notes) + @(''))) {
            if ($n -eq '') {
                if ($para) { [void]$items.Add(@{ Text = $para; Raw = $false }); $para = '' }
                if ($items.Count -gt 0 -and $null -ne $items[$items.Count - 1]) { [void]$items.Add($null) }
                continue
            }
            if ($n.StartsWith(' ')) {
                if ($para) { [void]$items.Add(@{ Text = $para; Raw = $false }); $para = '' }
                [void]$items.Add(@{ Text = $n; Raw = $true })
                continue
            }
            if ($para) { $para = $para + ' ' + $n } else { $para = $n }
            if ($n -match '[.:?!"]$') { [void]$items.Add(@{ Text = $para; Raw = $false }); $para = '' }
        }
        while ($items.Count -gt 0 -and $null -eq $items[$items.Count - 1]) { $items.RemoveAt($items.Count - 1) }
        if ($items.Count -eq 0) { return }
        Write-Host ''
        foreach ($it in $items) {
            if ($null -eq $it) { Write-Host ''; continue }
            $text = ConvertTo-Tilde $it.Text
            if ($it.Raw) { Write-UiText ('  ' + $text) $colour; continue }
            foreach ($l in (Get-UiNoteLines ($Ui.TW - 2) $text)) { Write-UiText ('  ' + $l) $colour }
        }
    }

    # The last lines of the log and where it is, after a failure of the downloads or the build. Only once this run
    # started the log ($St.LogStarted, set where the log is truncated): before that the file holds an earlier run's
    # build, which has nothing to do with what went wrong now (a failure before any download, such as no release to
    # install, showed the last successful build's output and asked for a bug report about it).
    function Write-UiLogTail {
        if (-not $St.LogStarted) { return }
        if (-not (Test-Path -LiteralPath $Log -PathType Leaf)) { return }
        $tail = @(Get-Content -LiteralPath $Log -Tail 15 -ErrorAction SilentlyContinue)
        if ($tail.Count -eq 0) { return }
        Write-Host ''
        Write-Host '  The last lines of its output:'
        foreach ($l in $tail) { Write-UiText ('      ' + $l) 'Dim' }
        Write-Host ''
        Write-Host "  The whole output is in $(ConvertTo-Tilde $Log) (it holds nothing personal)."
        Write-Host '  Please attach it to a bug report: https://github.com/ThemeParkWorldDecomp/tpw-port/issues'
        Write-Host '  Run the line again with -Plain to see everything.'
    }

    # The block's last frame, with the cursor back. $state and $text: what the row that was running becomes ('' leaves
    # it as it is).
    function Close-Ui([string]$state, [string]$text) {
        if ($state) {
            $row = Get-UiActiveRow
            if ($null -ne $row) { $row.State = $state; $row.Text = $text }
        }
        if ($Ui.Mode -eq 'vt') {
            if ($Ui.Rows.Count -gt 0 -or $Ui.Lines -gt 0) { Write-UiFrame }
            Write-Host -NoNewline ($C.Esc + '[?25h')
            return
        }
        Complete-UiProgress
        $Ui.Flush = $true
        Write-UiHeld
        foreach ($row in $Ui.Rows) { if ($row.State -ne 'active' -and $row.State -ne 'pending') { Write-UiRowLine $row } }
        Write-UiHeader
        Write-Host ''
        if ($Ui.Footer) { Write-Host ('  ' + $Ui.Footer) }
    }

    # What went wrong: the running row turns red with the first sentence of the reason, then the notes, then the log's
    # last lines when a download or the build failed.
    function Show-UiFail([string]$reason) {
        if ($Ui.FailDone) { Write-UiNotes ''; return }
        $short = $reason
        $cut = $short.IndexOf('. ')
        if ($cut -ge 0) { $short = $short.Substring(0, $cut) }
        $short = $short.TrimEnd('.')
        $row = Get-UiActiveRow
        $name = ''
        if ($null -ne $row) {
            $name = $row.Name
            $text = $Ui.FailText
            if (-not $text) { $text = ConvertTo-Tilde $short }
            Close-Ui 'fail' $text
        } else {
            Close-Ui '' ''
            Write-Host ''
            if ($Ui.Mode -eq 'vt') {
                Write-Host ('    ' + $C.Red + $Ui.G.fail + $C.Rst + '  ' + (ConvertTo-Tilde $short))
            } else {
                Write-Host -NoNewline '    '
                Write-Host -NoNewline $Ui.G.fail -ForegroundColor Red
                Write-Host ('  ' + (ConvertTo-Tilde $short))
            }
        }
        Write-UiNotes ''
        if ($name -eq 'source' -or $name -eq 'build' -or $name -eq 'newest') { Write-UiLogTail }
        Write-Host ''
    }

    # The run worked: the last frame, the notes (yellow) and the closing line (green).
    function Finish-Ui {
        Close-Ui '' ''
        Write-UiNotes 'Yellow'
        Write-Host ''
        Write-UiText ('  ' + (ConvertTo-Tilde $Ui.Closing)) 'Green'
        Write-Host ''
    }

    # Ctrl+C: the block stays as it was and the text goes under it, with the cursor back.
    function Show-UiStopped {
        if ($Ui.Mode -eq 'vt') { Write-Host ($C.Esc + '[?25h' + "`r" + $C.Clr) } else { Complete-UiProgress; $Ui.Flush = $true; Write-UiHeld; Write-Host '' }
        Write-UiText '  Stopped. Nothing is half installed: the new build was in its own staging folder' 'Yellow'
        Write-UiText '  and the old launcher is as it was. Run the line again to continue.' 'Yellow'
    }

    # A git command whose output is for the screen: shown as it comes in plain mode, kept in the log (scrubbed) by the
    # progress view. Its exit code is in $LASTEXITCODE, as for any program.
    function Invoke-Git {
        if ($Ui.Mode -eq 'plain') {
            & $St.Git @GitCfg @args | Out-Host
            return
        }
        $rules = Get-LogRules
        $writer = New-Object System.IO.StreamWriter($Log, $true, (New-Object System.Text.UTF8Encoding($false)))
        try {
            & $St.Git @GitCfg @args 2>&1 | ForEach-Object {
                if ($_ -is [System.Management.Automation.ErrorRecord]) { $line = $_.Exception.Message } else { $line = "$_" }
                $writer.WriteLine((ConvertTo-LogLine $line $rules))
            }
            $code = $LASTEXITCODE
        } finally { $writer.Close() }
        $global:LASTEXITCODE = $code
    }

    # ---- paths

    # True when $path must never be the install folder.
    function Test-UnsafePath([string]$path) {
        if ([string]::IsNullOrWhiteSpace($path)) { return $true }
        $root = [System.IO.Path]::GetPathRoot($path)
        if ([string]::IsNullOrEmpty($root) -or $path.TrimEnd('\') -eq $root.TrimEnd('\')) { return $true }
        $special = @($env:USERPROFILE, $env:LOCALAPPDATA, $env:APPDATA, $env:SystemRoot, $env:ProgramFiles,
                     ${env:ProgramFiles(x86)}, $env:ProgramData, $env:TEMP, $env:PUBLIC, (Split-Path $env:USERPROFILE))
        foreach ($s in $special) {
            if (-not $s) { continue }
            # %TEMP% is often spelled with a short name (C:\Users\JOHNDO~1\AppData\Local\Temp); GetFullPath spells it as
            # the install folder was spelled.
            try { $s = [System.IO.Path]::GetFullPath($s) } catch {}
            if ($path.TrimEnd('\') -eq $s.TrimEnd('\')) { return $true }
        }
        return $false
    }

    # ---- the install folder (THE INSTALL FOLDER above)

    # True when the full path $path is $folder or inside it.
    function Test-Inside([string]$path, [string]$folder) {
        if (-not $folder) { return $false }
        try { $folder = [System.IO.Path]::GetFullPath($folder).TrimEnd('\') } catch { return $false }
        $p = $path.TrimEnd('\')
        return ($p -ieq $folder -or $p.StartsWith($folder + '\', [System.StringComparison]::OrdinalIgnoreCase))
    }

    # True when $path has this script's mark or channel.txt (an install, or one that was started).
    function Test-Ours([string]$path) {
        return ((Test-Path -LiteralPath (Join-Path $path '.tpw-installer')) -or (Test-Path -LiteralPath (Join-Path $path 'channel.txt')))
    }

    # The install the Start menu shortcut points at (DIR\build\tpw_launcher.exe), or '' when there is none, or when that
    # folder is not an install of this script's with its clone.
    function Find-ShortcutInstall {
        $programs = Get-ProgramsFolder
        if (-not $programs) { return '' }
        $lnk = Join-Path $programs $ShortcutName
        if (-not (Test-Path -LiteralPath $lnk -PathType Leaf)) { return '' }
        try {
            $target = Get-ShortcutTarget $lnk
        } catch { return '' }
        if (-not $target -or [System.IO.Path]::GetFileName($target) -ine 'tpw_launcher.exe') { return '' }
        $build = Split-Path -Parent $target
        if (-not $build -or (Split-Path -Leaf $build) -ine 'build') { return '' }
        $found = (Split-Path -Parent $build).TrimEnd('\')
        if ((Test-UnsafePath $found) -or -not (Test-Ours $found) -or -not (Test-Path -LiteralPath (Join-Path $found 'source\.git'))) { return '' }
        return $found
    }

    # True when the install folder is asked for: a person at a console, or the test hook (THE INSTALL FOLDER).
    function Test-AskFolder {
        if ($Yes -or $Update -or $Stage -or $SwapAndLaunch) { return $false }
        if ($null -ne $env:TPW_INSTALL_ANSWERS) { return $true }
        if ($env:CI) { return $false }
        if (-not [Environment]::UserInteractive) { return $false }
        try { if ([Console]::IsInputRedirected -or [Console]::IsOutputRedirected) { return $false } } catch { return $false }
        return $true
    }

    # The test hook's answers, in order (TPW_INSTALL_ANSWERS: each ends with |).
    $Answers = $null
    if ($null -ne $env:TPW_INSTALL_ANSWERS) {
        $Answers = New-Object System.Collections.Queue
        $parts = $env:TPW_INSTALL_ANSWERS.Split('|')
        for ($i = 0; $i -lt $parts.Count - 1; $i++) { $Answers.Enqueue($parts[$i]) }
    }

    # One typed line, or $null when there is none (the test hook's answers ran out).
    function Read-Answer {
        if ($null -ne $Answers) {
            if ($Answers.Count -eq 0) { Write-Host ''; return $null }
            $a = [string]$Answers.Dequeue()
            Write-Host $a
            return $a
        }
        return Read-Host
    }

    # The folder a typed line names, as a full path (quotes dropped, %VARS% and a leading ~ expanded, a relative one
    # taken from the current folder, as -Dir), or '' when it is no folder name.
    function ConvertFrom-Answer([string]$text) {
        $t = $text.Trim()
        if ($t.Length -ge 2 -and (($t[0] -eq '"' -and $t[-1] -eq '"') -or ($t[0] -eq "'" -and $t[-1] -eq "'"))) { $t = $t.Substring(1, $t.Length - 2).Trim() }
        $t = [Environment]::ExpandEnvironmentVariables($t)
        if ($t -eq '~' -or $t.StartsWith('~\') -or $t.StartsWith('~/')) { $t = $env:USERPROFILE + $t.Substring(1) }
        if (-not $t) { return '' }
        try {
            return [System.IO.Path]::GetFullPath([System.IO.Path]::Combine((Get-Location -PSProvider FileSystem).ProviderPath, $t)).TrimEnd('\')
        } catch { return '' }
    }

    # Why $path cannot be the install folder, '' when it can (it is then made, empty, so that it is known to be
    # possible), or 'notempty' for a folder that has other files in it and is not an install.
    function Test-ChosenFolder([string]$path) {
        if ($path.Contains(';') -or $path.Contains('%')) { return 'its name has a ; or a %, which the Path cannot hold.' }
        foreach ($f in @($env:ProgramFiles, ${env:ProgramFiles(x86)}, ${env:ProgramFiles(Arm)}, $env:ProgramW6432, $env:SystemRoot)) {
            if (Test-Inside $path $f) { return "it is inside $f, which needs administrator rights. This installer installs for you alone, without them." }
        }
        if (Test-UnsafePath $path) { return 'it is a drive or one of the folders Windows keeps. Type a new folder inside it.' }
        if (Test-Inside $path (Join-Path $env:APPDATA 'STP-TPW Launcher')) { return "it is the launcher's data folder, where your games and saves are kept." }
        if (Test-Path -LiteralPath $path -PathType Leaf) { return 'it is a file.' }
        if ((Test-Path -LiteralPath $path -PathType Container) -and -not (Test-Ours $path) -and
            $null -ne (Get-ChildItem -LiteralPath $path -Force -ErrorAction SilentlyContinue | Select-Object -First 1)) {
            return 'notempty'
        }
        try { [void][System.IO.Directory]::CreateDirectory($path) } catch {
            $e = $_.Exception
            if ($e.InnerException) { $e = $e.InnerException }
            return "the folder could not be made ($(("$($e.Message)" -replace '\s+', ' ').Trim()))."
        }
        return ''
    }

    # Asks where to install, with $default as the first suggestion; the folder chosen, as a full path.
    function Select-InstallFolder([string]$default) {
        $suggest = $default
        $vt = $Ui.Mode -eq 'vt'
        foreach ($n in 1..20) {
            Write-Host ''
            Write-Host "  Install folder: $($C.Cyan)$suggest$($C.Rst)"
            Write-Host '  Press Enter to install there, or type another folder.'
            if ($vt) { Write-Host -NoNewline ($C.Esc + '[?25h') }
            Write-Host -NoNewline "  $($C.Cyan)>$($C.Rst) "
            $answer = Read-Answer
            if ($vt) { Write-Host -NoNewline ($C.Esc + '[?25l') }
            if ($null -eq $answer) { Fail 'No install folder was chosen.' }
            $path = $suggest
            if (-not [string]::IsNullOrWhiteSpace($answer)) { $path = ConvertFrom-Answer $answer }
            if (-not $path) { Write-Host "  $($C.Yellow)That is not a folder name.$($C.Rst)"; continue }
            $why = Test-ChosenFolder $path
            if (-not $why) {
                Write-Host ''
                return $path
            }
            if ($why -eq 'notempty') {
                Write-Host "  $($C.Yellow)$path has other files in it and is not an install, so it is left alone.$($C.Rst)"
                $suggest = Join-Path $path 'STP-TPW-Launcher'
            } else {
                Write-Host "  $($C.Yellow)Not $path`: $why$($C.Rst)"
            }
        }
        Fail 'No install folder was chosen.'
    }

    function Test-Link([string]$path) {
        $item = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
        return ($null -ne $item -and ($item.Attributes -band [System.IO.FileAttributes]::ReparsePoint))
    }

    # Deletes DIR\build-next, DIR\build-prev, DIR\tools\MinGit or DIR\tools\MinGit.tmp and nothing else. This is the
    # only place an install or update deletes a folder (-Uninstall: Remove-OwnEntry, UNINSTALLING).
    function Remove-Own([string]$name) {
        if (@('build-next', 'build-prev', 'tools\MinGit', 'tools\MinGit.tmp') -cnotcontains $name) { Fail "Internal error: this script never deletes `"$name`"." }
        if (Test-UnsafePath $Dir) { Fail "Internal error: refusing to delete inside `"$Dir`"." }
        $target = Join-Path $Dir $name
        if (-not (Test-Path -LiteralPath $target)) { return }
        if (Test-Link $target) { Fail "$target is a link. This script does not delete links. Remove it yourself and run this again." }
        if (-not (Test-Path -LiteralPath $target -PathType Container)) { Fail "$target is not a folder. Remove it yourself and run this again." }
        # cmd's rd copes with deeper paths than Remove-Item does in Windows PowerShell. It is tried again for as long
        # as Move-Folder does: the launcher that asked for a switch may have run from build-prev and closed only just now,
        # and Windows can hold its program for a moment more.
        for ($tries = 1; ; $tries++) {
            & cmd.exe /d /c rd /s /q $target | Out-Null
            if (-not (Test-Path -LiteralPath $target)) { return }
            if ($tries -ge $HeldTries) { break }
            Start-Sleep -Milliseconds 500
        }
        Fail "Couldn't remove $target. Close anything using it and try again."
    }

    # Deletes the games' programs from DIR\build-prev, by their two names, and nothing else there: the launcher's Play makes
    # them (launcher/game_app_win.cpp: copies of tpw_launcher.exe under the game's name), and a game pinned to the taskbar
    # starts one, which opens the launcher beside it. A new build has none until its first Play, and Windows looks for a
    # pinned program that has moved, so the pin could open the old launcher in build-prev. Run after every switch, and when
    # there is nothing to switch; never by -Stage. Never fails the run (a game still running from one keeps it).
    function Remove-OldGames {
        if (Test-UnsafePath $Dir) { return }
        $prev = Join-Path $Dir 'build-prev'
        if (-not (Test-Path -LiteralPath $prev -PathType Container) -or (Test-Link $prev)) { return }
        foreach ($name in @('Sim Theme Park.exe', 'Theme Park World.exe')) {
            $file = Join-Path $prev $name
            if (-not (Test-Path -LiteralPath $file -PathType Leaf) -or (Test-Link $file)) { continue }
            try { Remove-Item -LiteralPath $file -Force -ErrorAction Stop }
            catch { Say "Couldn't remove the old program $file. You can delete it yourself." }
        }
    }

    # The value of $key in a file of key=value lines (install-info.txt in a build folder).
    function Get-Info([string]$file, [string]$key) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { return '' }
        foreach ($line in (Get-Content -LiteralPath $file)) {
            if ($line.StartsWith("$key=")) { return $line.Substring($key.Length + 1).Trim() }
        }
        return ''
    }

    function Write-Text([string]$file, [string]$text) {
        [System.IO.File]::WriteAllText($file, $text, (New-Object System.Text.UTF8Encoding($false)))
    }

    function Read-Channel {
        $file = Join-Path $Dir 'channel.txt'
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { return '' }
        return ([string](Get-Content -LiteralPath $file -TotalCount 1)).Trim()
    }

    function Write-Channel([string]$channel) {
        $tmp = Join-Path $Dir 'channel.txt.tmp'
        try {
            Write-Text $tmp "$channel`n"
            Move-Item -LiteralPath $tmp -Destination (Join-Path $Dir 'channel.txt') -Force -ErrorAction Stop
        } catch { Fail "Couldn't write $(Join-Path $Dir 'channel.txt')." }
    }

    # Windows PowerShell 5.1, which runs the build (devtools\win\build.ps1). A 32-bit window sees the 64-bit one under
    # Sysnative only.
    function Get-WindowsPowerShell {
        $ps = Join-Path $env:SystemRoot 'Sysnative\WindowsPowerShell\v1.0\powershell.exe'
        if (Test-Path -LiteralPath $ps) { return $ps }
        return (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe')
    }

    # ---- 1. this computer

    # The portable Git, DIR\tools\MinGit\cmd\git.exe: fetched now, unless an earlier run fetched the same pinned zip (the
    # .sha256 file beside it says which). The way build.ps1 fetches its tools: into a .tmp folder, checked against the
    # pinned SHA-256, unpacked with tar.exe, moved into place. Returns the git.exe to run.
    function Get-MinGit {
        $tools = Join-Path $Dir 'tools'
        $gitDir = Join-Path $tools 'MinGit'
        $exe = Join-Path $gitDir 'cmd\git.exe'
        $stamp = Join-Path $gitDir '.sha256'
        if ((Test-Path -LiteralPath $exe -PathType Leaf) -and (Test-Path -LiteralPath $stamp -PathType Leaf) -and
            ([System.IO.File]::ReadAllText($stamp).Trim() -eq $MinGit.Sha256)) {
            Info "Git fetched earlier: $gitDir"
            return $exe
        }
        $tmp = Join-Path $tools 'MinGit.tmp'
        $zip = Join-Path $tmp 'download.zip'
        $unpacked = Join-Path $tmp 'x'
        Remove-Own 'tools\MinGit.tmp'
        Remove-Own 'tools\MinGit'
        # DIR is made here already (step 2 makes it otherwise), marked as this script's. The install folder is $Dir: PowerShell
        # variable names ignore case and a called function sees this one's locals, so no local may be named dir (this one is gitDir).
        try {
            [void](New-Item -ItemType Directory -Force -Path $Dir -ErrorAction Stop)
            Write-Text (Join-Path $Dir '.tpw-installer') ''
            [void](New-Item -ItemType Directory -Force -Path $unpacked -ErrorAction Stop)
        } catch { Fail "Couldn't make the folder $tmp." }
        Info "No Git on this PC. Fetching Git (MinGit $($MinGit.Version), about $($MinGit.Size), once) into $gitDir"
        Set-UiActive 'tools' "fetching Git (MinGit $($MinGit.Version), about $($MinGit.Size), once)"
        $curl = Join-Path $env:SystemRoot 'System32\curl.exe'
        $out = & $curl -fsSL --retry 2 -o $zip $MinGit.Url 2>&1 | ForEach-Object { "$_" }
        if ($LASTEXITCODE -ne 0) {
            $detail = "Could not download $($MinGit.Url) (curl exit $LASTEXITCODE). $(($out -join ' ').Trim())"
            Remove-Own 'tools\MinGit.tmp'
            Fail-Network $detail.Trim()
        }
        $sum = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($sum -ne $MinGit.Sha256) {
            Remove-Own 'tools\MinGit.tmp'
            Say 'The download of Git does not match the checksum in this script, so it was deleted.'
            Say "  expected $($MinGit.Sha256)"
            Say "  got      $sum"
            Say 'Run this again. If it fails the same way, the download has changed: report it, do not use it.'
            Fail 'The download of Git did not match its checksum.'
        }
        $tar = Join-Path $env:SystemRoot 'System32\tar.exe'
        & $tar -xf $zip -C $unpacked 2>&1 | Out-Null
        $tarCode = $LASTEXITCODE
        $moved = $false
        if ($tarCode -eq 0) {
            try { Move-Item -LiteralPath $unpacked -Destination $gitDir -ErrorAction Stop; $moved = $true } catch { $moved = $false }
        }
        Remove-Own 'tools\MinGit.tmp'
        if (-not $moved -or -not (Test-Path -LiteralPath $exe -PathType Leaf)) {
            Remove-Own 'tools\MinGit'
            Fail "Couldn't unpack the download of Git (tar exit $tarCode). Run this again."
        }
        Write-Text $stamp $MinGit.Sha256
        Info "Fetched Git: MinGit $($MinGit.Version) from $($MinGit.Url); its SHA-256 checksum matched"
        Set-UiDone 'tools' "Windows PowerShell found; Git $($MinGit.Version) fetched into tools\MinGit"
        $St.GitFetched = $true
        return $exe
    }

    function Test-Computer {
        if ($env:OS -ne 'Windows_NT') {
            Say 'This installer is for Windows. On a Mac, use install.sh (see the README).'
            Fail 'This installer is for Windows only.'
        }
        if (-not [Environment]::Is64BitOperatingSystem) { Fail 'This needs 64-bit Windows 10 or 11.' }
        $os = [Environment]::OSVersion.Version
        Info "Windows $($os.Major).$($os.Minor) build $($os.Build), $env:PROCESSOR_ARCHITECTURE"

        $missing = @()
        $how = @()
        # curl.exe and tar.exe (the build's downloads) came with Windows 10 version 1803, build 17134.
        if ($os.Major -lt 10 -or $os.Build -lt 17134) {
            $missing += 'Windows 10 version 1803 or newer'
            $how += 'Windows 10 version 1803 or newer, or Windows 11: update Windows (Settings, Windows Update).'
        } else {
            foreach ($tool in @('curl.exe', 'tar.exe')) {
                if (-not (Test-Path -LiteralPath (Join-Path $env:SystemRoot "System32\$tool"))) {
                    $missing += $tool
                    $how += "${tool}: part of Windows 10 version 1803 and newer. Update Windows (Settings, Windows Update)."
                }
            }
        }
        if (-not (Test-Path -LiteralPath (Get-WindowsPowerShell))) {
            $missing += 'Windows PowerShell'
            $how += 'Windows PowerShell: part of Windows 10 and 11. This Windows has it removed; it cannot build the launcher.'
        }
        if ($missing.Count) {
            $Ui.FailText = "not installed: $($missing -join ', ')"
            Say "Missing: $($missing -join ', ')."
            foreach ($h in $how) { Say "  $h" }
            Say 'Then run this command again. Nothing was changed.'
            Fail "Missing: $($missing -join ', '). See the lines above for how to get it, then run this again."
        }
        # Estimates (the README says 2.5 GB for a clone and its build): the source is about 150 MB and a build folder
        # with its tools (the compiler is the biggest) about 2 GB. An update makes a second build folder beside the one
        # in use, and the old build-prev goes only at the switch.
        try {
            $probe = $Dir
            while (-not (Test-Path -LiteralPath $probe) -and (Split-Path $probe)) { $probe = Split-Path $probe }
            $drive = New-Object System.IO.DriveInfo([System.IO.Path]::GetPathRoot($probe))
            $freeMB = [int64]($drive.AvailableFreeSpace / 1MB)
            $needGB = 3
            if (Test-Path -LiteralPath (Join-Path $Dir 'build')) { $needGB = 5 }
            if ($freeMB -lt $needGB * 1000) {
                Say "There is only $freeMB MB free where $Dir goes. This needs about $needGB GB free."
                Say 'Nothing was changed.'
                Fail "Not enough free space on the disk (about $needGB GB are needed)."
            }
        } catch {
            if ($St.Done) { throw }   # the Fail above; any other error only means the free space is unknown
        }

        # Git: the one on the PATH, or else the portable one in DIR\tools\MinGit, fetched now when it is not there
        # (nothing is installed; see SAFETY). With TPW_INSTALL_STUB nothing is cloned, but Git is still looked for and
        # fetched when missing, so that the installer's CI tests the fetch with the stub.
        if ($null -ne (Get-Command git.exe -CommandType Application -ErrorAction SilentlyContinue)) {
            $St.Git = 'git.exe'
            $gitVersion = (& git.exe --version 2>$null | Out-String).Trim()
            Info "Git: $gitVersion"
        } else {
            $St.Git = Get-MinGit
            $gitVersion = (& $St.Git --version 2>$null | Out-String).Trim()
            if ($LASTEXITCODE -ne 0 -or -not $gitVersion) {
                Fail "The fetched Git in $(Join-Path $Dir 'tools\MinGit') does not run. Delete that folder and run this again."
            }
            Info "Git: $gitVersion (MinGit, in $(Join-Path $Dir 'tools\MinGit'); nothing is installed on the PC)"
        }
    }

    # ---- 2. the downloads

    # Which release or commit to install. Sets $St.Tag (stable only) and checks GitHub answers, before anything is
    # made.
    function Select-Target {
        if ($St.Channel -eq 'dev') {
            $St.Tag = ''
            $out = & $St.Git @GitCfg ls-remote $Repo refs/heads/main 2>&1 | ForEach-Object { "$_" }
            if ($LASTEXITCODE -ne 0) { Fail-Network ($out -join "`n") }
            if (-not $out) { Fail 'The repository has no main branch.' }
            return
        }
        $out = & $St.Git @GitCfg ls-remote --tags --refs $Repo 2>&1 | ForEach-Object { "$_" }
        if ($LASTEXITCODE -ne 0) { Fail-Network ($out -join "`n") }
        # Releases are the tags vX.Y.Z. The highest by number, not by letters (v0.0.10 comes after v0.0.9).
        $versions = @()
        foreach ($line in $out) {
            if ($line -match 'refs/tags/v(\d+)\.(\d+)\.(\d+)$') { $versions += [version]"$($Matches[1]).$($Matches[2]).$($Matches[3])" }
        }
        if ($versions.Count -eq 0) {
            if ($St.Channel -eq 'stable' -and (Read-Channel) -eq 'dev') {
                # a dev install, run without -Dev before any release exists: it stays on main, and that is no bug
                $old = Get-Info (Join-Path $Dir 'build\install-info.txt') 'version'
                if (-not $old) { $old = 'unknown' }
                Set-UiWarn 'installed' "this install follows main ($old); there is no release to switch it to yet"
                Say 'No release has been published yet. This install follows main (the development version); to update it, run:'
                Say '  themepark update -Dev'
                if ($St.GitFetched) { Say "Nothing else was changed (Git was fetched into $(Join-Path $Dir 'tools\MinGit'))." } else { Say 'Nothing was changed.' }
                Fail 'No release has been published yet. This install follows main; run themepark update -Dev to update it.'
            }
            Say 'No release has been published yet, so there is nothing to install by default.'
            Say 'To try the version that is being made (it can have bugs), run this with -Dev:'
            Say '  & ([scriptblock]::Create((irm https://github.com/ThemeParkWorldDecomp/tpw-port/releases/latest/download/install.ps1))) -Dev'
            if ($St.GitFetched) { Say "Nothing else was changed (Git was fetched into $(Join-Path $Dir 'tools\MinGit'))." } else { Say 'Nothing was changed.' }
            Fail 'No release has been published yet. Use -Dev to install the development version.'
        }
        $newest = ($versions | Sort-Object | Select-Object -Last 1)
        $St.Tag = "v$newest"
        Info "Newest release: $newest"
        $Ui.Version = "$newest"
    }

    # Clones or fetches the source and checks out the wanted commit, submodules included. Sets $St.Commit and
    # $St.Version.
    function Get-Source {
        if (Test-Path -LiteralPath (Join-Path $Src '.git')) {
            Invoke-Git -C $Src remote set-url origin $Repo
            if ($LASTEXITCODE -ne 0) { Fail "Couldn't use the source folder $Src." }
        } elseif (Test-Path -LiteralPath $Src) {
            Say "$Src exists but is not a git clone, so this script cannot use it. Move it away and run this again."
            Fail "$Src is in the way. Move it away and run this again."
        } else {
            Info "Downloading the source (a clone of $Repo)"
            Set-UiActive $Ui.Src 'downloading tpw-port'
            # -c on clone keeps the settings in the clone, for every later git command too.
            Invoke-Git clone -c core.autocrlf=false -c core.longpaths=true --no-checkout $Repo $Src
            if ($LASTEXITCODE -ne 0) { Fail-Network 'The download of the source did not finish.' }
        }

        if ($St.Channel -eq 'dev') {
            Info 'Fetching main'
            Set-UiActive $Ui.Src 'fetching main'
            Invoke-Git -C $Src fetch --force --no-tags origin '+refs/heads/main:refs/remotes/origin/main'
            if ($LASTEXITCODE -ne 0) { Fail-Network 'The download of the source did not finish.' }
            $ref = 'refs/remotes/origin/main'
        } else {
            Info "Fetching $($St.Tag)"
            Set-UiActive $Ui.Src "fetching $($St.Tag)"
            Invoke-Git -C $Src fetch --force --no-tags origin "+refs/tags/$($St.Tag):refs/tags/$($St.Tag)"
            if ($LASTEXITCODE -ne 0) { Fail-Network 'The download of the source did not finish.' }
            $ref = "refs/tags/$($St.Tag)"
        }
        $commit = (& $St.Git @GitCfg -C $Src rev-parse --verify "$ref^{commit}" 2>$null | Out-String).Trim()
        if ($LASTEXITCODE -ne 0 -or -not $commit) { Fail "The source has no $ref." }
        $St.Commit = $commit
        # The view's title names the version as soon as the commit is known (the checkout and the submodules take a
        # while); $St.Version itself is read from the checkout below, and a version that does not parse is left to
        # that check.
        if ($Ui.Mode -ne 'plain') {
            $early = ''
            try { $early = ([string](& $St.Git @GitCfg -C $Src show "${commit}:launcher/VERSION.txt" 2>$null | Select-Object -First 1)).Trim() } catch {}
            if ($early -match '^\d+\.\d+\.\d+(-dev)?$') { $Ui.Version = $early }
        }

        # The source is this script's own. A change somebody made in it would be lost by the checkout: stop instead. A
        # clone not checked out yet has no index (and git would call every file deleted). Submodules are left out of the
        # check: they differ from the pinned commits between a checkout and their update.
        # A checkout that was ended half way (a kill, a power cut) left files of both versions and git's lock behind, and
        # the marker says so: those are not somebody's changes, and the checkout is made again over them.
        $marker = Join-Path $Src '.git\tpw-checkout'
        $afresh = @()
        if (Test-Path -LiteralPath $marker) {
            Info 'The last update was ended while it unpacked the source: unpacking it again'
            Get-ChildItem -LiteralPath (Join-Path $Src '.git') -Filter 'index.lock' -Recurse -Force -File -ErrorAction SilentlyContinue |
                Remove-Item -Force -ErrorAction SilentlyContinue
            $afresh = @('-f')
        } elseif (Test-Path -LiteralPath (Join-Path $Src '.git\index')) {
            $changes = (& $St.Git @GitCfg -C $Src status --porcelain --ignore-submodules=all 2>$null | Out-String).Trim()
            if ($changes) {
                Say "$Src has changes that this script did not make, and switching versions would overwrite them."
                Say 'Move that folder away (or the changes out of it) and run this again.'
                Fail "The source folder has changes of its own: $Src"
            }
        }
        try { [System.IO.File]::WriteAllText($marker, '') } catch { Fail "Couldn't write in the source folder $Src." }
        Invoke-Git -C $Src checkout -q @afresh --detach $commit
        if ($LASTEXITCODE -ne 0) { Fail "Couldn't switch the source to $commit." }
        Invoke-Git -C $Src submodule sync -q --recursive
        if ($LASTEXITCODE -ne 0) { Fail "Couldn't read the source's submodules." }
        Info 'Downloading the submodules'
        Set-UiActive $Ui.Src 'downloading the submodules'
        Invoke-Git -C $Src submodule update --init --recursive --force
        if ($LASTEXITCODE -ne 0) { Fail-Network 'The download of the submodules did not finish.' }
        Remove-Item -LiteralPath $marker -Force -ErrorAction SilentlyContinue

        $versionFile = Join-Path $Src 'launcher\VERSION.txt'
        $version = ''
        if (Test-Path -LiteralPath $versionFile) { $version = ([string](Get-Content -LiteralPath $versionFile -TotalCount 1)).Trim() }
        if ($version -notmatch '^\d+\.\d+\.\d+(-dev)?$') { Fail 'The source does not name its version (launcher\VERSION.txt).' }
        # A release names its version in its tag too, and release.yml refuses a tag that does not match.
        if ($St.Channel -eq 'stable' -and "v$version" -ne $St.Tag) {
            Fail "The release $($St.Tag) says it is version $version. Not installing it."
        }
        $St.Version = $version
        Info "Source: $commit (version $version)"
        $Ui.Version = $version
    }

    # Makes an empty DIR\build-next and copies in the tools the build in use fetched (build.ps1 keeps each with its
    # checksum and fetches it again only when the pin changed).
    function New-Next {
        Remove-Own 'build-next'
        [void](New-Item -ItemType Directory -Force -Path $Next)
        $oldTools = Join-Path $Dir 'build\tools'
        if (Test-Path -LiteralPath $oldTools) {
            Info 'Copying the build tools of the launcher in use'
            Set-UiActive $Ui.Src 'copying the build tools of the launcher in use'
            & robocopy.exe $oldTools (Join-Path $Next 'tools') /E /NFL /NDL /NJH /NJS /NP | Out-Null
            if ($LASTEXITCODE -ge 8) { Say 'Copying them did not work; the build fetches them again.' }
            if ($Ui.Mode -ne 'plain') { Set-UiDone $Ui.Src $Ui.Got }   # the row gets its text back
        }
    }

    # ---- 3. the build

    # What the output of git and of the build may keep in DIR\last-build.log (the screen shows it as it is): nothing that
    # names the player or the PC. The rules are those of platform\log_scrub.h, whose head says what becomes what and what
    # stays: the profile folders %USERPROFILE%, a moved APPDATA, TEMP or OneDrive its variable, network folders
    # \\<computer>\<volume>, the account's and the person's name <user>, the PC's <computer>, addresses, numbers, accounts
    # and secrets. A name that is an ordinary word goes only where it is plainly the name. Not here: the folders only a
    # Mac or a Linux has. Scrubbing again changes nothing. Each rule is (a Regex, its replacement), used in this order;
    # devtools\test_install_log_scrub.ps1 tests them.

    # TEXT as a pattern that finds each of its spellings: either separator, once or twice, %XX of a URL, an accent composed
    # or not, as git writes it, in a code page that was not meant, or a ? where a code page has no such letter.
    function Get-LogPattern([string]$text) {
        $out = ''
        $few = ($text -replace '[^A-Za-z0-9]', '').Length -ge 3   # enough of it left to know it by with a ? in it
        foreach ($m in [regex]::Matches($text.Normalize(), '[\\/]+|[\uD800-\uDBFF][\uDC00-\uDFFF]|[\s\S]')) {
            $c = $m.Value
            if ($c -match '^[\\/]') { $out += '(?:[\\/]|%5C|%2F)+'; continue }
            if ($c -match '^[A-Za-z0-9]$') { $out += $c; continue }
            $bytes = [System.Text.Encoding]::UTF8.GetBytes($c)
            $ways = New-Object System.Collections.ArrayList
            [void]$ways.Add([regex]::Escape($c))
            [void]$ways.Add((@($bytes | ForEach-Object { '%{0:X2}' -f $_ }) -join ''))
            if ($bytes.Length -gt 1) {
                [void]$ways.Add([regex]::Escape($c.Normalize([System.Text.NormalizationForm]::FormD)))
                [void]$ways.Add((@($bytes | ForEach-Object { '\\' + [Convert]::ToString([int]$_, 8) }) -join ''))
                foreach ($from in @([System.Text.Encoding]::UTF8, [System.Text.Encoding]::Default)) {
                    foreach ($as in @([Console]::OutputEncoding, [System.Text.Encoding]::Default)) {
                        $seen = $as.GetString($from.GetBytes($c))
                        if ($seen -and $seen -notmatch '[?\uFFFD]') { [void]$ways.Add([regex]::Escape($seen)) }
                    }
                }
                if ($few) { [void]$ways.Add('[?\uFFFD]{1,' + $bytes.Length + '}') }
            }
            $out += '(?:' + (@($ways | Select-Object -Unique) -join '|') + ')'
        }
        return $out
    }

    function Add-LogRule([string]$pattern, [string]$with) {
        $options = [System.Text.RegularExpressions.RegexOptions]::CultureInvariant
        [void]$rules.Add(@((New-Object System.Text.RegularExpressions.Regex($pattern, $options)), $with))
    }

    function Get-LogRules {
        if ($St.LogRules) { return ,$St.LogRules }
        $rules = New-Object System.Collections.ArrayList   # Add-LogRule adds to it
        # the lists of platform\log_scrub.h (devtools\check_log_privacy.py compares them)
        $folders = @('home users user root media volumes run mnt opt usr var tmp temp bin lib lib64 etc srv local share shared public system library applications windows games game data init logs saves mods music sound movies downloads documents desktop steam wine src source build include tools test backup disk drive'.Split(' ')) + 'program files'
        $ordinary = 'user users player owner guest admin administrator account computer laptop office home work personal private public share shared local system desktop documents downloads library applications media volumes disk drive backup folder file files path root data temp test tests tool tools source build include release debug dev main master version code game games launcher theme park world sim sam gold ride rides mod mods save saves log logs music sound audio video movie movies font fonts language english german french spanish italian dutch swedish united kingdom states steam wine deck linux ubuntu debian fedora arch mac macos windows win apple intel nvidia radeon amd mesa vulkan opengl metal microsoft dell the and for from with not will may can don per yes off none true false new old real full long short little part list line page text frame case max min mark major count total size space price power value val len time date day days screen display window mouse key keys device driver card memory process thread module server client host name names online network open read write play exit error failed skip update install installer import export edition settings setting resolution unknown default trying think those shadow art black white green brown gray grey red blue van von der den del los las volume secret email'.Split(' ')
        $noHost = 'localhost localdomain local host computer desktop laptop server macbook imac windows unknown default user admin linux ubuntu debian fedora arch archlinux steamdeck bazzite nobara manjaro mint raspberrypi workgroup launcher game'.Split(' ')

        # who and what this is
        $homes = @($env:USERPROFILE, "$env:HOMEDRIVE$env:HOMEPATH", $env:HOMESHARE)
        $users = @($env:USERNAME, [Environment]::UserName)
        $person = $env:TPW_INSTALL_PERSON
        if (-not $person) {
            $key = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\LogonUI'
            try { $person = [string](Get-ItemProperty -LiteralPath $key -ErrorAction Stop).LastLoggedOnDisplayName } catch {}
        }
        $users += $person
        if ($person) { $users += @($person -split '[\s,()]+' | Where-Object { $_.Length -ge 3 }) }
        $hosts = @($env:COMPUTERNAME, $env:USERDOMAIN, $env:USERDNSDOMAIN)
        try { $hosts += [System.Net.Dns]::GetHostName() } catch {}
        $hosts += @($hosts | Where-Object { $_ } | ForEach-Object { $_.Split('.')[0] })
        $roots = @{}
        foreach ($path in $homes) {
            $path = "$path".TrimEnd('\', '/')
            if ($path.Length -lt 4) { continue }
            $roots[$path] = '%USERPROFILE%'
            $users += $path.Split('\/'.ToCharArray())[-1]
        }
        try {   # the other accounts' folders, whose names may hold spaces
            $beside = [System.IO.Path]::GetDirectoryName("$env:USERPROFILE".TrimEnd('\', '/'))
            if ($beside -and $beside.Length -gt 3) {
                foreach ($path in [System.IO.Directory]::GetDirectories($beside)) {
                    if ([System.IO.Path]::GetFileName($path) -notmatch '^(?:Public|Default|Default User|All Users|\..*)$') { $roots[$path] = '%USERPROFILE%' }
                }
            }
        } catch {}
        $moved = @(@($env:APPDATA, '%APPDATA%'), @($env:LOCALAPPDATA, '%LOCALAPPDATA%'), @($env:TEMP, '%TEMP%'), @($env:TMP, '%TEMP%'),
            @($env:OneDrive, '%OneDrive%'), @($env:OneDriveConsumer, '%OneDrive%'), @($env:OneDriveCommercial, '%OneDrive%'))
        foreach ($one in $moved) {
            $path = "$($one[0])".TrimEnd('\', '/')
            if ($path.Length -lt 4) { continue }
            if ($path -match '^[A-Za-z]:[\\/]Users[\\/]([^\\/]+)') {
                $short = $Matches[1]
                if ($short -match '~\d+$') { $users += $short }   # the profile's short name
                continue
            }
            $inside = $false
            foreach ($known in $homes) {
                $known = "$known".TrimEnd('\', '/')
                if ($known.Length -ge 4 -and "$path\".StartsWith("$known\", [StringComparison]::OrdinalIgnoreCase)) { $inside = $true }
            }
            if (-not $inside -and -not $roots.ContainsKey($path)) { $roots[$path] = $one[1] }
        }

        # the pieces of the patterns
        $sep = '(?:[\\/]|%5C|%2F)+'
        $after = '(?<=%[0-9A-F]{2})|(?<=\\[nrt])|(?<=\x1b\[[\d;]{0,9}m)'                     # what is before is no letter of a word
        $option = '(?<=(?:^|[\s"''=(])-{1,2}[A-Za-z]{1,11})'                                 # -IC:\x
        $drive = '(?:(?<![\w-])|' + $option.Replace('-{1,2}', '[/-]') + '|' + $after + ')'      # a drive's letter may stand here
        $start = '(?:(?<![\w./\\~%>-])|' + $option + '|' + $after + '|(?<=file://[\w.-]{0,63}))(?!(?<=file:)/)(?!(?<=file:/)/)'
        $end = '(?![\w-]|\.[\w-])'
        $letter = '(?:[^\\/\s"''<>|:*?,;()\[\]{}%]|%(?!5C|2F|22|3[ACEF]|7C)[0-9A-F]{2}|(?<=\w)''(?=[A-Za-z]))'
        $word = '(?: (?![-.])[\w.''-]+)'
        $name = '(?:' + $letter + '*(?!\.)' + $letter + $word + '{1,3}(?=' + $sep + ')|' + $letter + '*(?!\.)' + $letter + ')'   # a folder's
        $quoted = '(?<=["''][^"'']{0,400})[^\\/"''<>|:*?%\r\n]+(?=' + $sep + '|["''])'                                           # and in quotes
        $anyone = '(?!(?:Public|Default|Shared|All|All Users|Default User)(?:' + $sep + '|$|[\s"''<>]))(?:' + $quoted + '|' + $name + ')'

        foreach ($path in @($roots.Keys | Sort-Object -Property Length -Descending)) {
            $before = $drive
            if ($path -match '^[\\/]') { $before = $start }
            Add-LogRule ('(?i)' + $before + (Get-LogPattern $path) + $end) $roots[$path]
        }
        $users = @($users | Where-Object { $_ } | Select-Object -Unique | Sort-Object -Property Length -Descending)
        $known = @($users | ForEach-Object { ,@($_, (Get-LogPattern $_)) })
        foreach ($user in $known) {
            Add-LogRule ('(?i)(?<![\w-])(username|user name|user|login|logname|owner|account)(["'']?[ \t]{0,4}[=:][ \t]{0,4}["'']?)' + $user[1] + $end) '${1}${2}<user>'
        }
        # any account's profile folder, where a path begins and below other folders
        Add-LogRule ('(?i)' + $drive + '[A-Z](?::|%3A)' + $sep + '(?:Users|Documents and Settings)' + $sep + $anyone) '%USERPROFILE%'
        Add-LogRule ('(?i)' + $start + '(?=\\|%5C)' + $sep + 'Users' + $sep + $anyone) '%USERPROFILE%'
        Add-LogRule ('(?i)' + $start + $sep + '(?:Users|home)' + $sep + $anyone) '~'
        Add-LogRule ('(?i)(' + $sep + 'Users' + $sep + ')' + $anyone) '${1}<user>'
        Add-LogRule ('(?i)((?:/var|/export|/usr|\\\\wsl[.$][^\\/]*[\\/]+[^\\/]+)' + $sep + 'home' + $sep + ')' + $anyone) '${1}<user>'
        # network folders, a company's OneDrive, a disk's number
        Add-LogRule ('(?i)' + $start + '(?<!(?<!\w)[A-Z]:)(?<!:(?=/))((?:\\\\){1,4}|//|\\/\\/|%5C%5C)((?:\?' + $sep + 'UNC' + $sep + ')?)(?!wsl\$|wsl\.localhost)\w[\w.$-]*' + $sep + $name) '${1}${2}<computer>\<volume>'
        Add-LogRule '(?i)(?<=[\\/]|%5C|%2F)OneDrive(?: |%20)*-(?:(?!%5C|%2F)[^\\/"''\x00-\x1f])*' 'OneDrive'
        Add-LogRule '(?i)(volume\{)[0-9a-f-]+(?=\})' '${1}<id>'
        # numbers
        Add-LogRule '(?i)(?<![\w-])S-1-5-21-\d+-\d+-\d+(?:-\d+)?' '<sid>'
        Add-LogRule '(?i)(?<![\w:-])[0-9a-f]{2}([:-])[0-9a-f]{2}(?:\1[0-9a-f]{2}){4}(?![0-9a-f]|[:-][0-9a-f])' '<mac>'
        $part = '(?:25[0-5]|2[0-4]\d|[01]?\d?\d)'
        Add-LogRule ('(?<![A-Za-z0-9.-])(?!127\.)(?!0\.0\.0\.0(?!\d))(?:' + $part + '\.){3}' + $part + '(?!\d|\.\d)') '<ip>'
        $group = '[0-9a-f]{1,4}'
        $six = '(?:' + $group + '(?::' + $group + '){7}|' + $group + '(?::' + $group + '){0,5}::' + $group + '(?::' + $group + '){0,5}|::' + $group + '(?::' + $group + '){1,6}|' + $group + '(?::' + $group + '){1,6}::)'
        Add-LogRule ('(?i)(?<![\w:.-])(?=[a-f:]*\d)' + $six + '(?:%[\w-]+)?(?![\w:]*\w|\.\w)') '<ip>'
        # accounts and secrets
        Add-LogRule '(?<=://)[^\s/\\@"<]+(?=@)' '<user>'
        Add-LogRule '(?:gh[pousr]|github_pat)_[A-Za-z0-9_]{16,}' '<secret>'
        $keys = @(
            @('password|passwd|passphrase|token|secret|api[_-]?key|access[_-]key|private_key|ses[s]ion[ _-]?id', '<secret>'),
            @('ssid|serial[ _]?number|machine[_-]id|machineguid', '<id>'))
        foreach ($key in $keys) {
            $is = '(?i)(?<![^\W_])((?:' + $key[0] + ')\\?["'']? {0,4}[=:] {0,4}'
            Add-LogRule ($is + '\\")(?![<*])[^"\\]+') ('${1}' + $key[1])
            Add-LogRule ($is + '")(?![<*])[^"]+') ('${1}' + $key[1])
            Add-LogRule ($is + ''')(?![<*])[^'']+') ('${1}' + $key[1])
            Add-LogRule ($is + ')(?![<*"'']|\\["''])[^\s",;&)}]+') ('${1}' + $key[1])
            Add-LogRule ('(?i)(?<=--)((?:' + $key[0] + ') )(?![<*"''-])[^\s",;&)}]+') ('${1}' + $key[1])
        }
        Add-LogRule '(?i)(?<![^\W_])((?:cookie|authorization)["'']? {0,4}[=:] {0,4}["'']?)(?![<*"'' ])[^"\r\n]+' '${1}<secret>'
        foreach ($variable in @(@('USER|LOGNAME|USERNAME|SUDO_USER', '<user>'), @('HOSTNAME|COMPUTERNAME|USERDOMAIN|USERDNSDOMAIN|USERDOMAIN_ROAMINGPROFILE|LOGONSERVER', '<computer>'))) {
            Add-LogRule ('(?<![\w-])((?:' + $variable[0] + ')=(["'']))(?![<*])(?:(?!\2).)+') ('${1}' + $variable[1])
            Add-LogRule ('(?<![\w-])((?:' + $variable[0] + ')=)(?![<*"''])[^\s",;&)}]+') ('${1}' + $variable[1])
        }
        Add-LogRule '(?i)(?<![\w.+-])(?!git(?:@|%40))[\w-][\w.+-]*(?:@|%40)(?!\dx\.)[a-z0-9-]+(?:\.[a-z0-9-]+)*\.[a-z]{2,}(?![\w-])' '<email>'

        # the PC's names, then the player's. A short one that could be a word must have its own case, one of under 4 an @.
        foreach ($pc in @($hosts | Where-Object { $_ -and $noHost -notcontains $_ } | Select-Object -Unique | Sort-Object -Property Length -Descending)) {
            $case = ''
            if ($pc.Length -ge 6) { $case = '(?i)' }
            $before = '(?:(?<![\w-])|' + $after + ')'
            if ($pc.Length -lt 4) { $before = '(?<=@)' }
            Add-LogRule ($case + $before + (Get-LogPattern $pc) + '(?![\w-])') '<computer>'
        }
        foreach ($user in $known) {
            $text = $user[0]
            $is = '(?i:' + $user[1] + ')'
            $isFolder = $text.Length -ge 2 -and $folders -notcontains $text
            if ($text.Length -ge 3 -and $text -match '\D' -and $isFolder -and $ordinary -notcontains $text) {
                if ($text -notmatch '[\x00-\x7f]') { Add-LogRule $is '<user>'; continue }   # (a script that may write no spaces)
                Add-LogRule ('(?:(?<!\p{L})|(?<=\p{Ll})(?=\p{Lu})|' + $after + ')' + $is + '(?:(?!\p{L})|(?<=\p{Ll})(?=\p{Lu})|(?=[sS](?!\p{L})))') '<user>'
                continue
            }
            Add-LogRule ('(?<![\w.-])' + $is + '(?=(?:@|%40)(?:[A-Za-z<]|\d+\.\d+\.))') '<user>'
            if (-not $isFolder) { continue }
            $root = '(?:(?<!\w)[A-Za-z]:|%\w+%|(?<![\w~])~|(?<![\w./\\])\.{1,2}|(?<![\w./\\~%>-])(?=[\\/]))'
            Add-LogRule ($is + '(?=' + $sep + ')(?<=' + $root + '(?:[\\/]+[^\\/"|*?\r\n]+)*[\\/]+' + $is + ')') '<user>'
            Add-LogRule ($is + $end + '(?<=' + $root + '(?:[\\/]+[^\\/\s"|*?]+)*[\\/]+' + $is + ')(?<![\s"''(=]/' + $is + ')') '<user>'
            Add-LogRule ('(?<=%5C|%2F|%5c|%2f)' + $is + $end) '<user>'
        }
        $St.LogRules = $rules
        return ,$rules
    }

    function ConvertTo-LogLine([string]$line, $rules) {
        $line = $line.Replace("$([char]0)", '')   # UTF-16 printed as bytes
        foreach ($rule in $rules) { $line = $rule[0].Replace($line, $rule[1]) }
        return $line
    }

    # The maintainers' test of the rules: each line of the file TPW_INSTALL_SCRUB (UTF-8) as the log would have it, in the
    # file of that name with .out after it.
    function Invoke-ScrubTest {
        $utf8 = New-Object System.Text.UTF8Encoding($false)
        $rules = Get-LogRules
        $lines = @([System.IO.File]::ReadAllLines($env:TPW_INSTALL_SCRUB, $utf8) | ForEach-Object { ConvertTo-LogLine $_ $rules })
        [System.IO.File]::WriteAllLines("$env:TPW_INSTALL_SCRUB.out", [string[]]$lines, $utf8)
    }

    # devtools\win\build.ps1, its output on the screen (plain mode) or in the build's row (the progress view), and in
    # DIR\last-build.log either way. TOOLS=fetch: the pinned tools, the same as the release builds, whatever this PC's
    # PATH has. Its exit codes: 0 done, 10 no curl.exe or tar.exe, 20 a download failed, 21 a download did not match its
    # checksum, 22 unpacking failed, 30 configure, 40 build, 45 a DLL.
    function Invoke-Build {
        $buildPs1 = Join-Path $Src 'devtools\win\build.ps1'
        $rules = Get-LogRules
        # the progress view's log holds the downloads' output too; the build's goes after it
        $writer = New-Object System.IO.StreamWriter($Log, ($Ui.Mode -ne 'plain'), (New-Object System.Text.UTF8Encoding($false)))
        $St.LogStarted = $true
        # CI=1: build.ps1 downloads without a progress bar, which would be one long line here.
        $oldCI = $env:CI
        $env:CI = '1'
        $Ui.BuildStart = Get-Date
        $Ui.BuildT0 = $null
        $Ui.Pct = $null
        $Ui.File = ''
        $Ui.Stage = 0
        $Ui.Words = ''
        if ($Ui.Mode -ne 'plain') { Set-UiActive 'build' (Format-UiBuild) }
        try {
            & (Get-WindowsPowerShell) -NoLogo -NoProfile -ExecutionPolicy Bypass -File $buildPs1 "BUILD=$Next" 'TOOLS=fetch' 2>&1 | ForEach-Object {
                if ($_ -is [System.Management.Automation.ErrorRecord]) { $line = $_.Exception.Message } else { $line = "$_" }
                if ($Ui.Mode -eq 'plain') { Write-Host $line } else { Update-UiBuild $line }
                $writer.WriteLine((ConvertTo-LogLine $line $rules))
            }
            $code = $LASTEXITCODE
        } finally {
            $writer.Close()
            $env:CI = $oldCI
        }
        $spent = Format-Duration (Get-Elapsed $Ui.BuildStart)
        if ($code -eq 0) {
            Set-UiDone 'build' "done in $spent"
            return
        }
        if ($code -eq 20) { Fail-Network 'A download of the build tools did not finish.' }
        if ($Ui.Mode -ne 'plain') {
            Close-Ui 'fail' "failed after $spent"
            if (Test-Path -LiteralPath (Join-Path $Dir 'build\tpw_launcher.exe')) {
                Write-Host ''
                Write-Host "  The launcher in use ($(Get-Info (Join-Path $Dir 'build\install-info.txt') 'version')) is untouched and still works."
            }
            Write-UiLogTail
            $Ui.FailDone = $true
        }
        Info "The build failed (build.ps1 exit $code). Its output is above and in $Log."
        Info "The launcher in use ($(Join-Path $Dir 'build')) was not changed."
        if ($code -eq 21) { Fail 'A download of the build tools did not match its checksum. The launcher in use was not changed.' }
        Fail "The build failed. The launcher in use was not changed. The output is in $Log."
    }

    # ---- 4. the check

    # The first line of a launcher's --version ("STP/TPW Launcher v0.1.0"). The launcher has no console, so its output
    # goes through a file, in the build folder.
    function Get-VersionLine([string]$folder) {
        $exe = Join-Path $folder 'tpw_launcher.exe'
        $out = Join-Path $folder 'version-check.txt'
        if (-not (Test-Path -LiteralPath $exe)) { return '' }
        try {
            $p = Start-Process -FilePath $exe -ArgumentList '--version' -WorkingDirectory $folder -NoNewWindow -PassThru `
                -RedirectStandardOutput $out -ErrorAction Stop
            $null = $p.Handle
            if (-not $p.WaitForExit(60000)) { try { $p.Kill() } catch {}; return '' }
        } catch { return '' }
        if (-not (Test-Path -LiteralPath $out)) { return '' }
        $first = ([string](Get-Content -LiteralPath $out -TotalCount 1)).Trim()
        Remove-Item -LiteralPath $out -Force -ErrorAction SilentlyContinue
        return $first
    }

    function Test-Next {
        if (-not (Test-Path -LiteralPath (Join-Path $Next 'tpw_launcher.exe'))) {
            Fail 'The build finished but made no tpw_launcher.exe. The launcher in use was not changed.'
        }
        $first = Get-VersionLine $Next
        if (-not $first.EndsWith(" v$($St.Version)")) {
            Say "The new launcher says `"$first`", not version $($St.Version)."
            Fail "The new launcher did not answer with version $($St.Version). The launcher in use was not changed."
        }
        Info $first
        try {
            Write-Text (Join-Path $Next 'install-info.txt') "version=$($St.Version)`nchannel=$($St.Channel)`ncommit=$($St.Commit)`n"
        } catch { Fail "Couldn't write $(Join-Path $Next 'install-info.txt')." }
    }

    # ---- 5. the switch

    # The process numbers of the launchers that run from these folders.
    function Get-Launchers([string[]]$folders) {
        Get-Process -Name tpw_launcher -ErrorAction SilentlyContinue | Where-Object {
            $exe = $_.Path
            $exe -and @($folders | Where-Object { Test-Inside $exe $_ }).Count
        } | ForEach-Object { $_.Id }
    }

    # Moves a folder, trying again for half a minute: Windows refuses while a virus scan or the search indexer still has a
    # file in it open. Windows on ARM does so itself: its service for Intel programs (XtaCache) has the launcher's file
    # open while it runs and for up to a second after it, so there the first try is refused nearly every time, and a
    # second launcher that runs from the folder keeps it in place until it is closed (elsewhere the folder moves under
    # it), which is not waited for. The whole folder moves or nothing does. Move-Item is not used: when Windows says
    # "access denied" it goes on file by file without a word, and when a file is refused then too, half the folder is at
    # the new place and the next try puts the rest inside that: a build without a launcher.
    function Move-Folder([string]$from, [string]$to) {
        $tries = 0
        while ($true) {
            try { [System.IO.Directory]::Move($from, $to); return }
            catch {
                $tries++
                if ($tries -ge $HeldTries -or ($tries -ge 10 -and @(Get-Launchers $from).Count)) { Say "Windows said: $($_.Exception.GetBaseException().Message)"; throw }
                Start-Sleep -Milliseconds 500
            }
        }
    }

    function Switch-Build {
        $info = Join-Path $Next 'install-info.txt'
        if (-not (Test-Path -LiteralPath $info)) { Fail "There is no finished new build in $Next to switch to." }
        $newVersion = Get-Info $info 'version'
        $newChannel = Get-Info $info 'channel'
        if ($newChannel -ne 'stable' -and $newChannel -ne 'dev') { Fail "$info names no channel. Nothing was switched." }
        $first = Get-VersionLine $Next
        if (-not $first.EndsWith(" v$newVersion")) {
            Fail "The new build in $Next does not answer with version $newVersion. Nothing was switched."
        }
        $build = Join-Path $Dir 'build'
        $prev = Join-Path $Dir 'build-prev'
        if ((Test-Path -LiteralPath $build) -and ((Test-Link $build) -or -not (Test-Path -LiteralPath $build -PathType Container))) {
            Fail "$build is not a folder. Nothing was switched."
        }
        Remove-Own 'build-prev'
        $hadBuild = $false
        if (Test-Path -LiteralPath $build) {
            try { Move-Folder $build $prev }
            catch {
                if (@(Get-Launchers $build).Count) { Fail 'Another STP/TPW Launcher is open. Close it and try again. Nothing was switched.' }
                Fail "Couldn't move the old launcher aside. Close it and try again. Nothing was switched."
            }
            $hadBuild = $true
        }
        try { Move-Folder $Next $build }
        catch {
            if ($hadBuild) { try { Move-Folder $prev $build } catch {} }
            Fail "Couldn't move the new launcher into place. The old one was put back."
        }
        Write-Channel $newChannel
        Remove-Item -LiteralPath (Join-Path $Dir 'switch-failed.txt') -Force -ErrorAction SilentlyContinue
        Remove-OldGames
        $St.Version = $newVersion
        if ($hadBuild) {
            Info "Switched to version $newVersion. The one before is kept in $prev."
            Set-UiDone 'swap' "switched to $newVersion; the one before is kept in build-prev"
        } else {
            Info "Installed version $newVersion."
            if ((Get-UiState 'swap') -eq 'active') { Set-UiDone 'swap' "installed version $newVersion" }
        }
    }

    function Start-Launcher {
        $exe = Join-Path $Dir 'build\tpw_launcher.exe'
        Info "Starting $exe"
        Set-UiActive 'start' 'opening the launcher'
        try {
            Start-Process -FilePath $exe -WorkingDirectory $Dir -ErrorAction Stop | Out-Null
            Set-UiDone 'start' 'the launcher is open'
        } catch {
            Say "Couldn't start the launcher. Start it yourself: $exe"
            Set-UiWarn 'start' 'the launcher did not start (see below)'
        }
    }

    # ---- the test build (TPW_INSTALL_STUB=1, for the installer's CI only)

    # Instead of the build: a stand-in tpw_launcher.exe, compiled with the C# compiler of the .NET Framework that comes
    # with Windows. Like the real one it has no console and answers --version; run from DIR\build (by themepark), it adds
    # a line to DIR\stub-launch.txt, so a test can see that themepark started it.
    function New-StubLauncher {
        [void](New-Item -ItemType Directory -Force -Path $Next)
        Info 'Test build: a stand-in launcher.'
        Set-UiActive 'build' 'a test build: a stand-in launcher'
        $csc = @('FrameworkArm64', 'Framework64', 'Framework') |
            ForEach-Object { Join-Path $env:SystemRoot "Microsoft.NET\$_\v4.0.30319\csc.exe" } |
            Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
        if (-not $csc) { Fail 'Test build: there is no C# compiler (csc.exe) of the .NET Framework.' }
        $v = $St.Version
        $source = Join-Path $Next 'stub.cs'
        Write-Text $source @"
using System;
using System.IO;
static class Stub {
    static int Main(string[] args) {
        if (args.Length > 0 && args[0] == "--version") { Console.WriteLine("STP/TPW Launcher v$v"); Console.WriteLine("build: stub"); }
        if (args.Length > 0 && args[0] == "--write-icon") return 1;   // the icon is the real launcher's: the shortcut shows the program's own
        string here = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
        if (Path.GetFileName(here) == "build") {
            // Two can write at once (the install's start and the --version check right after it): the file opens for
            // one writer at a time, so the other waits for it, 30 seconds at most, and its line is never lost.
            string log = Path.Combine(Path.GetDirectoryName(here), "stub-launch.txt");
            string line = "STP/TPW Launcher v$v args=" + string.Join(" ", args) + " cwd=" + Environment.CurrentDirectory + "\r\n";
            for (int i = 0; ; i++) {
                try { File.AppendAllText(log, line); break; }
                catch (IOException) { if (i >= 300) throw; System.Threading.Thread.Sleep(100); }
            }
        }
        return 0;
    }
}
"@
        if ($Ui.Mode -eq 'plain') {
            & $csc /nologo /target:winexe "/out:$(Join-Path $Next 'tpw_launcher.exe')" $source | Out-Host
        } else {
            & $csc /nologo /target:winexe "/out:$(Join-Path $Next 'tpw_launcher.exe')" $source | Out-Null
        }
        if ($LASTEXITCODE -ne 0) { Fail 'Test build: the stand-in launcher did not compile.' }
        Remove-Item -LiteralPath $source -Force -ErrorAction SilentlyContinue
        Set-UiDone 'build' 'a stand-in launcher (test build)'
    }

    # ---- the themepark command

    $CmdMark = 'tpw-port installer: the themepark command'

    # Writes DIR\bin\themepark.cmd (looked at again at every install and switch: it is this script's, in DIR). It finds the
    # install from its own place (%~dp0), so it holds no path. No ( ) blocks: a ) in the folder's name would end one.
    function Write-Command {
        $cmd = Join-Path $Dir 'bin\themepark.cmd'
        if ((Test-Path -LiteralPath $cmd) -and -not (Select-String -LiteralPath $cmd -SimpleMatch $CmdMark -Quiet)) {
            Say "$cmd was not made by this installer, so it is left alone."
            return $false
        }
        $text = (@(
            '@echo off',
            "rem $CmdMark",
            'rem The STP/TPW Launcher of this install (the folder above this one), from any folder:',
            'rem   themepark             opens the launcher and returns at once',
            'rem   themepark update      updates this install to the newest release (themepark update -Dev: to main) in this',
            'rem                         window, by running the installer that came with it (source\install.ps1 -Update)',
            'rem   themepark uninstall   removes this install, this command and the Start menu shortcut (source\install.ps1',
            'rem                         -Uninstall); your games, saves and settings are kept unless -All is added',
            'rem   themepark --version   prints the launcher''s version in this window (--help: its options)',
            'rem Anything else is passed on to the launcher, which is opened detached. The installer (install.ps1) writes',
            'rem this file.',
            'setlocal',
            'set "TPW_DIR=%~dp0.."',
            'set "TPW_WAITED="',
            'if /i "%~1"=="update" goto update',
            'if /i "%~1"=="uninstall" goto uninstall',
            'if not exist "%TPW_DIR%\build\tpw_launcher.exe" goto missing',
            ':found',
            'if /i "%~1"=="--version" goto show',
            'if /i "%~1"=="--help" goto show',
            'if /i "%~1"=="-h" goto show',
            'start "" /d "%TPW_DIR%" "%TPW_DIR%\build\tpw_launcher.exe" %*',
            'exit /b 0',
            ':show',
            'rem the launcher has no console: its output reaches this window only through a pipe',
            '"%TPW_DIR%\build\tpw_launcher.exe" %* 2>&1 | find /v ""',
            'exit /b %errorlevel%',
            ':update',
            'if not exist "%TPW_DIR%\source\install.ps1" goto noinstaller',
            'rem the installer replaces build\ and opens the new launcher: one that is running must be quit first (its own',
            'rem Update button updates it while it runs)',
            'tasklist /fi "imagename eq tpw_launcher.exe" /nh 2>nul | findstr /i /c:"tpw_launcher.exe" >nul',
            'if not errorlevel 1 goto running',
            'set "TPW_ARGS="',
            ':more',
            'shift',
            'if "%~1"=="" goto run',
            'set "TPW_ARGS=%TPW_ARGS% %1"',
            'goto more',
            ':run',
            'powershell -NoProfile -ExecutionPolicy Bypass -File "%TPW_DIR%\source\install.ps1" -Update -Dir "%TPW_DIR%" %TPW_ARGS%',
            'exit /b %errorlevel%',
            ':missing',
            'rem an update was cut off (a power cut) between its two moves: the launcher from before it goes back. One that',
            'rem is still switching gets the time to finish first.',
            'if exist "%TPW_DIR%\build" goto nolauncher',
            'if not exist "%TPW_DIR%\build-prev\tpw_launcher.exe" goto nolauncher',
            'if "%TPW_WAITED%"=="......" goto putback',
            'set "TPW_WAITED=%TPW_WAITED%."',
            '"%SystemRoot%\System32\ping.exe" -n 2 127.0.0.1 >nul',
            'if exist "%TPW_DIR%\build\tpw_launcher.exe" goto found',
            'goto missing',
            ':putback',
            'ren "%TPW_DIR%\build-prev" build',
            'if not exist "%TPW_DIR%\build\tpw_launcher.exe" goto nolauncher',
            'echo themepark: the last update was cut off, so the launcher from before it was put back.',
            'goto found',
            ':nolauncher',
            'echo themepark: there is no launcher in "%TPW_DIR%\build". Run the installer again.',
            'exit /b 1',
            ':noinstaller',
            'echo themepark: there is no installer in "%TPW_DIR%\source". Run the install line from the README again.',
            'exit /b 1',
            ':running',
            'echo themepark: the launcher is running. Quit it, or press its Update and Relaunch button, then run themepark update again.',
            'exit /b 1',
            ':uninstall',
            'if not exist "%TPW_DIR%\source\install.ps1" goto noremover',
            'set "TPW_ARGS="',
            ':moreu',
            'shift',
            'if "%~1"=="" goto rununinstall',
            'set "TPW_ARGS=%TPW_ARGS% %1"',
            'goto moreu',
            ':rununinstall',
            'rem the run deletes this file, and cmd reads a batch file again after each command (exit /b too, which then',
            'rem fails): (goto) ends this file''s part first, and the rest of the line, already read, runs on its own, out of',
            'rem the install folder, and ends with the installer''s exit code',
            '(goto) 2>nul & cd /d "%SystemRoot%" & powershell -NoProfile -ExecutionPolicy Bypass -File "%TPW_DIR%\source\install.ps1" -Uninstall -Dir "%TPW_DIR%" %TPW_ARGS%',
            ':noremover',
            'echo themepark: there is no installer in "%TPW_DIR%\source". Run the README''s uninstall line with -Dir "%TPW_DIR%" added.',
            'exit /b 1'
        ) -join "`r`n") + "`r`n"
        # cmd.exe opens this file again for every few lines it runs: a themepark typed while it is rewritten (right after
        # an update, say) ended with nothing done and no word of it. So a file that is right already is not touched. A new
        # text takes the old one's place whole, so the file is never half written; a themepark typed in those few
        # milliseconds can still fail, with Windows' own error.
        $new = "$cmd.new"
        try {
            if ((Test-Path -LiteralPath $cmd) -and [System.IO.File]::ReadAllText($cmd) -ceq $text) { return $true }
            [void](New-Item -ItemType Directory -Force -Path (Join-Path $Dir 'bin') -ErrorAction Stop)
            [System.IO.File]::WriteAllText($new, $text, [System.Text.Encoding]::ASCII)
            for ($tries = 1; ; $tries++) {
                try {
                    if (Test-Path -LiteralPath $cmd) { [System.IO.File]::Replace($new, $cmd, [NullString]::Value) }
                    else { [System.IO.File]::Move($new, $cmd) }
                    break
                } catch {
                    if ($tries -ge 20) { throw }
                    Start-Sleep -Milliseconds 100
                }
            }
        } catch {
            Say "Couldn't write $cmd."
            Remove-Item -LiteralPath $new -Force -ErrorAction SilentlyContinue
            return $false
        }
        return $true
    }

    # The user's Path as stored (%USERPROFILE% left as it is), and its kind.
    function Get-UserPath($key) {
        $value = [string]$key.GetValue('Path', '', [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        $kind = [Microsoft.Win32.RegistryValueKind]::ExpandString
        if ($null -ne $key.GetValue('Path')) { $kind = $key.GetValueKind('Path') }
        return @($value, $kind)
    }

    function Test-SameFolder([string]$entry, [string]$folder) {
        return ([Environment]::ExpandEnvironmentVariables($entry).TrimEnd('\') -ieq $folder.TrimEnd('\'))
    }

    # True when the user's Path has DIR\bin (an update says how to play from it).
    function Test-UserPath {
        $bin = Join-Path $Dir 'bin'
        try {
            $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment')
            if ($null -eq $key) { return $false }
            try { $value = (Get-UserPath $key)[0] } finally { $key.Close() }
        } catch { return $false }
        foreach ($e in ($value -split ';')) { if ($e -and (Test-SameFolder $e $bin)) { return $true } }
        return $false
    }

    # Tells the open programs (Explorer above all, which starts the new windows) that the environment changed.
    function Send-EnvironmentChange {
        try {
            if (-not ('TpwInstall.Env' -as [type])) {
                Add-Type -Namespace TpwInstall -Name Env -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
public static extern IntPtr SendMessageTimeout(IntPtr hWnd, uint msg, UIntPtr wParam, string lParam, uint flags, uint timeout, out UIntPtr result);
'@
            }
            $result = [UIntPtr]::Zero
            # HWND_BROADCAST, WM_SETTINGCHANGE "Environment", SMTO_ABORTIFHUNG, 5 seconds per window at most
            [void][TpwInstall.Env]::SendMessageTimeout([IntPtr]0xffff, 0x1A, [UIntPtr]::Zero, 'Environment', 2, 5000, [ref]$result)
        } catch {
            Say 'Windows was not told about the new Path: sign out and in again if themepark is not found.'
        }
    }

    # Adds DIR\bin to the user's Path, once. An entry of another install made by this script (its bin\themepark.cmd has
    # the mark) is taken out: the newest install takes the command over. Fails (and says why) when it cannot.
    function Add-UserPath {
        $bin = Join-Path $Dir 'bin'
        if ($bin.Contains(';') -or $bin.Contains('%')) {
            Say "The install folder's name has a ; or a %, which the Path cannot hold, so themepark was not added."
            return $false
        }
        $other = Get-Command themepark -CommandType Application, ExternalScript -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($null -ne $other -and -not (Test-SameFolder (Split-Path $other.Path) $bin) -and
            -not (Select-String -LiteralPath $other.Path -SimpleMatch $CmdMark -Quiet -ErrorAction SilentlyContinue)) {
            Say "There is already a themepark command ($($other.Path)) that this installer did not make, so it is left alone."
            return $false
        }
        try {
            $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Environment')
            try {
                $value, $kind = Get-UserPath $key
                $kept = @()
                $have = $false
                $dropped = $false
                foreach ($e in ($value -split ';')) {
                    if (-not $e) { continue }
                    if (Test-SameFolder $e $bin) {
                        if ($have) { $dropped = $true } else { $kept += $e }
                        $have = $true
                        continue
                    }
                    $ours = $false
                    try {
                        $theirs = Join-Path ([Environment]::ExpandEnvironmentVariables($e)) 'themepark.cmd'
                        $ours = (Test-Path -LiteralPath $theirs -PathType Leaf) -and
                                (Select-String -LiteralPath $theirs -SimpleMatch $CmdMark -Quiet -ErrorAction SilentlyContinue)
                    } catch {}   # an entry that is no path name at all is kept as it is
                    if ($ours) {
                        $dropped = $true
                        continue
                    }
                    $kept += $e
                }
                if ($have -and -not $dropped) { return $true }
                if (-not $have) { $kept += $bin }
                if ($kind -ne [Microsoft.Win32.RegistryValueKind]::String) { $kind = [Microsoft.Win32.RegistryValueKind]::ExpandString }
                $key.SetValue('Path', ($kept -join ';'), $kind)
            } finally { $key.Close() }
        } catch {
            Say "Couldn't add $bin to your Path."
            return $false
        }
        Info "Added $bin to your Path."
        Send-EnvironmentChange
        return $true
    }

    # Puts DIR\bin on the Path of this PowerShell window too (irm | iex runs in the player's own window), so themepark
    # works here at once.
    function Add-SessionPath {
        $bin = Join-Path $Dir 'bin'
        foreach ($e in ($env:Path -split ';')) { if ($e -and (Test-SameFolder $e $bin)) { return } }
        $env:Path = $env:Path.TrimEnd(';') + ';' + $bin
    }

    # The self-check: does themepark work in a new window? A new Windows PowerShell, without a profile and with the Path
    # a new window gets (the machine's and the user's, from the registry), is asked where themepark is. 30 seconds at
    # most.
    function Test-NewWindow {
        $out = Join-Path $Dir 'themepark-check.txt'
        # The new window compares the command it finds with ours and answers with one word: its output file is in the
        # console's code page, which cannot spell every folder name (the command itself is UTF-16).
        $expected = (Join-Path $Dir 'bin\themepark.cmd') -replace "'", "''"
        $check = "`$env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + " +
                 "[Environment]::GetEnvironmentVariable('Path', 'User'); " +
                 "`$c = Get-Command themepark -ErrorAction SilentlyContinue | Select-Object -First 1; " +
                 "if (`$c -and `$c.Path -ieq '$expected') { [Console]::Out.WriteLine('ours') } " +
                 "elseif (`$c) { [Console]::Out.WriteLine('other') } else { [Console]::Out.WriteLine('none') }"
        $encoded = [Convert]::ToBase64String([System.Text.Encoding]::Unicode.GetBytes($check))
        $found = ''
        try {
            $p = Start-Process -FilePath (Get-WindowsPowerShell) -ArgumentList '-NoLogo', '-NoProfile', '-NonInteractive', '-EncodedCommand', $encoded `
                -WorkingDirectory $env:SystemRoot -NoNewWindow -PassThru -RedirectStandardOutput $out -ErrorAction Stop
            $null = $p.Handle
            if (-not $p.WaitForExit(30000)) { try { $p.Kill() } catch {} }
            if (Test-Path -LiteralPath $out) { $found = ([string](Get-Content -LiteralPath $out -TotalCount 1)).Trim() }
        } catch {}
        Remove-Item -LiteralPath $out -Force -ErrorAction SilentlyContinue
        return ($found -eq 'ours')
    }

    function Wait-Exit([int]$id) {
        $p = Get-Process -Id $id -ErrorAction SilentlyContinue
        if ($null -eq $p) { return }
        if (-not $p.WaitForExit(300000)) { Fail 'The launcher is still running after 5 minutes. Nothing was switched.' }
    }

    # ---- the Start menu shortcut (THE START MENU SHORTCUT above)

    $ShortcutName = 'STP-TPW Launcher.lnk'

    # The folder the shortcut goes in: TPW_INSTALL_PROGRAMS (a test), else the user's own Programs folder of the Start
    # menu.
    function Get-ProgramsFolder {
        if ($env:TPW_INSTALL_PROGRAMS) { return $env:TPW_INSTALL_PROGRAMS }
        return [Environment]::GetFolderPath('Programs')
    }

    # A shortcut file as the shell's own object, which keeps every letter of a path. WScript.Shell keeps only those of
    # Windows' own code page: for a user named in another script it writes no shortcut and reads another path.
    function Get-ShellLink([string]$lnk) {
        $folder = (New-Object -ComObject Shell.Application).NameSpace([string][System.IO.Path]::GetDirectoryName($lnk))
        return $folder.ParseName([string][System.IO.Path]::GetFileName($lnk)).GetLink
    }

    # The program a shortcut file points at.
    function Get-ShortcutTarget([string]$lnk) {
        $target = ''
        try { $target = [string](Get-ShellLink $lnk).Path } catch {}
        if (-not $target) { $target = [string](New-Object -ComObject WScript.Shell).CreateShortcut($lnk).TargetPath }
        return $target
    }

    # The shortcut's icon: DIR\icon.ico, written by the launcher in use (again at every run, so that it is the game's
    # icon once a game is imported). The launcher has no console; its exit code says whether it wrote the file. '' when
    # it did not (the stand-in launcher of a test build): the shortcut then shows the program's own icon.
    function Write-ShortcutIcon {
        $exe = Join-Path $Dir 'build\tpw_launcher.exe'
        $icon = Join-Path $Dir 'icon.ico'
        Remove-Item -LiteralPath $icon -Force -ErrorAction SilentlyContinue
        try {
            $p = Start-Process -FilePath $exe -ArgumentList @('--write-icon', "`"$icon`"") -WorkingDirectory $Dir -NoNewWindow -PassThru -ErrorAction Stop
            $null = $p.Handle
            if (-not $p.WaitForExit(60000)) { try { $p.Kill() } catch {}; Info 'The launcher did not write its icon in time.'; return '' }
            if ($p.ExitCode -ne 0) { Info "The launcher did not write its icon (exit code $($p.ExitCode)); the shortcut shows the program's own."; return '' }
        } catch {
            Info "The launcher did not write its icon ($_); the shortcut shows the program's own."
            return ''
        }
        if (-not (Test-Path -LiteralPath $icon)) { Info 'The launcher wrote no icon file; the shortcut shows the program''s own.'; return '' }
        return $icon
    }

    # Writes the shortcut (again at every install, update and switch, when DIR\build has the launcher). The path of the
    # shortcut it wrote, or '' with the reason said: a shortcut of that name that points at another program, or a
    # folder it cannot write. Never fails the run.
    function Write-Shortcut {
        $exe = Join-Path $Dir 'build\tpw_launcher.exe'
        $programs = Get-ProgramsFolder
        if (-not $programs) { Say 'Windows did not say where the Start menu is, so STP/TPW Launcher was not added to it.'; return '' }
        $lnk = Join-Path $programs $ShortcutName
        $iconFile = Write-ShortcutIcon
        $icon = $exe
        if ($iconFile) { $icon = $iconFile }
        $begun = $false
        try {
            [void](New-Item -ItemType Directory -Force -Path $programs -ErrorAction Stop)
            $there = Test-Path -LiteralPath $lnk
            $target = ''
            if ($there) { $target = Get-ShortcutTarget $lnk }
            if ($target -and ([System.IO.Path]::GetFileName($target) -ine 'tpw_launcher.exe')) {
                Say "$lnk points at $target, not at the launcher, so it is left alone."
                return ''
            }
            if ("$lnk$exe$icon" -match '[^\x00-\x7F]') {
                if (-not $there) {   # the shell opens a shortcut that exists: a new one begins as an empty file
                    [System.IO.File]::WriteAllBytes($lnk, (New-Object byte[] 0))
                    $begun = $true
                }
                $shortcut = Get-ShellLink $lnk
                $shortcut.Path = $exe
                $shortcut.WorkingDirectory = [string](Join-Path $Dir 'build')
                $shortcut.Description = 'STP/TPW Launcher'
                $shortcut.SetIconLocation($icon, 0)
                $shortcut.Save()
            } else {
                $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($lnk)
                $shortcut.TargetPath = $exe
                $shortcut.WorkingDirectory = Join-Path $Dir 'build'
                $shortcut.Description = 'STP/TPW Launcher'
                $shortcut.IconLocation = "$icon,0"
                $shortcut.Save()
            }
        } catch {
            if ($begun) { Remove-Item -LiteralPath $lnk -Force -ErrorAction SilentlyContinue }
            Say "Couldn't write the Start menu shortcut $lnk ($("$_" -replace '\s+', ' ')). The launcher is in place all the same."
            return ''
        }
        Info "Start menu shortcut: $lnk"
        return $lnk
    }

    # The step that writes the shortcut: its row and its lines around Write-Shortcut. The shortcut's path, or ''.
    function Add-Shortcut {
        Set-UiActive 'startmenu' 'adding STP/TPW Launcher to the Start menu'
        $lnk = Write-Shortcut
        if ($lnk) {
            Info 'STP/TPW Launcher is in the Start menu: open it from there, or find it with Search.'
            Set-UiDone 'startmenu' 'STP/TPW Launcher, in the Start menu'
        } else {
            Set-UiWarn 'startmenu' 'STP/TPW Launcher was not added (see below)'
        }
        return $lnk
    }

    # ---- the three ways to run: swap, install or update

    function Invoke-Swap {
        if (-not (Test-Path -LiteralPath (Join-Path $Dir '.tpw-installer')) -and -not (Test-Path -LiteralPath (Join-Path $Dir 'channel.txt'))) {
            Fail "There is no install in $Dir."
        }
        $St.StepTotal = 2   # the switch and the shortcut
        if ($WaitPid) { $St.StepTotal += 1 }
        if (-not $NoLaunch) { $St.StepTotal += 1 }
        $Ui.Footer = 'Your games, saves and settings are not touched by an update.'
        if ($WaitPid) {
            Step 'Waiting for the launcher to close'
            Set-UiActive 'launcher' 'waiting for the launcher to close'
            Wait-Exit ([int]$WaitPid)
            Set-UiDone 'launcher' 'closed'
        }
        Step 'Switching to the new version'
        Set-UiActive 'swap' 'switching to the new version'
        if (Test-Path -LiteralPath (Join-Path $Next 'install-info.txt')) {
            # The launcher that asked for this has closed by itself: when the switch fails (a second launcher or a game
            # still runs from build\, which Windows then cannot rename), the one in build\ is opened again.
            $St.Reopen = [bool]($WaitPid -and -not $NoLaunch)
            Switch-Build
            $St.Reopen = $false
            [void](Write-Command)
        } else {
            Say "No new version is waiting in $Next, so there is nothing to switch."
            if (-not (Test-Path -LiteralPath (Join-Path $Dir 'build\tpw_launcher.exe'))) { Fail "There is no launcher in $(Join-Path $Dir 'build')." }
            $St.Version = Get-Info (Join-Path $Dir 'build\install-info.txt') 'version'
            Remove-OldGames
            Set-UiDone 'swap' 'nothing was waiting in build-next'
        }
        Step 'Adding STP/TPW Launcher to the Start menu'
        [void](Add-Shortcut)
        if (-not $NoLaunch) {
            Step 'Starting the launcher'
            Start-Launcher
        }
        $v = $St.Version
        if (-not $v) { $v = 'unknown' }
        $Ui.Closing = "Done in $(Format-Duration (Get-Elapsed $Ui.Start)). The launcher is version $v."
        Finish-Ok $v
    }

    # The folders a player may have played from before this script: a clone made the README's old way (in the user's
    # folder or one of its usual folders, or the current folder or its parent), or an install of this script in another
    # folder. Each once, never this install or a folder in it.
    function Get-OldCopies {
        $cwd = (Get-Location -PSProvider FileSystem).ProviderPath
        $parents = @($env:USERPROFILE, [Environment]::GetFolderPath('Desktop'), [Environment]::GetFolderPath('MyDocuments'))
        if ($env:USERPROFILE) { $parents += Join-Path $env:USERPROFILE 'Downloads' }
        $places = @($parents | Where-Object { $_ } | ForEach-Object { Join-Path $_ 'tpw-port' }) + @($cwd, (Split-Path -Parent $cwd))
        $seen = @{}
        foreach ($c in $places) {
            if (-not $c) { continue }
            $isClone = (Test-Path -LiteralPath (Join-Path $c '.git')) -and
                       (Test-Path -LiteralPath (Join-Path $c 'launcher\VERSION.txt') -PathType Leaf)
            if (-not $isClone -and -not (Test-Path -LiteralPath (Join-Path $c '.tpw-installer'))) { continue }
            $full = [System.IO.Path]::GetFullPath($c).TrimEnd('\')
            if ($full -eq $Dir -or $full.StartsWith("$Dir\", [StringComparison]::OrdinalIgnoreCase)) { continue }
            if ($seen.ContainsKey($full.ToLowerInvariant())) { continue }
            $seen[$full.ToLowerInvariant()] = $true
            $full
        }
    }

    # Tells the player about the folders Get-OldCopies finds. Nothing in them is read, changed or deleted.
    function Show-OldCopies {
        $copies = @(Get-OldCopies)
        if ($copies.Count -eq 0) { return }
        Say ''
        foreach ($c in $copies) { Say "An older copy of the launcher is in $c." }
        if ($copies.Count -gt 1) {
            Say 'If you only used them to play, they are no longer needed: this install replaces them, and you can delete'
            Say 'those folders. Your games, saves and settings are not in them.'
        } else {
            Say 'If you only used it to play, it is no longer needed: this install replaces it, and you can delete that'
            Say 'folder. Your games, saves and settings are not in it.'
        }
        Say "They are in $(Join-Path $env:APPDATA 'STP-TPW Launcher'), and this install uses them as they are."
    }

    function Invoke-Install {
        if ($Update) {
            if (-not (Test-Path -LiteralPath (Join-Path $Dir 'channel.txt')) -or -not (Test-Path -LiteralPath (Join-Path $Src '.git'))) {
                Fail "There is no install in $Dir to update."
            }
        }
        # Only -Dev on this very run gives main; -Update included, channel.txt only records what is installed (ONE LINE
        # FOR EVERYONE).
        if (-not $St.Channel) { $St.Channel = 'stable' }
        # The progress view's rows. An install in place gets an "installed" row (and a swap row later) instead of the
        # tools row, as the design note draws them.
        $hadBuild = Test-Path -LiteralPath (Join-Path $Dir 'build\tpw_launcher.exe')
        $oldVersion = ''
        if ($hadBuild) { $oldVersion = Get-Info (Join-Path $Dir 'build\install-info.txt') 'version' }
        $oldShown = $oldVersion
        if (-not $oldShown) { $oldShown = 'unknown' }
        if ($hadBuild) {
            $Ui.Footer = 'Your games, saves and settings are not touched by an update.'
            Set-UiActive 'installed' "version $oldShown found"
        } else {
            $Ui.Footer = "All of this stays inside $(ConvertTo-Tilde $Dir)."
            Set-UiActive 'tools' 'looking for Git and Windows PowerShell'   # a fetch of Git, if needed, is shown by Get-MinGit
            Set-UiPending $Ui.Src ''
            Set-UiPending 'build' ''
            if (-not $Update) { Set-UiPending 'command' 'themepark' }
            if (-not $Stage) { Set-UiPending 'startmenu' 'STP/TPW Launcher' }
            if (-not $Stage -and -not $NoLaunch) { Set-UiPending 'start' '' }
        }
        # A dev install run without -Dev: the row says so at once; the plain line comes once a release is known
        # (Select-Target: with none, the install stays on main, and "it now follows the newest release" would be wrong).
        $switching = $St.Channel -eq 'stable' -and (Read-Channel) -eq 'dev'
        if ($switching) {
            Set-UiWarn 'installed' "this install follows main ($oldShown). Without -Dev the line switches it to the newest release. Add -Dev to stay on main."
        }

        # check, download, build, verify; then switch, the shortcut and the start unless -Stage
        $St.StepTotal = 4
        if (-not $Stage) { $St.StepTotal += 2 }   # the switch and the shortcut
        if (-not $Stage -and -not $NoLaunch) { $St.StepTotal += 1 }

        Step 'Checking this computer'
        Test-Computer
        if (-not $hadBuild -and -not $St.GitFetched) { Set-UiDone 'tools' 'Git and Windows PowerShell found' }

        Step "Downloading the source"
        Set-UiActive $Ui.Src 'looking for the newest version'
        if (-not $Stub) { Select-Target }
        try {
            [void](New-Item -ItemType Directory -Force -Path $Dir -ErrorAction Stop)
            Write-Text (Join-Path $Dir '.tpw-installer') ''
        } catch { Fail "Couldn't make the folder $Dir." }
        if ($Stub) {
            Info 'Test build: nothing is downloaded.'
            Set-UiActive $Ui.Src 'a test build: nothing is downloaded'
            $St.Version = '0.0.0-dev'
            if ($env:TPW_INSTALL_STUB_VERSION) { $St.Version = $env:TPW_INSTALL_STUB_VERSION }
            $St.Commit = "stub-$($St.Version)"
            $Ui.Version = $St.Version
        } else {
            # the log holds the downloads' output too in the progress view
            if ($Ui.Mode -ne 'plain') {
                try { Write-Text $Log '' } catch { Fail "Couldn't write $Log." }
                $St.LogStarted = $true
            }
            Get-Source
        }
        if ($switching) { Info 'This install followed main (-Dev); it now follows the newest release. Add -Dev to stay on main.' }

        $buildInfo = Join-Path $Dir 'build\install-info.txt'
        $nextInfo = Join-Path $Next 'install-info.txt'
        $current = (Test-Path -LiteralPath (Join-Path $Dir 'build\tpw_launcher.exe')) -and ((Get-Info $buildInfo 'commit') -eq $St.Commit)
        $ready = (-not $current) -and ((Get-Info $nextInfo 'commit') -eq $St.Commit) -and
                 ((Get-Info $nextInfo 'channel') -eq $St.Channel) -and (Test-Path -LiteralPath (Join-Path $Next 'tpw_launcher.exe'))

        # The progress view, now that the version is known: an install in place is current (two rows and done), or
        # gets the rows of an update; a fresh install's source row is done.
        if ($Ui.Mode -ne 'plain') {
            $shortCommit = $St.Commit
            if ($shortCommit.Length -gt 10) { $shortCommit = $shortCommit.Substring(0, 10) }
            if ($St.Channel -eq 'dev') {
                $got = "tpw-port main downloaded ($($St.Version), $shortCommit)"
                $newest = "main is at $($St.Version), which is installed"
            } else {
                $got = "tpw-port $($St.Version) downloaded"
                $newest = "$($St.Version) is the newest release"
            }
            $Ui.Got = $got
            $warned = (Get-UiState 'installed') -eq 'warn'
            if ($hadBuild -and $current) {
                $Ui.Footer = ''   # nothing happens to the install, so nothing to promise about it
                $shownVersion = $oldVersion
                if (-not $shownVersion) { $shownVersion = $St.Version }
                if (-not $warned) { Set-UiDone 'installed' "$(ConvertTo-Tilde $Dir), version $shownVersion" }
                Rename-UiRow $Ui.Src 'newest'
                Set-UiDone 'newest' $newest
            } elseif ($hadBuild) {
                if (-not $warned) { Set-UiDone 'installed' "version $oldShown found, updating to $($St.Version)" }
                Set-UiDone $Ui.Src $got
                Set-UiPending 'build' ''
                Set-UiPending 'swap' 'the new launcher replaces the old one when the build is done'
                if (-not $Update) { Set-UiPending 'command' 'themepark' }
                if (-not $Stage) { Set-UiPending 'startmenu' 'STP/TPW Launcher' }
                if (-not $Stage -and -not $NoLaunch) { Set-UiPending 'start' '' }
            } else {
                Set-UiDone $Ui.Src $got
            }
        }

        if ($current) {
            Info "Already up to date: version $($St.Version)."
            # A build staged earlier is of another commit now: drop it, so that a later -SwapAndLaunch cannot switch to it.
            Remove-Own 'build-next'
            Step 'Building the launcher'
            Info 'Nothing to build.'
            Step 'Checking the new launcher'
            Info 'Nothing to check.'
            if ((Read-Channel) -ne $St.Channel) {
                Write-Channel $St.Channel
                $lines = @(Get-Content -LiteralPath $buildInfo | ForEach-Object { if ($_ -like 'channel=*') { "channel=$($St.Channel)" } else { $_ } })
                Write-Text $buildInfo (($lines -join "`n") + "`n")
            }
        } elseif ($ready) {
            Info "This version was built earlier and is waiting in $Next."
            Step 'Building the launcher'
            Info 'Nothing to build.'
            Set-UiDone 'build' 'built earlier, waiting in build-next'
            Step 'Checking the new launcher'
            Test-Next
        } elseif ($Stub) {
            Remove-Own 'build-next'
            Step 'Getting the build tools and building the launcher (a few minutes)'
            New-StubLauncher
            Step 'Checking the new launcher'
            Test-Next
        } else {
            New-Next
            Step 'Getting the build tools and building the launcher (a few minutes)'
            Invoke-Build
            Step 'Checking the new launcher'
            Test-Next
        }

        if ($Stage) {
            if (-not $current) {
                Info "The new version is ready in $Next. Nothing was switched."
                $Ui.Closing = "The new version is ready in $Next. Nothing was switched."
            } else {
                $Ui.Closing = "Nothing to do: version $($St.Version) is installed."
            }
            Finish-Ok $St.Version
            return
        }
        Step 'Switching to the new version'
        if (-not $current) {
            if ($hadBuild) { Set-UiActive 'swap' 'switching to the new version' }
            Switch-Build
        } else {
            Info 'Nothing to switch.'
            Remove-OldGames
        }
        # THE THEMEPARK COMMAND: the file at every switch, the Path entry only on an install
        $play = "Start it with: $(Join-Path $Dir 'build\tpw_launcher.exe')"
        $everyWindow = 'From now on, type themepark in any new PowerShell window to play. It works from any folder.'
        $commandRow = 'themepark is not set up (see below)'
        if (-not $Update -and -not $current) { Set-UiActive 'command' 'adding the themepark command' }
        if (Write-Command) {
            $play = "To play later, run: $(Join-Path $Dir 'bin\themepark.cmd')"
            $commandRow = "themepark, from $(Join-Path $Dir 'bin') (see below)"
            if ($Update) {
                if (Test-UserPath) { $play = $everyWindow }
            } elseif (Add-UserPath) {
                # Run as a file, the script's Path ends with it; through iex it is the player's window.
                Add-SessionPath
                if (-not $TpwInstallFromFile) {
                    $everyWindow = 'From now on, type themepark in this window or any new PowerShell window to play. It works from any folder.'
                }
                if (Test-NewWindow) {
                    $play = $everyWindow
                    $commandRow = 'themepark, in any new PowerShell window'
                } else {
                    # not a failure of the install: the launcher is in place, only the shortcut needs this
                    $bin = (Join-Path $Dir 'bin') -replace "'", "''"
                    Say 'A new PowerShell window does not find themepark yet.'
                    Say 'To fix it, run this line once in PowerShell, then open a new window:'
                    Say "  [Environment]::SetEnvironmentVariable('Path', [Environment]::GetEnvironmentVariable('Path', 'User') + ';$bin', 'User')"
                    $commandRow = 'themepark, once the line below is run'
                }
            }
        }
        if ($Update -or $current) {
        } elseif ($commandRow -eq 'themepark, in any new PowerShell window') {
            Set-UiDone 'command' $commandRow
        } else {
            Set-UiWarn 'command' $commandRow
        }
        # THE START MENU SHORTCUT: written again at every install, update and switch
        Step 'Adding STP/TPW Launcher to the Start menu'
        $shortcut = Add-Shortcut
        if (-not $NoLaunch) {
            Step 'Starting the launcher'
            Start-Launcher
        }
        Info $play
        if (-not $Update) { Show-OldCopies }
        $closing = $play
        if ($play -eq $everyWindow) { $closing = 'Type themepark in a new PowerShell window to play.' }
        if ($shortcut -and $play -eq $everyWindow) {
            $closing = 'Open STP/TPW Launcher from the Start menu, or type themepark in a new PowerShell window, to play.'
        } elseif ($shortcut) {
            $closing = "Open STP/TPW Launcher from the Start menu to play. $play"
        }
        if ($current) { $Ui.Closing = "Nothing to do. $closing" }
        else { $Ui.Closing = "Done in $(Format-Duration (Get-Elapsed $Ui.Start)). $closing" }
        Finish-Ok $St.Version
    }

    # ---- uninstall (-Uninstall, themepark uninstall: UNINSTALLING above)

    # What this script puts in DIR (the install's, a run's scratch files and the stand-in launcher's record in a test),
    # and nothing else: anything not on the list is kept, and DIR with it. The marks come last, so that a run stopped
    # half way leaves a folder that is still known as an install.
    $OwnEntries = @('source', 'build', 'build-next', 'build-prev', 'bin', 'tools', 'last-build.log', 'switch-failed.txt', 'icon.ico',
                    'themepark-check.txt', 'stub-launch.txt', 'channel.txt.tmp', 'channel.txt', '.tpw-installer')

    # True when a [y/N] question can be answered: the test hook's answers, or a person at a console.
    function Test-CanAsk {
        if ($null -ne $Answers) { return $true }
        if ($env:CI) { return $false }
        if (-not [Environment]::UserInteractive) { return $false }
        try { if ([Console]::IsInputRedirected -or [Console]::IsOutputRedirected) { return $false } } catch { return $false }
        return $true
    }

    # Asks QUESTION (a [y/N] one); true on a yes. -Yes answers yes without asking. When nothing can answer (the test
    # hook's answers ran out, no console) it is a no, and $St.NoAnswer is set.
    function Read-YesNo([string]$question) {
        if ($Yes) {
            Write-Host "$question yes (-Yes)"
            return $true
        }
        $reply = $null
        if ($null -ne $Answers) {
            if ($Answers.Count -gt 0) {
                $reply = [string]$Answers.Dequeue()
                Write-Host "$question $reply"
            }
        } elseif (Test-CanAsk) {
            Write-Host -NoNewline "$question "
            try { $reply = Read-Host } catch { $reply = $null }
        }
        if ($null -eq $reply) {
            $St.NoAnswer = $true
            return $false
        }
        return ($reply.Trim() -match '^(y|yes)$')
    }

    # cmd's rd /s /q on the folder PATH, its name passed in a variable so that no character of it means anything to cmd.
    # rd copes with deeper paths than Remove-Item does in Windows PowerShell, and removes the links and junctions inside
    # the folder without following them.
    function Remove-Tree([string]$path) {
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = Join-Path $env:SystemRoot 'System32\cmd.exe'
        $psi.Arguments = '/d /c rd /s /q "%TPW_RD%"'
        $psi.UseShellExecute = $false
        $psi.CreateNoWindow = $true
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $psi.WorkingDirectory = $env:SystemRoot
        $psi.EnvironmentVariables['TPW_RD'] = $path
        $p = [System.Diagnostics.Process]::Start($psi)
        $null = $p.StandardOutput.ReadToEnd()
        $null = $p.StandardError.ReadToEnd()
        $p.WaitForExit()
    }

    # Removes DIR\NAME, one of $OwnEntries, as itself: a link or junction is removed and never followed, a folder is
    # deleted with what it holds (Remove-Tree). True when it is gone.
    function Remove-OwnEntry([string]$name) {
        if ($OwnEntries -cnotcontains $name) { Fail "Internal error: this script never deletes `"$name`"." }
        $target = Join-Path $Dir $name
        $item = Get-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue
        if ($null -eq $item) { return $true }
        try {
            if ($item.Attributes -band [System.IO.FileAttributes]::ReparsePoint) {
                if ($item.PSIsContainer) { [System.IO.Directory]::Delete($target) } else { [System.IO.File]::Delete($target) }
            } elseif ($item.PSIsContainer) {
                Remove-Tree $target
            } else {
                [System.IO.File]::Delete($target)
            }
        } catch {}
        return ($null -eq (Get-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue))
    }

    # The deferred step: a hidden Windows PowerShell, detached and in the Windows folder (so that it holds nothing in DIR
    # itself), that tries every second for two minutes to remove the entries NAMES of DIR as Remove-OwnEntry does, then
    # DIR when it is empty, and stops once DIR is gone. False when it could not be started.
    function Start-LaterRemoval([string[]]$names) {
        $list = @($names | ForEach-Object { "'" + ($_ -replace "'", "''") + "'" }) -join ', '
        $text = @"
`$d = '$($Dir -replace "'", "''")'
foreach (`$i in 1..120) {
    Start-Sleep -Seconds 1
    foreach (`$n in @($list)) {
        `$t = Join-Path `$d `$n
        `$item = Get-Item -LiteralPath `$t -Force -ErrorAction SilentlyContinue
        if (`$null -eq `$item) { continue }
        try {
            if (`$item.Attributes -band [System.IO.FileAttributes]::ReparsePoint) {
                if (`$item.PSIsContainer) { [System.IO.Directory]::Delete(`$t) } else { [System.IO.File]::Delete(`$t) }
            } elseif (`$item.PSIsContainer) {
                `$psi = New-Object System.Diagnostics.ProcessStartInfo
                `$psi.FileName = Join-Path `$env:SystemRoot 'System32\cmd.exe'
                `$psi.Arguments = '/d /c rd /s /q "%TPW_RD%"'
                `$psi.UseShellExecute = `$false
                `$psi.CreateNoWindow = `$true
                `$psi.WorkingDirectory = `$env:SystemRoot
                `$psi.EnvironmentVariables['TPW_RD'] = `$t
                [System.Diagnostics.Process]::Start(`$psi).WaitForExit()
            } else {
                [System.IO.File]::Delete(`$t)
            }
        } catch {}
    }
    try { [System.IO.Directory]::Delete(`$d) } catch {}
    if (-not (Test-Path -LiteralPath `$d)) { exit 0 }
}
exit 1
"@
        $encoded = [Convert]::ToBase64String([System.Text.Encoding]::Unicode.GetBytes($text))
        try {
            Start-Process -FilePath (Get-WindowsPowerShell) -ArgumentList '-NoLogo', '-NoProfile', '-NonInteractive', '-EncodedCommand', $encoded `
                -WorkingDirectory $env:SystemRoot -WindowStyle Hidden -ErrorAction Stop | Out-Null
            return $true
        } catch { return $false }
    }

    # The Start menu shortcut, when it points at DIR's launcher.
    function Remove-InstallShortcut {
        $programs = Get-ProgramsFolder
        $lnk = ''
        $target = ''
        if ($programs) { $lnk = Join-Path $programs $ShortcutName }
        if ($lnk -and (Test-Path -LiteralPath $lnk -PathType Leaf)) {
            try { $target = Get-ShortcutTarget $lnk } catch {}
        }
        if (-not $target -or $target -ine (Join-Path $Dir 'build\tpw_launcher.exe')) {
            Info 'There is no Start menu shortcut of this install.'
            return
        }
        try {
            Remove-Item -LiteralPath $lnk -Force -ErrorAction Stop
            Info "Removed $lnk"
        } catch { Say "Couldn't remove the Start menu shortcut $lnk." }
    }

    # DIR\bin out of the user's Path (the rest of it as it was, of the same kind) and out of this window's.
    function Remove-UserPath {
        $bin = Join-Path $Dir 'bin'
        $removed = $false
        try {
            $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment', $true)
            if ($null -ne $key) {
                try {
                    $value, $kind = Get-UserPath $key
                    $entries = @($value -split ';' | Where-Object { $_ })
                    $kept = @($entries | Where-Object { -not (Test-SameFolder $_ $bin) })
                    if ($kept.Count -ne $entries.Count) {
                        if ($kept.Count) { $key.SetValue('Path', ($kept -join ';'), $kind) } else { $key.DeleteValue('Path', $false) }
                        $removed = $true
                    }
                } finally { $key.Close() }
            }
        } catch { Say "Couldn't remove $bin from your Path." }
        if ($removed) {
            Info "Removed $bin from your Path."
            Send-EnvironmentChange
        } else {
            Info "$bin is not on your Path."
        }
        if ($env:Path) { $env:Path = @($env:Path -split ';' | Where-Object { $_ -and -not (Test-SameFolder $_ $bin) }) -join ';' }
    }

    function Invoke-Uninstall {
        foreach ($o in @(@([bool]$Dev, '-Dev'), @([bool]$Stable, '-Stable'), @([bool]$Update, '-Update'), @([bool]$Stage, '-Stage'),
                         @([bool]$SwapAndLaunch, '-SwapAndLaunch'), @([bool]$WaitPid, '-WaitPid'), @([bool]$NoLaunch, '-NoLaunch'))) {
            if ($o[0]) { Fail "$($o[1]) does not go with -Uninstall." }
        }
        $data = [System.IO.Path]::GetFullPath((Join-Path $env:APPDATA 'STP-TPW Launcher')).TrimEnd('\')
        $default = [System.IO.Path]::GetFullPath((Join-Path $env:LOCALAPPDATA 'STP-TPW-Launcher')).TrimEnd('\')
        if (-not $Dir) {
            if (Test-Ours $default) {
                $Dir = $default
            } else {
                $found = Find-ShortcutInstall
                if (-not $found) { Fail "There is no install in $default (-Dir names another folder)." }
                $Dir = $found
                Say "Found the install in $found (the Start menu shortcut points at it)."
            }
        }
        $Dir = [System.IO.Path]::GetFullPath([System.IO.Path]::Combine((Get-Location -PSProvider FileSystem).ProviderPath, $Dir)).TrimEnd('\')
        if (Test-UnsafePath $Dir) { Fail "Not removing `"$Dir`": it is not an install folder." }
        if (Test-Link $Dir) { Fail "$Dir is a link, not an install folder, so nothing was removed." }
        if (-not (Test-Path -LiteralPath $Dir -PathType Container)) { Fail "There is no install in $Dir." }
        if (-not (Test-Ours $Dir)) { Fail "$Dir is not an install made by this script, so nothing was removed." }
        # never the data folder, a folder in it or a folder that holds it
        if (Test-Inside $Dir $data) { Fail "$Dir is the launcher's data folder or in it, so nothing was removed." }
        if (Test-Inside $data $Dir) { Fail "$Dir holds the launcher's data folder, so nothing was removed." }
        $builds = @('build', 'build-next', 'build-prev') | ForEach-Object { Join-Path $Dir $_ }
        $running = @(Get-Launchers $builds)
        if ($running.Count) { Fail "The launcher of this install is running (process $($running -join ' ')). Quit it, then run this again." }

        # the questions, all asked before anything is removed
        $St.NoAnswer = $false
        $removeData = $false
        if (Read-YesNo "Remove STP-TPW Launcher from $Dir? [y/N]") {
            if (-not $All) {
                $ok = $true
            } else {
                $ok = Read-YesNo "Also delete your games, saves and settings in $data? This cannot be undone. [y/N]"
                $removeData = $ok
            }
        } else { $ok = $false }
        if (-not $ok) {
            if ($St.NoAnswer) { Fail 'Nothing was removed: there is no console to answer the question. Add -Yes to remove it without asking.' }
            if ($All) { Say 'Without -All the install is removed and your games, saves and settings are kept.' }
            Fail 'Nothing was removed.'
        }
        # a window whose current folder is in DIR (the line run there) is moved out, so that it does not keep DIR
        if (Test-Inside (Get-Location -PSProvider FileSystem).ProviderPath $Dir) { Set-Location -LiteralPath $env:USERPROFILE }
        $St.StepTotal = 3
        if ($removeData) { $St.StepTotal = 4 }

        Step 'Removing STP/TPW Launcher from the Start menu'
        Remove-InstallShortcut

        Step 'Removing the themepark command'
        Remove-UserPath

        Step 'Removing the install folder'
        $left = @($OwnEntries | Where-Object { -not (Remove-OwnEntry $_) })
        # a file something has open for a moment (an antivirus scan, the search index): tried again for 5 seconds
        foreach ($i in 1..10) {
            if ($left.Count -eq 0) { break }
            Start-Sleep -Milliseconds 500
            $left = @($left | Where-Object { -not (Remove-OwnEntry $_) })
        }
        try { [System.IO.Directory]::Delete($Dir) } catch {}
        if (-not (Test-Path -LiteralPath $Dir)) {
            Info "Removed $Dir"
        } else {
            $foreign = @(Get-ChildItem -LiteralPath $Dir -Force -ErrorAction SilentlyContinue | Where-Object { $OwnEntries -notcontains $_.Name })
            if ($foreign.Count) {
                Say "These were not made by this installer, so they were kept, and $Dir with them:"
                foreach ($f in $foreign) { Say "  $($f.FullName)" }
            }
            if ($left.Count -or -not $foreign.Count) {
                if (-not (Start-LaterRemoval $left)) { Fail "Some of $Dir could not be removed. Close anything using it and run this again." }
                Say "Windows still has some of $Dir in use (a window whose current folder is in it, or a program with a file"
                Say 'open there): it is removed as soon as that ends. If it is still there in a few minutes, delete it.'
            }
        }

        if ($removeData) {
            Step 'Deleting your games, saves and settings'
            $item = Get-Item -LiteralPath $data -Force -ErrorAction SilentlyContinue
            if ($null -eq $item) {
                Say "There was no data folder ($data)."
            } elseif ($item.Attributes -band [System.IO.FileAttributes]::ReparsePoint) {
                try {
                    if ($item.PSIsContainer) { [System.IO.Directory]::Delete($data) } else { [System.IO.File]::Delete($data) }
                } catch { Fail "Couldn't remove the link $data." }
                Say "Removed the link $data (the folder it points to is kept)."
            } else {
                Remove-Tree $data
                if (Test-Path -LiteralPath $data) { Fail "Couldn't delete $data. Close anything using it and run this again." }
                Say "Deleted $data."
            }
            Say 'STP/TPW Launcher is removed, with your games, saves and settings.'
        } else {
            Say "STP/TPW Launcher is removed. Your games, saves and settings are kept in $data,"
            Say 'where a new install finds them. To remove them too, delete that folder, or run this again with -All.'
        }
        Say 'New windows have no themepark command (this one may still know it until it is closed).'
        Finish-Ok 'uninstalled'
    }

    # ---- main

    try {
        if ($env:TPW_INSTALL_SCRUB) { Invoke-ScrubTest; $St.Done = $true; return 0 }
        if ($Help) { Show-Usage; $St.Done = $true; return 0 }
        if ($Rest) { Fail "Unknown option $($Rest -join ' ') (-Help lists them)." }
        # an uninstall is plain mode's lines and its questions, never the progress view
        if ($Uninstall) { Invoke-Uninstall; return 0 }
        if ($All) { Fail '-All goes with -Uninstall.' }
        Start-Ui
        if ($Stage -and -not $Update) { Fail '-Stage goes with -Update.' }
        if ($SwapAndLaunch -and $Update) { Fail '-SwapAndLaunch does not go with -Update.' }
        if ($WaitPid -and -not $SwapAndLaunch) { Fail '-WaitPid goes with -SwapAndLaunch.' }
        if ($WaitPid -and $WaitPid -notmatch '^[1-9][0-9]{0,9}$') { Fail '-WaitPid needs a process number.' }
        $St.Channel = ''
        if ($Dev) { $St.Channel = 'dev' }
        if ($Stable) { $St.Channel = 'stable' }

        # Without -Dir: the default folder when it is an install, else the install the Start menu shortcut points at,
        # else a fresh install, which asks where when a person runs it (THE INSTALL FOLDER).
        if (-not $Dir) {
            $Dir = Join-Path $env:LOCALAPPDATA 'STP-TPW-Launcher'
            if (-not (Test-Ours $Dir)) {
                $found = Find-ShortcutInstall
                if ($found) {
                    $Dir = $found
                    Say "Found the install in $found (the Start menu shortcut points at it)."
                } elseif (Test-AskFolder) {
                    $Dir = Select-InstallFolder ([System.IO.Path]::GetFullPath($Dir).TrimEnd('\'))
                }
            }
        }
        # A relative folder is taken from the current one; GetFullPath takes out . and .. (Combine keeps a full path).
        $Dir = [System.IO.Path]::GetFullPath([System.IO.Path]::Combine((Get-Location -PSProvider FileSystem).ProviderPath, $Dir)).TrimEnd('\')
        if (Test-UnsafePath $Dir) { Fail "Not using `"$Dir`" as the install folder. Choose another with -Dir." }
        $Src = Join-Path $Dir 'source'
        $Next = Join-Path $Dir 'build-next'
        $Log = Join-Path $Dir 'last-build.log'

        # A folder that exists, has things in it and is not this script's is somebody else's (a clone to work in, for
        # example, which has its own build\). Never write into it.
        if ((Test-Path -LiteralPath $Dir -PathType Container) -and
            -not (Test-Path -LiteralPath (Join-Path $Dir '.tpw-installer')) -and
            -not (Test-Path -LiteralPath (Join-Path $Dir 'channel.txt')) -and
            $null -ne (Get-ChildItem -LiteralPath $Dir -Force -ErrorAction SilentlyContinue | Select-Object -First 1)) {
            Say "$Dir exists and was not made by this installer, so it is left alone."
            Say "Choose another place with -Dir, for example: -Dir `"$Dir-installed`""
            Fail "$Dir is not empty and not an install made by this script. Choose another folder with -Dir."
        }

        if ($SwapAndLaunch) { Invoke-Swap } else { Invoke-Install }
        return 0
    } catch {
        if ("$_" -ne 'tpw-install-failed') {
            $unexpected = "Unexpected error: $("$_" -replace '\s+', ' ')"
            Open-Again $unexpected
            if ($Ui.Mode -eq 'plain') { Write-Host "RESULT fail $unexpected" } else { Show-UiFail $unexpected }
            $St.Done = $true
        }
        return 1
    } finally {
        # Ctrl+C runs this and nothing else: the one RESULT line still comes (the progress view: the Stopped text).
        if (-not $St.Done) {
            if ($Ui.Mode -eq 'plain') { Write-Host 'RESULT fail Stopped before it finished. The launcher in use was not changed.' }
            else { Show-UiStopped }
        }
    }
})[-1]

if ($null -eq $TpwInstallCode) { $TpwInstallCode = 1 }
$global:LASTEXITCODE = [int]$TpwInstallCode
if ($TpwInstallFromFile) { exit $TpwInstallCode }
Remove-Variable TpwInstallCode, TpwInstallFromFile -ErrorAction SilentlyContinue
