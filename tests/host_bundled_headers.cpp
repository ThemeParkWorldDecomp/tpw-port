// host_bundled_headers.cpp: the bundled libraries' own headers are read, never another copy's from /usr/local/include.
// Apple's /usr/bin/cc adds that folder to CPATH, which is searched before -isystem folders and after -I ones, so with the
// bundled folders passed as -isystem another FFmpeg there (Homebrew's on an Intel Mac) broke the launcher's build
// (tpw-port #142). CMakeLists.txt compiles this file with CPATH naming a folder of same-named headers that only hold an
// #error: it builds only while every bundled folder is an -I one. (No SYSTEM on third_party's include directories.)
#include <cstddef>
#include <cstdio>

#include <archive.h>
#include <lzma.h>
#include <zlib.h>
#ifdef TPW_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/common.h>
}
#endif

int main() {
    std::printf("bundled headers: zlib %s, libarchive %s, liblzma %s\n", ZLIB_VERSION, ARCHIVE_VERSION_ONLY_STRING,
                LZMA_VERSION_STRING);
#ifdef TPW_HAVE_FFMPEG
    std::printf("bundled headers: libavcodec %d.%d\n", LIBAVCODEC_VERSION_MAJOR, LIBAVCODEC_VERSION_MINOR);
#endif
}
