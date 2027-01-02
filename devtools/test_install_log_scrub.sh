#!/bin/sh
# Tests the log scrubber of install.sh (what goes into last-build.log): made-up names only. Run: sh devtools/test_install_log_scrub.sh
# The same forms as platform/tests/log_private_tests.cpp, whose rules (platform/log_scrub.h) install.sh has too.
# Needs a Mac, a Linux or another system with a POSIX awk. Exit 0 when every check passes.
here=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/tpw-scrub-test.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
fails=0
checks=0

# scrub HOME USER HOST TEXT: what the log gets for TEXT on a computer with that player and name. PERSON is the full name.
PERSON="Quillon Vexley"
scrub() {
    : >"$work/log"
    printf '%s\n' "$4" | env HOME="$1" USER="$2" LOGNAME="$2" TPW_INSTALL_HOSTNAME="$3" TPW_INSTALL_PERSON="$PERSON" TPW_INSTALL_SCRUB="$work/log" sh "$here/install.sh" >"$work/screen"
    # The screen shows the text as it is.
    if [ "$(cat "$work/screen")" != "$4" ]; then
        echo "FAIL screen changed: $4"
        fails=$((fails + 1))
    fi
    cat "$work/log"
}

expect() {
    checks=$((checks + 1))
    if [ "$2" != "$3" ]; then
        echo "FAIL $1"
        echo "  want: $3"
        echo "  got:  $2"
        fails=$((fails + 1))
    fi
}

H=/Users/alex
got=$(scrub $H alex studio-mac-4f7q "cc -I$H/Applications/STP-TPW-Launcher/source/platform -c a.cpp")
expect "home folder" "$got" "cc -I~/Applications/STP-TPW-Launcher/source/platform -c a.cpp"

got=$(scrub $H alex studio-mac-4f7q "cd $H && make -C \"$H/Applications/x y/source\"")
expect "home at the end and quoted" "$got" 'cd ~ && make -C "~/Applications/x y/source"'

got=$(scrub $H alex studio-mac-4f7q "/Users/alexander/a and /Users/alex.old/b")
# shellcheck disable=SC2088  # the ~ is the text
expect "another account is not this home but is still a name" "$got" "~/a and ~/b"

got=$(scrub "/Users/Zoë Müller" "Zoë Müller" studio-mac-4f7q "cc /Users/Zoë Müller/Applications/x.c")
expect "UTF-8 name with a space" "$got" "cc ~/Applications/x.c"

got=$(scrub $H alex studio-mac-4f7q "cc /Users/Shared/a.c /Users/Public/b.c")
expect "shared folders stay" "$got" "cc /Users/Shared/a.c /Users/Public/b.c"

got=$(scrub $H alex studio-mac-4f7q "x -o /Volumes/Samsung T7/tpw/a.o -o /Volumes/6TB/b.o")
expect "volume names" "$got" "x -o /Volumes/<volume>/tpw/a.o -o /Volumes/<volume>/b.o"

got=$(scrub $H alex studio-mac-4f7q "TMPDIR=/var/folders/zz/abc123_x/T/ and /private/var/folders/q9/k2l/C/")
expect "temporary folders" "$got" "TMPDIR=/var/folders/<id>/T/ and /private/var/folders/<id>/C/"

got=$(scrub $H alex studio-mac-4f7q "host studio-mac-4f7q.local, STUDIO-MAC-4F7Q, studio-mac-4f7qx")
expect "computer name" "$got" "host <computer>.local, <computer>, studio-mac-4f7qx"

got=$(scrub $H alex Mac "a Mac with a Mac Pro")
expect "a short computer name is left alone" "$got" "a Mac with a Mac Pro"

got=$(scrub $H max studio-mac-4f7q "max 4 jobs, Max speed, user=max, owner: Max, maximum")
expect "a user name that is a common word changes only where it is the user" "$got" "max 4 jobs, Max speed, user=<user>, owner: <user>, maximum"

got=$(scrub $H alex studio-mac-4f7q "-DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 clang 17.0.0 arm64 /usr/bin/cc ./build/a.o")
expect "debugging info stays" "$got" "-DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 clang 17.0.0 arm64 /usr/bin/cc ./build/a.o"

# Scrubbing the scrubbed text again changes nothing.
once=$(scrub $H alex studio-mac-4f7q "$H/a /Volumes/X/b /var/folders/aa/bb/c studio-mac-4f7q user=alex /Users/sam/z")
twice=$(scrub $H alex studio-mac-4f7q "$once")
expect "scrubbing again" "$twice" "$once"

# Linux: the home is /home/NAME (or /root), removable drives are under /run/media/NAME or /media/NAME, /tmp names no one.
L=/home/alex
got=$(scrub $L alex thinkpad-x1 "c++ -I$L/.local/share/STP-TPW-Launcher/source/platform -c a.cpp")
expect "Linux home folder" "$got" "c++ -I~/.local/share/STP-TPW-Launcher/source/platform -c a.cpp"

got=$(scrub $L alex thinkpad-x1 "-- Build files have been written to: \"$L/.local/share/x y/build-next\"")
expect "Linux home quoted, with a space after it" "$got" '-- Build files have been written to: "~/.local/share/x y/build-next"'

got=$(scrub $L alex thinkpad-x1 "/home/sam/a, (/home/Sam/b) and -I/home/sam/c /srv/home/sam/d /home/shared/e")
# shellcheck disable=SC2088  # the ~ is the text
expect "another account's home where a path begins, as log_scrub.h has it" "$got" "~/a, (~/b) and -I~/c /srv/home/sam/d /home/shared/e"

got=$(scrub /root root build-box "cmake -S /root/.local/share/STP-TPW-Launcher/source -B /root/x /rootfs/y")
expect "root's home" "$got" "cmake -S ~/.local/share/STP-TPW-Launcher/source -B ~/x /rootfs/y"

got=$(scrub $L alex thinkpad-x1 "x -o /run/media/alex/USBSTICK/tpw/a.o -o /media/alex/Data/b.o /mnt/media/a/b")
expect "removable drives" "$got" "x -o /run/media/<user>/<volume>/tpw/a.o -o /media/<user>/<volume>/b.o /mnt/media/a/b"

got=$(scrub $L alex thinkpad-x1 "TMPDIR=/tmp/tpw-icon.ab12CD and /tmp/user/1000 /var/tmp/x")
expect "the temporary folder stays" "$got" "TMPDIR=/tmp/tpw-icon.ab12CD and /tmp/user/1000 /var/tmp/x"

got=$(scrub $L alex thinkpad-x1 "Linux thinkpad-x1 6.8.0 x86_64, THINKPAD-X1.lan, user: alex, /usr/lib/x86_64-linux-gnu")
expect "Linux computer and account names" "$got" "Linux <computer> 6.8.0 x86_64, <computer>.lan, user: <user>, /usr/lib/x86_64-linux-gnu"

once=$(scrub $L alex thinkpad-x1 "$L/a /home/sam/b /run/media/alex/D/c /media/alex/E/f /root/g thinkpad-x1")
twice=$(scrub $L alex thinkpad-x1 "$once")
expect "scrubbing Linux paths again" "$twice" "$once"

# Every spelling of a name, and what else says who the player is. row NAME TEXT WANT: on a Mac and on a Linux, for a player
# whose name is no word.
Q=quuxbrindle
row() {
    got=$(scrub "/Users/$Q" "$Q" "zorbtron-9k" "$2")
    expect "$1 (Mac)" "$got" "$3"
    again=$(scrub "/Users/$Q" "$Q" "zorbtron-9k" "$got")
    expect "$1 (Mac, again)" "$again" "$3"
    got=$(scrub "/home/$Q" "$Q" "zorbtron-9k" "$2")
    expect "$1 (Linux)" "$got" "$3"
}
# shellcheck disable=SC2088  # the ~ is the text
{
row "the name alone, in any case and in longer names" "by $Q, QuuxBrindle, ${Q}s, $Q's, $Q-backup, ${Q}PC, x${Q}x" "by <user>, <user>, <user>s, <user>'s, <user>-backup, <user>PC, x${Q}x"
row "the name as a folder" "/opt/$Q/x ../$Q /srv/a b/$Q/c" "/opt/<user>/x ../<user> /srv/a b/<user>/c"
row "a home in another case" "/USERS/QUUXBRINDLE/x and /Users/$Q" "~/x and ~"
row "a home after an option" "-I/Users/$Q/a -L/home/$Q/b --prefix=/Users/$Q" "-I~/a -L~/b --prefix=~"
row "a home in quotes and at a line's end" "'/Users/$Q' (/home/$Q) \"/Users/$Q/a b\"" "'~' (~) \"~/a b\""
row "a home percent-encoded and as a URL" "file:///Users/$Q/x %2FUsers%2F$Q%2Fy" "file://~/x ~%2Fy"
row "a home below other folders" "/System/Volumes/Data/Users/$Q/x /mnt/c/Users/$Q/y /var/home/$Q/z" "/System/Volumes/Data/Users/<user>/x /mnt/c/Users/<user>/y /var/home/<user>/z"
row "a Windows home, written once and twice" "C:\\Users\\$Q\\x C:\\\\Users\\\\$Q\\\\y C:/Users/$Q/z" "%USERPROFILE%\\x %USERPROFILE%\\\\y %USERPROFILE%/z"
row "another account" "/Users/somebodyelse/x /home/somebodyelse/y /Users/some body/z" "~/x ~/y ~/z"
row "the full name and its parts" "Quillon Vexley, Vexley's, quillon" "<user>, <user>'s, <user>"
row "a name at a computer" "$Q@zorbtron-9k $Q@10.1.2.3 $Q@build" "<user>@<computer> <user>@<ip> <user>@build"
row "drives" "/Volumes/My Disk/x /Volumes/$Q/y /run/media/$Q/My Stick/z" "/Volumes/<volume>/x /Volumes/<volume>/y /run/media/<user>/<volume>/z"
row "a disk's number" "/dev/disk/by-uuid/1234-ABCD /dev/disk/by-label/Mine" "/dev/disk/by-uuid/<id> /dev/disk/by-label/<id>"
row "OneDrive's company" "/x/OneDrive - Some Firm/y" "/x/OneDrive/y"
row "network addresses" "at 192.168.7.31:80, 8.8.4.4; [fe80::1c2d:3e4f] 2001:db8:0:0:1:2:3:4 aa:bb:cc:11:22:33" "at <ip>:80, <ip>; [<ip>] <ip> <mac>"
row "what looks like an address and is none" "127.0.0.1 0.0.0.0 ::1 1.2.3 v10.1.2.3 12:34:56 std::add 1700.0.13.5" "127.0.0.1 0.0.0.0 ::1 1.2.3 v10.1.2.3 12:34:56 std::add 1700.0.13.5"
row "e-mail addresses" "to some.one+x@mail.example.com. git@github.com:a/b.git icon@2x.png" "to <email>. git@github.com:a/b.git icon@2x.png"
row "who a URL signs in as" "https://someone:pw123@example.com/a.git ssh://me@example.com" "https://<user>@example.com/a.git ssh://<user>@example.com"
row "secrets" "password=hunter22 \"token\": \"ab cd\" GITHUB_TOKEN=abc123 --password hunter22 Authorization: Basic YWJj ZGVm" "password=<secret> \"token\": \"<secret>\" GITHUB_TOKEN=<secret> --password <secret> Authorization: <secret>"
row "GitHub's tokens" "x ghp_abcdefghijklmnopqrstuv0123456789 y" "x <secret> y"
row "an environment" "USER=someone HOSTNAME=somebox LOGNAME='some one'" "USER=<user> HOSTNAME=<computer> LOGNAME='<user>'"
row "what says what went wrong stays" "[12/340] Building CXX object CMakeFiles/tpw.dir/src/a.cpp.o -O2 arm64 cmake 3.31.6 at 2026-12-31 12:34:56 +0100" "[12/340] Building CXX object CMakeFiles/tpw.dir/src/a.cpp.o -O2 arm64 cmake 3.31.6 at 2026-12-31 12:34:56 +0100"
}

# Letters beyond ASCII: composed or not, of a URL, and as git writes them.
Z='Zoë Müller'
for home in "/Users/$Z" "/home/$Z"; do
    text="$home/a|${home%/*}/ZoÉ MÜLLER/b|${home%/*}/Zoe$(printf '\314\210') Mu$(printf '\314\210')ller/c"
    got=$(scrub "$home" "$Z" "zorbtron-9k" "$text")
    # shellcheck disable=SC2088  # the ~ is the text
    expect "accents ($home)" "$(printf '%s' "$got" | cut -d'|' -f1,3)" "~/a|~/c"
    got=$(scrub "$home" "$Z" "zorbtron-9k" "$home\\\\x ${home%/*}/Zo%C3%AB%20M%C3%BCller/y \"${home%/*}/Zo\\303\\253 M\\303\\274ller/z\" by $Z")
    expect "accents of a URL and of git ($home)" "$got" "~\\\\x ~/y \"~/z\" by <user>"
done

# A name that is a word: only where it is plainly the name.
got=$(scrub /Users/max max zorbtron-9k "max 4, min/max, /opt/max/x, max@pc, login=max, /Users/max/y")
expect "a word as a name" "$got" "max 4, min/max, /opt/<user>/x, <user>@pc, login=<user>, ~/y"

# A second line is appended, not written over the first.
: >"$work/log"
printf '%s\n' "one $H" | env HOME=$H USER=alex TPW_INSTALL_HOSTNAME=x TPW_INSTALL_SCRUB="$work/log" sh "$here/install.sh" >/dev/null
printf '%s\n' "two $H" | env HOME=$H USER=alex TPW_INSTALL_HOSTNAME=x TPW_INSTALL_SCRUB="$work/log" sh "$here/install.sh" >/dev/null
expect "appends" "$(cat "$work/log")" "one ~
two ~"

if [ "$fails" -ne 0 ]; then
    echo "$fails of $checks install log scrub checks failed"
    exit 1
fi
echo "$checks of $checks install log scrub checks passed"
