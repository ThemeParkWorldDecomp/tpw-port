# Tests the log scrubber of install.ps1 (what goes into last-build.log): made-up names only. The Windows counterpart of
# devtools/test_install_log_scrub.sh, with the forms of platform/tests/log_private_tests.cpp, whose rules
# (platform/log_scrub.h) install.ps1 has too. Run it with Windows PowerShell 5.1 or PowerShell 7:
#   powershell -NoProfile -ExecutionPolicy Bypass -File devtools\test_install_log_scrub.ps1
# Nothing is installed (TPW_INSTALL_SCRUB). Exit 0 when every check passes. Plain ASCII, as install.ps1 is.
$ErrorActionPreference = 'Stop'
$code = Get-Content -Raw -LiteralPath (Join-Path (Split-Path -Parent $PSScriptRoot) 'install.ps1')
$work = Join-Path ([System.IO.Path]::GetTempPath()) ('tpw-scrub-test-' + [Guid]::NewGuid().ToString('N'))
[void](New-Item -ItemType Directory -Path $work)
$utf8 = New-Object System.Text.UTF8Encoding($false)
$script:fails = 0
$script:checks = 0
$names = 'USERPROFILE', 'HOMEDRIVE', 'HOMEPATH', 'HOMESHARE', 'USERNAME', 'COMPUTERNAME', 'USERDOMAIN', 'USERDNSDOMAIN', 'APPDATA', 'LOCALAPPDATA', 'TEMP', 'TMP', 'OneDrive', 'OneDriveConsumer', 'OneDriveCommercial', 'TPW_INSTALL_PERSON', 'TPW_INSTALL_SCRUB'
$kept = @{}
foreach ($name in $names) { $kept[$name] = [Environment]::GetEnvironmentVariable($name) }

# What the log gets for LINES on a PC with that player (a table of environment variables; the others are unset). As a
# player runs it, a scriptblock in this process.
function Get-Scrubbed([hashtable]$who, [string[]]$lines) {
    $file = Join-Path $work 'text'
    [System.IO.File]::WriteAllLines($file, $lines, $utf8)
    try {
        foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $who[$name]) }
        $env:TPW_INSTALL_SCRUB = $file
        & ([scriptblock]::Create($code)) | Out-Null
    } finally {
        foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $kept[$name]) }
    }
    return ,[System.IO.File]::ReadAllLines("$file.out", $utf8)
}

# ROWS: what is checked, the text, what the log must have of it (none: the text as it is). Each also a second time over.
function Test-Rows([string]$label, [hashtable]$who, $rows) {
    $texts = [string[]]@($rows | ForEach-Object { $_[1] })
    $got = Get-Scrubbed $who $texts
    $again = Get-Scrubbed $who $got
    for ($i = 0; $i -lt $rows.Count; $i++) {
        $want = $rows[$i][1]
        if ($rows[$i].Count -gt 2) { $want = $rows[$i][2] }
        foreach ($one in @(@('', $got[$i]), @(', again', $again[$i]))) {
            $script:checks++
            if ($one[1] -cne $want) {
                $script:fails++
                Write-Host "FAIL $label, $($rows[$i][0])$($one[0])"
                Write-Host "  text: $($rows[$i][1])"
                Write-Host "  want: $want"
                Write-Host "  got:  $($one[1])"
            }
        }
    }
}

try {
    $q = 'quuxbrindle'
    $who = @{ USERPROFILE = "C:\Users\$q"; HOMEDRIVE = 'C:'; HOMEPATH = "\Users\$q"; USERNAME = $q; COMPUTERNAME = 'ZORBTRON-9K'; USERDOMAIN = 'VELMOTH'; USERDNSDOMAIN = 'velmoth.example.net'
        APPDATA = "C:\Users\$q\AppData\Roaming"; LOCALAPPDATA = "C:\Users\$q\AppData\Local"; TEMP = 'C:\Users\QUUXBR~1\AppData\Local\Temp'; TMP = 'C:\Users\QUUXBR~1\AppData\Local\Temp'; TPW_INSTALL_PERSON = 'Quillon Vexley' }
    Test-Rows 'a name that is no word' $who @(
        @('the profile folder', "cl /IC:\Users\$q\AppData\Local\x /Fo`"C:\Users\$q\a b\x.obj`"", 'cl /I%USERPROFILE%\AppData\Local\x /Fo"%USERPROFILE%\a b\x.obj"'),
        @('it in every spelling', "C:/Users/$q/x C:\\Users\\$q\\y c:\users\QUUXBRINDLE\z C:\Users\$q", '%USERPROFILE%/x %USERPROFILE%\\y %USERPROFILE%\z %USERPROFILE%'),
        @('its short name', 'C:\Users\QUUXBR~1\AppData\Local\Temp\x and QUUXBR~1', '%USERPROFILE%\AppData\Local\Temp\x and <user>'),
        @('a command line with doubled backslashes', "args: x --data `"C:\\Users\\$q\\AppData\\Roaming\\STP-TPW Launcher`"", 'args: x --data "%USERPROFILE%\\AppData\\Roaming\\STP-TPW Launcher"'),
        @('it percent-encoded and as a URL', "C%3A%5CUsers%5C$q%5Cx file:///C:/Users/$q/My%20Games", '%USERPROFILE%%5Cx file:///%USERPROFILE%/My%20Games'),
        @('it with the long path prefix', "\\?\C:\Users\$q\x", '\\?\%USERPROFILE%\x'),
        @('it on another drive', "D:\Users\$q\x D:\Documents and Settings\jordan\x", '%USERPROFILE%\x %USERPROFILE%\x'),
        @('in quotes', "'C:\Users\$q' (C:\Users\$q) `"C:\Users\$q\`"", "'%USERPROFILE%' (%USERPROFILE%) `"%USERPROFILE%\`""),
        @('other accounts', '"C:\Users\some body\x" C:\Users\some body\y {"dir":"C:\\Users\\jordan\\x"} C:\Users\OTHERP~2\x', '"%USERPROFILE%\x" %USERPROFILE%\y {"dir":"%USERPROFILE%\\x"} %USERPROFILE%\x'),
        @('shared folders stay', 'C:\Users\Public\x C:\Users\Default\y'),
        @('homes of other systems', "/mnt/c/Users/$q/x /home/$q/y \Users\$q\z", '/mnt/c/Users/<user>/x ~/y %USERPROFILE%\z'),
        @('the name alone', "by $q, QuuxBrindle, ${q}s, $q's, $q-backup, ${q}PC, x${q}x", "by <user>, <user>, <user>s, <user>'s, <user>-backup, <user>PC, x${q}x"),
        @('the name as a folder', "D:\saves\$q\x ..\$q", 'D:\saves\<user>\x ..\<user>'),
        @('the full name and its parts', "Quillon Vexley, Vexley's, quillon", "<user>, <user>'s, <user>"),
        @('the domain and the account', "VELMOTH\$q velmoth.example.net $q@zorbtron-9k", '<computer>\<user> <computer> <user>@<computer>'),
        @('the PC', 'on ZORBTRON-9K, zorbtron-9k.lan, ZORBTRON-9KX', 'on <computer>, <computer>.lan, ZORBTRON-9KX'),
        @('network folders', '\\NAS-01\kids\tpw \\\\NAS-01\\kids\\x \\?\UNC\NAS-01\kids\tpw //nas-01/kids/tpw', '\\<computer>\<volume>\tpw \\\\<computer>\<volume>\\x \\?\UNC\<computer>\<volume>\tpw //<computer>\<volume>/tpw'),
        @('what looks like one and is none', '\\.\pipe\tpw and \\?\D:\Games\tpw and C:\\Windows\\x https://example.com/a/b D://x//y a // b'),
        @('a disk and its number', '\\?\Volume{0a1b2c3d-1111-2222-3333-444455556666}\x', '\\?\Volume{<id>}\x'),
        @('OneDrive', "C:\Users\$q\OneDrive - Some Firm\x", '%USERPROFILE%\OneDrive\x'),
        @('an account''s number', 'S-1-5-21-1111111111-2222222222-3333333333-1001 S-1-5-18', '<sid> S-1-5-18'),
        @('network addresses', 'at 192.168.7.31:80, 8.8.4.4; [fe80::1c2d:3e4f] 2001:db8:0:0:1:2:3:4 aa:bb:cc:11:22:33 AA-BB-CC-11-22-33', 'at <ip>:80, <ip>; [<ip>] <ip> <mac> <mac>'),
        @('what looks like an address and is none', '127.0.0.1 0.0.0.0 ::1 1.2.3 v10.1.2.3 12:34:56 std::add 1700.0.13.5'),
        @('e-mail addresses', 'to some.one+x@mail.example.com. git@github.com:a/b.git icon@2x.png', 'to <email>. git@github.com:a/b.git icon@2x.png'),
        @('who a URL signs in as', 'https://someone:pw123@example.com/a.git ssh://me@example.com', 'https://<user>@example.com/a.git ssh://<user>@example.com'),
        @('secrets', 'password=hunter22 "token": "ab cd" GITHUB_TOKEN=abc123 --password hunter22 Authorization: Basic YWJj ZGVm', 'password=<secret> "token": "<secret>" GITHUB_TOKEN=<secret> --password <secret> Authorization: <secret>'),
        @('GitHub''s tokens', 'x ghp_abcdefghijklmnopqrstuv0123456789 y', 'x <secret> y'),
        @('an environment', "USERNAME=someone COMPUTERNAME=somebox LOGONSERVER=\\somebox USERDOMAIN=somedom", 'USERNAME=<user> COMPUTERNAME=<computer> LOGONSERVER=<computer> USERDOMAIN=<computer>'),
        @('text of two bytes a letter', (($q.ToCharArray() | ForEach-Object { "$_$([char]0)" }) -join ''), '<user>'),
        @('what says what went wrong stays', '[12/340] Building CXX object CMakeFiles/tpw.dir/src/a.cpp.obj -O2 C:\Windows\System32\d3d12.dll cmake 3.31.6 at 2026-12-31 12:34:56 +0100'),
        @('compiler text stays', 'C:\Program Files (x86)\Microsoft Visual Studio\2022\x.h(12): error C2065: "a": undeclared; warning: std::string::npos // see below')
    )

    # letters beyond ASCII (this file has none): e and u with two dots, composed, not, of a URL, as git writes them
    $e = [string][char]0xEB; $u = [string][char]0xFC; $dots = [string][char]0x308
    $z = "Zo$e M${u}ller"
    $who = @{ USERPROFILE = "C:\Users\$z"; USERNAME = $z; COMPUTERNAME = 'ZORBTRON-9K' }
    Test-Rows 'accents and a space' $who @(
        @('as it is', "C:\Users\$z\x `"C:\\Users\\$z\\y`" by $z", '%USERPROFILE%\x "%USERPROFILE%\\y" by <user>'),
        @('in another case', "C:\USERS\$($z.ToUpperInvariant())\x", '%USERPROFILE%\x'),
        @('not composed', "C:\Users\Zoe$dots Mu${dots}ller\x", '%USERPROFILE%\x'),
        @('of a URL', 'C:/Users/Zo%C3%AB%20M%C3%BCller/x', '%USERPROFILE%/x'),
        @('as git writes them', '"C:/Users/Zo\303\253 M\303\274ller/x"', '"%USERPROFILE%/x"'),
        @('where a code page has no such letter', 'C:\Users\Zo? M?ller\x by Zo? M?ller', '%USERPROFILE%\x by <user>')
    )

    $who = @{ USERPROFILE = 'C:\Users\max'; USERNAME = 'max'; COMPUTERNAME = 'PC' }
    Test-Rows 'a name that is a word' $who @(
        @('only where it is plainly the name', 'max 4 jobs, min/max, D:\opt\max\x, max@PC, user=max, owner: Max, C:\Users\max\y, maximum', 'max 4 jobs, min/max, D:\opt\<user>\x, <user>@<computer>, user=<user>, owner: <user>, %USERPROFILE%\y, maximum'),
        @('a PC of a short name', 'the PC is a PC')
    )

    $who = @{ USERPROFILE = '\\NAS-01\homes\quuxbrindle'; USERNAME = $q; COMPUTERNAME = 'ZORBTRON-9K'; APPDATA = 'E:\Roaming Things'; TEMP = 'F:\Scratch'; OneDrive = 'G:\Cloud' }
    Test-Rows 'folders that are elsewhere' $who @(
        @('a home on a server', '\\NAS-01\homes\quuxbrindle\x', '%USERPROFILE%\x'),
        @('moved folders', 'E:\Roaming Things\STP-TPW Launcher\x F:\Scratch\y G:/Cloud/z F:\Scratches', '%APPDATA%\STP-TPW Launcher\x %TEMP%\y %OneDrive%/z F:\Scratches')
    )
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force
}
if ($script:fails) { Write-Host "$($script:fails) of $($script:checks) install log scrub checks failed"; exit 1 }
Write-Host "$($script:checks) of $($script:checks) install log scrub checks passed"
exit 0
