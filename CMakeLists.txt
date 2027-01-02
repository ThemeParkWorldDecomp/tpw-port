# tpw-port: the playable port. The translation is the tpw-decomp submodule, built as it is except for the files under
# overrides/, which take the place of the submodule's file of the same path (the port's fixes, listed in FIXES.md).
cmake_minimum_required(VERSION 3.20)
# The oldest macOS the launcher runs on: 11, the first with Apple Silicon. Without it a build runs only on the macOS it
# was built on and newer, so a release built on GitHub's macOS 15 would refuse every older Mac. Set before project().
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "The oldest macOS the launcher runs on")
project(tpw_port LANGUAGES C CXX)   # C for the vendored libraries (third_party/)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter -ffp-contract=off -fwrapv)
add_compile_definitions(TPW_PORT_FIX)
set(TPW_PORT_FIX ON)   # the fixes are always on here: the ctest checks of the fixes (if(TPW_PORT_FIX) below) and the mods
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # compile_commands.json, for ctest "bundled_header_folders"
# The mods the launcher is built with (platform/mods.cmake): the tpw-mods submodule. Without it the build has no mods.
set(TPW_MODS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/mods CACHE PATH "The tpw-mods folder whose mods the launcher is built with")
# The WIN32 parts of this file: Windows port contributed by samueleagle91 (tpw-port PR #1).
if(WIN32)
  # The C++ runtime (libc++, libunwind) and winpthreads are linked into each program: a player's machine has none of the
  # toolchain's DLLs. Windows' own C runtime (the UCRT) is part of the system.
  add_link_options(-static)
endif()

set(TPW_DECOMP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/tpw-decomp)
if(NOT EXISTS ${TPW_DECOMP_DIR}/CMakeLists.txt)
  message(FATAL_ERROR "tpw-decomp is missing: git submodule update --init")
endif()
set(TPW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# The Android build (launcher/android, platform/android; contributed by mario910, tpw-port PR #135): the game and the
# launcher are one shared library that SDL's Java activity loads, so everything is position independent; the assets' host
# tests are not built (they run on desktop), and the NDK's _FORTIFY_SOURCE checks are off as on Linux.
if(ANDROID)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  set(TPW_BUILD_ASSETS_TESTS OFF CACHE BOOL "" FORCE)
  add_compile_options(-U_FORTIFY_SOURCE)
endif()
# The Linux build (the TPW_LINUX parts of this file): the platform layer's host code is in platform/host_linux.cpp and
# platform/linux, and the game is drawn by the system's OpenGL or, when the player chooses it, by the port's own Vulkan
# renderer (platform/vulkan): every OpenGL call the game makes is the platform layer's own (platform/gl_entry.cpp), and
# SDL opens the OpenGL driver and the Vulkan loader at run time. Nothing of Vulkan or OpenGL is linked, so the build needs neither
# development package.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(TPW_LINUX ON)
  # GCC on Ubuntu (CI's Linux runner) defines _FORTIFY_SOURCE=2 by itself when optimising; GCC elsewhere (Arch,
  # MinGW) does not. It turns memset, memcpy, strcpy and the rest into checks against the destination's declared size,
  # which abort the program when exceeded. The translation reaches the Mac's memory through declarations narrower than
  # the storage behind them, so a check can fail where the Mac's code is right. The first one found aborted the game
  # while a theme loaded (BumperRide.cpp clears the 0x3c-byte bump world over gColList, whose tabCOLLIST was declared
  # 0x20 bytes; BMP_InsideArea.h now has the Mac's size), but the launcher has 585 checked calls, and until a park has
  # been played on Linux with the checks on, they stay off.
  # -U_FORTIFY_SOURCE is what Ubuntu's own compiler spec looks for to leave the definition out.
  add_compile_options(-U_FORTIFY_SOURCE)
endif()

# The headers: the submodule's include/ and platform/ headers, with overrides/include and overrides/platform laid over them,
# copied into the build folder at configure time (TPW_OVERLAY_DIR). Every target reads its headers from the copy and never
# from the submodule (the tail of this file rewrites the submodule's include folders in every target), so an overridden
# header is the override however it is included: a quoted include looks beside the including header first, and #pragma
# once is per file, so the submodule's own copy of a header must never be reachable.
set(TPW_OVERLAY_DIR ${CMAKE_CURRENT_BINARY_DIR}/tpw-overlay)
set(TPW_INCLUDE_DIR ${TPW_OVERLAY_DIR}/include)
file(GLOB_RECURSE TPW_DECOMP_HEADERS CONFIGURE_DEPENDS RELATIVE ${TPW_DECOMP_DIR}
     ${TPW_DECOMP_DIR}/include/* ${TPW_DECOMP_DIR}/platform/*.h)
file(GLOB_RECURSE TPW_OVERRIDE_HEADERS CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/overrides
     ${CMAKE_CURRENT_SOURCE_DIR}/overrides/include/* ${CMAKE_CURRENT_SOURCE_DIR}/overrides/platform/*.h)
# The fixes' own headers, which tpw-decomp has no copy of (export_split.py's port_only_header): their override is the header.
set(TPW_PORT_ONLY_HEADERS
    include/AdmissionGuide.h
    include/CellIdLookup.h
    include/CheatMenu.h
    include/EntertainerSecondActs.h
    include/FlyZone.h
    include/GuestInspector.h
    include/HoardingExtents.h
    include/LargeCrowdSprites.h
    include/LargeCrowds.h
    include/PatrolManager.h
    include/PortFarDepth.h
    include/PortFreeCamera.h
    include/PortGlErrors.h
    include/PortGroundPad.h
    include/PortGroundPool.h
    include/PortLightningFlash.h
    include/PortOpaqueAlpha.h
    include/PortSpriteFringe.h
    include/Ps1PickRotation.h
    include/Ps1SaveRepair.h
    include/Ps2Characters.h
    include/QuickFireStaff.h
    include/RideBadges.h
    include/SavedCapacities.h
    include/SavedMods.h
    include/SavedRideTypes.h
    include/ServiceCounter.h
    include/SideshowEnjoyment.h
    include/StaffHiring.h
    include/ThingTable.h
    include/TpiBins.h
    include/TpiBumperKind.h
    include/TpiDoorway.h
    include/TpiFenceBuild.h
    include/TpiFootbridge.h
    include/TpiGateBuild.h
    include/TpiGateFlow.h
    include/TpiGenerations.h
    include/TpiGreatLake.h
    include/TpiGuests.h
    include/TpiLandBuy.h
    include/TpiObstacleGate.h
    include/TpiObstacleShut.h
    include/TpiOutside.h
    include/TpiParkEdge.h
    include/TpiRideCamera.h
    include/TpiRideScript.h
    include/TpiSaveRepair.h
    include/TpiSoundStandIns.h
    include/TpiToilets.h
    include/TpiTunnelTop.h
    include/TpiUmbrellas.h
    include/helpers/SoundPoolLock.h
    include/mobile_hooks.h
    include/packed_pixel.h
    include/port_wasd.h
    include/tpi_island_ring.h)
foreach(header ${TPW_OVERRIDE_HEADERS})
  if(NOT header IN_LIST TPW_DECOMP_HEADERS AND NOT header IN_LIST TPW_PORT_ONLY_HEADERS)
    message(FATAL_ERROR "overrides/${header} has no file in tpw-decomp to replace")
  endif()
endforeach()
foreach(header ${TPW_DECOMP_HEADERS} ${TPW_PORT_ONLY_HEADERS})
  if(header IN_LIST TPW_OVERRIDE_HEADERS)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/overrides/${header} ${TPW_OVERLAY_DIR}/${header} COPYONLY)
  else()
    configure_file(${TPW_DECOMP_DIR}/${header} ${TPW_OVERLAY_DIR}/${header} COPYONLY)
  endif()
endforeach()
file(GLOB_RECURSE TPW_OVERLAY_HEADERS RELATIVE ${TPW_OVERLAY_DIR} ${TPW_OVERLAY_DIR}/*)
foreach(header ${TPW_OVERLAY_HEADERS})
  if(NOT header IN_LIST TPW_DECOMP_HEADERS AND NOT header IN_LIST TPW_PORT_ONLY_HEADERS)
    file(REMOVE ${TPW_OVERLAY_DIR}/${header})   # gone from the submodule since the last configure
  endif()
endforeach()

add_subdirectory(${TPW_DECOMP_DIR} tpw-decomp)
if(ANDROID)
  # include/mobile_hooks.h's platform/android headers, and libarchive's android_lf.h (platform/android).
  target_include_directories(tpw PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform ${CMAKE_CURRENT_SOURCE_DIR}/platform/android)
  target_include_directories(tpw_archive PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/android)
endif()

if(NOT APPLE)
  # The Windows and Linux builds of the game library: tpw-decomp as it is, with what those systems lack provided here.
  if(WIN32)
    # The POSIX headers MinGW has no copy of (dlfcn.h, sys/statvfs.h, pthread/qos.h) are in platform/win, over
    # platform/posix_win.cpp.
    target_include_directories(tpw PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/win)
  endif()
  # tpw-decomp builds src/sound/CSprocketsModule.cpp without the methods platform/sound_module.cpp defines, with its
  # slicer (tpw_slice in its CMakeLists.txt), which runs on libclang; devtools/slice_win.py makes the copy from the same
  # list, without libclang (on Linux too: a player's machine has no libclang, and GCC has none beside it). The destructor
  # goes too: it is the class's key function, so the file emits the vtable, which its Mach-O directive makes weak and
  # neither COFF nor ELF can (the script also drops that directive); the vtable is then platform/sound_module.cpp's.
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  get_property(TPW_WIN_SLICE_DROP GLOBAL PROPERTY TPW_SLICE_tpw_LIST)
  list(APPEND TPW_WIN_SLICE_DROP __ZN16CSprocketsModuleD1Ev)   # CSprocketsModule::~CSprocketsModule()
  get_target_property(TPW_WIN_SOURCES tpw SOURCES)
  set(TPW_WIN_NEW_SOURCES)
  set(TPW_WIN_COPIES)
  foreach(source ${TPW_WIN_SOURCES})
    if(source MATCHES "/slice/tpw/src/(.+)$")
      set(rel ${CMAKE_MATCH_1})
      set(copy ${CMAKE_CURRENT_BINARY_DIR}/slice-win/src/${rel})
      add_custom_command(OUTPUT ${copy}
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/slice_win.py
                --src ${TPW_DECOMP_DIR}/src/${rel} --out ${copy} --drop ${TPW_WIN_SLICE_DROP}
        DEPENDS ${TPW_DECOMP_DIR}/src/${rel} ${CMAKE_CURRENT_SOURCE_DIR}/devtools/slice_win.py
        COMMENT "Slicing src/${rel} for tpw (without libclang)"
        VERBATIM)
      # Compiled as tpw-decomp's copy would be (its quoted includes are found beside the original).
      get_source_file_property(options ${source} TARGET_DIRECTORY tpw COMPILE_OPTIONS)
      set_source_files_properties(${copy} TARGET_DIRECTORY tpw PROPERTIES COMPILE_OPTIONS "${options}" GENERATED ON)
      list(APPEND TPW_WIN_COPIES ${copy})
      set(source ${copy})
    endif()
    list(APPEND TPW_WIN_NEW_SOURCES ${source})
  endforeach()
  set_property(TARGET tpw PROPERTY SOURCES ${TPW_WIN_NEW_SOURCES})
  # The commands run in this folder, and tpw is tpw-decomp's: it waits for them through a target of this folder.
  add_custom_target(tpw_slice_win DEPENDS ${TPW_WIN_COPIES})
  add_dependencies(tpw tpw_slice_win)
endif()

# The native launcher (Milestone 1 unit 9): the translated game code, the platform layer
# (platform/: the Elegant Chaos shims and Mac Toolbox calls on SDL3 and OpenGL) and
# generated stand-ins for everything that is not translated or implemented yet
# (launcher/gen_stubs.py, rerun by every build, so a stand-in disappears when its unit
# lands). Skipped when OpenGL (on a Mac or Windows; Linux needs none to build) or Python 3 is missing: the library and
# the tests do not need it.
option(TPW_BUILD_LAUNCHER "Build the native launcher (needs OpenGL and Python 3)" ON)
# The translation's tree: this one here; tpw-port sets it to its tpw-decomp submodule.
if(NOT TPW_DECOMP_DIR)
  set(TPW_DECOMP_DIR ${CMAKE_CURRENT_SOURCE_DIR})
endif()
# Its headers: include/ of that tree; tpw-port sets it to a copy of the submodule's include/ with its overrides laid over it.
if(NOT TPW_INCLUDE_DIR)
  set(TPW_INCLUDE_DIR ${TPW_DECOMP_DIR}/include)
endif()
# Synthetic overlapping sprites through the same pass state and depth ordering as the world draw.
if(TPW_BUILD_ASSETS_TESTS)
  enable_testing()
  add_executable(tpw_spritefringe_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_spritefringe.cpp)
  target_include_directories(tpw_spritefringe_tests PRIVATE ${TPW_INCLUDE_DIR})
  target_compile_definitions(tpw_spritefringe_tests PRIVATE TPW_HOST_SPRITEFRINGE_FIXED=$<BOOL:${TPW_PORT_FIX}>)
  add_test(NAME spritefringe COMMAND tpw_spritefringe_tests)
endif()
# With the fixes the sea test also checks the sea against the second ring's places (include/tpi_island_ring.h, a fix's own
# header): tpw-port builds the test from its override (overrides/assets/tests/), which finds its fixture beside the
# submodule's copy (devtools/split/export_split.py).
if(TPW_BUILD_ASSETS_TESTS AND TPW_PORT_FIX)
  target_include_directories(tpw_tpi_lobby_sea_tests PRIVATE ${TPW_INCLUDE_DIR} ${TPW_DECOMP_DIR}/assets/tests)
endif()
if(TPW_BUILD_LAUNCHER)
  if(NOT TPW_LINUX AND NOT ANDROID)   # Linux and Android supply their own OpenGL entry points
    find_package(OpenGL QUIET)
  endif()
  find_package(Python3 COMPONENTS Interpreter QUIET)
endif()
if(TPW_BUILD_LAUNCHER AND (OpenGL_FOUND OR TPW_LINUX OR ANDROID) AND Python3_FOUND)
  # SDL3 is built from source here (third_party/SDL3, static), never taken from the host: only the system's own frameworks
  # and libraries are linked, and no copy of SDL, libusb or the like that the host has is looked for.
  if(ANDROID)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(TPW_SDL_LIBRARY SDL3-shared)
    set(TPW_SDL_SYMBOLS --dynamic-provides)
  else()
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(TPW_SDL_LIBRARY SDL3-static)
    set(TPW_SDL_SYMBOLS --provides)
  endif()
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
  set(SDL_UNINSTALL OFF CACHE BOOL "" FORCE)
  set(SDL_HIDAPI_LIBUSB OFF CACHE BOOL "" FORCE)
  # SDL 3.4 stops at a missing X11 extension; XTest is the one the build's packages leave out, and 3.4.20 uses it for
  # nothing (X11_InitXTest is compiled out), so it is off rather than one more package to install.
  set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)
  if(ANDROID)
    # The desktop vendor tree omits SDL's Android backend and Activity sources.
    include(FetchContent)
    FetchContent_Declare(tpw_android_sdl
      URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz
      URL_HASH SHA256=f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f
      BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/SDL3")
    FetchContent_MakeAvailable(tpw_android_sdl)
    set(TPW_ANDROID_SDL_SOURCE_DIR "${tpw_android_sdl_SOURCE_DIR}" CACHE INTERNAL "SDL Java sources for packaging")
  else()
    add_subdirectory(third_party/SDL3 SDL3 EXCLUDE_FROM_ALL)
    # SDL names two folders of its own as -idirafter (the EGL and GLES headers it brings) and -isystem ones (the Wayland
    # protocols' headers it generates), which CPATH's come before: another copy in /usr/local/include would be read in
    # their place (tpw-port #142). They are made -I ones here, so SDL's own files stay as published. The second goes
    # through the options, since CMake keeps a folder once named SYSTEM so. ctest "bundled_header_folders" checks it.
    get_target_property(sdl_options ${TPW_SDL_LIBRARY} COMPILE_OPTIONS)
    list(FILTER sdl_options EXCLUDE REGEX "-idirafter.*/src/video/khronos")
    get_target_property(sdl_folders ${TPW_SDL_LIBRARY} INCLUDE_DIRECTORIES)
    set(sdl_wayland ${CMAKE_CURRENT_BINARY_DIR}/SDL3/wayland-generated-protocols)
    if(sdl_wayland IN_LIST sdl_folders)
      list(REMOVE_ITEM sdl_folders ${sdl_wayland})
      list(APPEND sdl_options "SHELL:-I \"${sdl_wayland}\"")
    endif()
    set_target_properties(${TPW_SDL_LIBRARY} PROPERTIES COMPILE_OPTIONS "${sdl_options}" INCLUDE_DIRECTORIES "${sdl_folders}")
    target_include_directories(${TPW_SDL_LIBRARY} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/SDL3/src/video/khronos)
  endif()
  target_compile_options(${TPW_SDL_LIBRARY} PRIVATE -w)   # SDL's C is not ours to warn about
  file(GLOB TPW_PLATFORM_SOURCES CONFIGURE_DEPENDS platform/*.cpp ${TPW_DECOMP_DIR}/platform/*.cpp)
  list(REMOVE_DUPLICATES TPW_PLATFORM_SOURCES)
  add_library(tpw_platform STATIC ${TPW_PLATFORM_SOURCES})
  target_include_directories(tpw_platform PUBLIC ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_include_directories(tpw_platform PRIVATE ${TPW_DECOMP_DIR}/assets)   # gold_rides.cpp's gold_ride_table.h
  target_link_libraries(tpw_platform PUBLIC SDL3::SDL3)
  target_link_libraries(tpw_platform PRIVATE ZLIB::ZLIB)   # platform/online_ftp.cpp's park checks
  if(NOT TPW_LINUX AND NOT ANDROID)
    target_link_libraries(tpw_platform PUBLIC OpenGL::GL)
  endif()
  target_compile_definitions(tpw_platform PRIVATE GL_SILENCE_DEPRECATION)
  # The IJG's libjpeg 6b (third_party/libjpeg-6b, see its NOTE.md): the game's JPEG calls (platform/jpeg_bridge.cpp) run on it. Its
  # headers are only the platform layer's own; the unit test libraries never compile it (they fake the calls).
  enable_language(C)
  add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/third_party/libjpeg-6b ${CMAKE_CURRENT_BINARY_DIR}/third_party/libjpeg-6b)
  target_link_libraries(tpw_platform PRIVATE tpw_libjpeg)
  if(APPLE)
    # platform/gdi.cpp draws the signs' text with CoreText into a CoreGraphics bitmap.
    target_link_libraries(tpw_platform PUBLIC "-framework CoreText" "-framework CoreGraphics" "-framework CoreFoundation" objc)
  elseif(WIN32)
    # The WIN32 parts of this file: Windows port contributed by samueleagle91 (tpw-port PR #1).
    # The signs' text is drawn with stb_truetype (third_party/stb, platform/gdi_text_stb.cpp, the Windows and Linux
    # builds' file) in place of CoreText (platform/gdi_text.cpp). The POSIX calls MinGW lacks come from platform/win: its
    # headers, and posix_win.h ahead of every file (quoted inside SHELL:, which splits at spaces, so a clone in a folder
    # with a space builds). The sockets are Windows' (platform/winsock.cpp), and gluBuild2DMipmaps, in the Mac's OpenGL
    # framework, is glu32's.
    get_target_property(platform_sources tpw_platform SOURCES)
    list(REMOVE_ITEM platform_sources ${CMAKE_CURRENT_SOURCE_DIR}/platform/gdi_text.cpp)
    set_property(TARGET tpw_platform PROPERTY SOURCES ${platform_sources})
    target_include_directories(tpw_platform PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
    target_include_directories(tpw_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform/win)
    target_compile_options(tpw_platform PRIVATE "SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/platform/win/posix_win.h\"")
    target_link_libraries(tpw_platform PUBLIC ws2_32 glu32)
    # platform/log_export.cpp: the Downloads folder is a Known Folder (SHGetKnownFolderPath, shell32; CoTaskMemFree, ole32).
    target_link_libraries(tpw_platform PUBLIC shell32 ole32)
  elseif(TPW_LINUX OR ANDROID)
    # The signs' text is drawn with stb_truetype (platform/gdi_text_stb.cpp, as on Windows) in place of CoreText. The Mac's
    # thread quality-of-service header is platform/linux/pthread/qos.h, over platform/host_linux.cpp. Every OpenGL call
    # the game makes is the platform layer's own (platform/gl_entry.cpp): it goes to the system's OpenGL, which SDL opens
    # at run time, or, when the player chooses it and it can draw, to the port's Vulkan renderer (platform/vulkan/, with
    # the vendored Vulkan headers of third_party/vulkan; the loader is opened at run time through SDL);
    # gluBuild2DMipmaps is built there too. So no Vulkan, OpenGL or GLU
    # library is linked, and the only libraries of the system in the launcher are the C and C++ runtimes and SDL's (dl,
    # pthread).
    get_target_property(platform_sources tpw_platform SOURCES)
    list(REMOVE_ITEM platform_sources ${CMAKE_CURRENT_SOURCE_DIR}/platform/gdi_text.cpp)
    set_property(TARGET tpw_platform PROPERTY SOURCES ${platform_sources})
    file(GLOB TPW_VULKAN_SOURCES CONFIGURE_DEPENDS platform/vulkan/*.cpp)
    target_sources(tpw_platform PRIVATE ${TPW_VULKAN_SOURCES})
    target_compile_definitions(tpw_platform PUBLIC TPW_HAVE_VULKAN=1)
    target_include_directories(tpw_platform PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb
                               ${CMAKE_CURRENT_SOURCE_DIR}/third_party/vulkan/include)
    target_include_directories(tpw_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform/linux)
    find_package(Threads REQUIRED)
    target_link_libraries(tpw_platform PUBLIC ${CMAKE_DL_LIBS} Threads::Threads)
  endif()

  # The game's films (the Mac CD's QuickTime ones, Sorenson video, or the PC CD's EA .TGQ ones, EA TQI video) play
  # through FFmpeg (platform/quicktime.cpp), built from source here (third_party/ffmpeg: a trimmed FFmpeg, LGPL 2.1 or
  # later); no copy on the host is ever looked for. With TPW_MOVIES off the game skips its films.
  option(TPW_MOVIES "Play the game's films (FFmpeg, built from third_party/ffmpeg)" ON)
  set(TPW_MOVIE_SYSLIBS)
  if(TPW_MOVIES)
    enable_language(C)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg ffmpeg)
    target_compile_definitions(tpw_platform PRIVATE TPW_HAVE_FFMPEG=1)
    target_link_libraries(tpw_platform PUBLIC tpw_ffmpeg)
    # The generator must not stand in for FFmpeg's functions.
    if(ANDROID)
      set(TPW_MOVIE_SYSLIBS --dynamic-provides $<TARGET_FILE:tpw_ffmpeg>)
    else()
      set(TPW_MOVIE_SYSLIBS --provides $<TARGET_FILE:tpw_ffmpeg>)
    endif()
    set(TPW_MOVIE_TARGET tpw_ffmpeg)
    message(STATUS "tpw: films play (FFmpeg 9.0.2, third_party/ffmpeg)")
  endif()

  add_library(tpw_launcher_objects OBJECT launcher/main.cpp launcher/app_bundle.cpp launcher/app_icon.cpp launcher/app_icon_standin.cpp launcher/asset_packs.cpp
              launcher/game_app.cpp launcher/game_app_mac.cpp launcher/game_app_win.cpp launcher/installed_icon.cpp launcher/pending_manual.cpp launcher/ps1_refresh.cpp launcher/tpi_refresh.cpp
              launcher/static_init.cpp launcher/startup.cpp launcher/sam_originals.cpp launcher/window_state.cpp)
  if(ANDROID)
    target_sources(tpw_launcher_objects PRIVATE launcher/android/android_main.cpp launcher/android/android_import.cpp
                   platform/android/interface_scale.cpp platform/android/mobile_controls.cpp)
    if(TPW_MOVIES)
      target_compile_definitions(tpw_launcher_objects PRIVATE TPW_ANDROID_MOVIES=1)
    endif()
  endif()
  target_include_directories(tpw_launcher_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
  if(APPLE)
    # The game's own application (launcher/game_app.h) is opened through NSWorkspace, whose completion handler is a block.
    set_source_files_properties(launcher/game_app_mac.cpp PROPERTIES COMPILE_OPTIONS -fblocks)
  endif()
  # main.cpp opens the launcher's own window (tpw_launcher_ui, below) when no --game is given.
  target_link_libraries(tpw_launcher_objects PRIVATE SDL3::SDL3 tpw_launcher_ui)
  if(WIN32)
    target_include_directories(tpw_launcher_objects PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/win)   # dlfcn.h
  endif()
  # The build the log file's first line and --version name: `git describe` of this tree when configured, "unknown" when
  # there is no git or no repository (a source archive). Only ever a hint for a bug report; never fails the build.
  set(TPW_LAUNCHER_BUILD unknown)
  find_package(Git QUIET)
  if(GIT_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                    OUTPUT_VARIABLE tpw_describe OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE tpw_describe_result ERROR_QUIET)
    if(tpw_describe_result EQUAL 0 AND tpw_describe MATCHES "^[A-Za-z0-9._+-]+$")
      set(TPW_LAUNCHER_BUILD ${tpw_describe})
    endif()
  endif()
  target_compile_definitions(tpw_launcher_objects PRIVATE TPW_LAUNCHER_BUILD="${TPW_LAUNCHER_BUILD}")

  # SDL3 and zlib's inflate (src/bullfrog/LbZLib.cpp) come from the static libraries built here (--provides), so the
  # generator must not stand in for them; nor for the launcher window's library and the importer under it.
  if(APPLE)
    set(TPW_STUB_SYSLIBS --syslib /System/Library/Frameworks/OpenGL.framework/OpenGL)
  elseif(WIN32)
    # MinGW's C runtime is partly static (libmingw32, libmingwex) and its DLLs are linked through import libraries, so
    # the generator reads those as it reads the other static libraries. The toolchain's demangler is llvm-cxxfilt.
    get_filename_component(nm_dir ${CMAKE_NM} DIRECTORY)
    find_program(TPW_CXXFILT NAMES c++filt llvm-cxxfilt HINTS ${nm_dir} REQUIRED)
    set(TPW_STUB_SYSLIBS --cxxfilt ${TPW_CXXFILT})
    # The libraries' folders come from the compiler itself, read as UTF-8. CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES alone is
    # not enough: CMake decodes the compiler's output in the console code page when it probes them, so under a user
    # folder with an accented letter they are garbled (tpw-port #124), nothing was found, and the generator stood in for
    # the C runtime ("illegal initializer" on atexit in stubs_generated.cpp). Now a library not found fails here.
    execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-search-dirs OUTPUT_VARIABLE tpw_search_dirs
                    RESULT_VARIABLE tpw_search_result ERROR_QUIET ENCODING UTF-8)
    set(tpw_win_lib_dirs)
    set(tpw_win_lib_hints)
    if(tpw_search_result EQUAL 0 AND tpw_search_dirs MATCHES "(^|\n)libraries: =([^\r\n]*)")
      file(TO_CMAKE_PATH "${CMAKE_MATCH_2}" tpw_win_lib_dirs)
    endif()
    foreach(dir IN LISTS tpw_win_lib_dirs CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES)
      get_filename_component(dir "${dir}" ABSOLUTE)
      if(IS_DIRECTORY "${dir}")
        list(APPEND tpw_win_lib_hints "${dir}")
      endif()
    endforeach()
    list(REMOVE_DUPLICATES tpw_win_lib_hints)
    foreach(lib mingw32 mingwex ucrt kernel32 user32 gdi32 opengl32 glu32 advapi32 shell32 ole32 oleaut32 imm32 winmm
                version setupapi ws2_32 c++ unwind)
      find_library(TPW_WIN_LIB_${lib} NAMES ${lib} HINTS ${tpw_win_lib_hints} NO_DEFAULT_PATH)
      if(NOT TPW_WIN_LIB_${lib})
        list(JOIN tpw_win_lib_hints "\n    " tpw_tried)
        message(FATAL_ERROR "The library lib${lib} of the compiler ${CMAKE_CXX_COMPILER} was not found. "
                            "Folders tried:\n    ${tpw_tried}\n(-print-search-dirs exit code: ${tpw_search_result})")
      endif()
      list(APPEND TPW_STUB_SYSLIBS --provides ${TPW_WIN_LIB_${lib}})
    endforeach()
  elseif(ANDROID)
    get_filename_component(TPW_NDK_BIN ${CMAKE_NM} DIRECTORY)
    get_filename_component(TPW_NDK_TOOLCHAIN ${TPW_NDK_BIN} DIRECTORY)
    string(REGEX REPLACE "[0-9]+$" "" TPW_ANDROID_TRIPLE "${CMAKE_CXX_COMPILER_TARGET}")
    string(REPLACE "-none-" "-" TPW_ANDROID_TRIPLE "${TPW_ANDROID_TRIPLE}")
    string(REGEX MATCH "[0-9]+$" TPW_ANDROID_API "${CMAKE_CXX_COMPILER_TARGET}")
    set(TPW_NDK_LIBS ${TPW_NDK_TOOLCHAIN}/sysroot/usr/lib/${TPW_ANDROID_TRIPLE})
    find_program(TPW_CXXFILT NAMES llvm-cxxfilt PATHS ${TPW_NDK_BIN} NO_DEFAULT_PATH REQUIRED)
    set(TPW_STUB_SYSLIBS --no-host-libs --elf --cxxfilt ${TPW_CXXFILT})
    foreach(lib c m dl android log)
      list(APPEND TPW_STUB_SYSLIBS --dynamic-provides ${TPW_NDK_LIBS}/${TPW_ANDROID_API}/lib${lib}.so)
    endforeach()
    list(APPEND TPW_STUB_SYSLIBS --provides ${TPW_NDK_LIBS}/libc++_static.a
                --provides ${TPW_NDK_LIBS}/libc++abi.a
                --provides ${TPW_NDK_LIBS}/${TPW_ANDROID_API}/crtbegin_so.o)
  elseif(TPW_LINUX)
    # The OpenGL calls are the platform layer's own (platform/gl_entry.cpp), and the C and C++ runtimes are dlsym'ed by the
    # generator; the part of glibc that is linked statically into every program (libc_nonshared.a: atexit, among others)
    # is read as a static library, so that its functions get no stand-in.
    set(TPW_STUB_SYSLIBS)
    execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=libc_nonshared.a OUTPUT_VARIABLE tpw_libc_nonshared
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(EXISTS "${tpw_libc_nonshared}")
      set(TPW_STUB_SYSLIBS --provides ${tpw_libc_nonshared})
    endif()
  else()
    set(TPW_STUB_SYSLIBS --syslib libGL.so.1)
  endif()
  set(TPW_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_generated.cpp)
  # gen_stubs takes its arguments from a file, one per line (UTF-8), and the command line holds only that file's name. On
  # Windows a command line that long would make CMake's Ninja generator run it from a .bat file, and cmd reads a .bat file
  # in the console's code page, so a build folder with an accented letter in its path broke there (tpw-port #124).
  function(tpw_gen_stubs out objects comment)
    set(args_file ${out}.args)
    list(JOIN TPW_STUB_SYSLIBS "\n" syslibs)
    list(JOIN TPW_MOVIE_SYSLIBS "\n" movie_syslibs)
    file(GENERATE OUTPUT ${args_file} CONTENT "--out\n${out}\n--include-dir\n${TPW_INCLUDE_DIR}\n--nm\n${CMAKE_NM}
${TPW_SDL_SYMBOLS}\n$<TARGET_FILE:${TPW_SDL_LIBRARY}>\n--provides\n$<TARGET_FILE:tpw_zlib>\n--provides\n$<TARGET_FILE:tpw_libjpeg>
--provides\n$<TARGET_FILE:tpw_launcher_ui>\n--provides\n$<TARGET_FILE:tpw_assets>\n${syslibs}\n${movie_syslibs}
$<TARGET_FILE:tpw>\n$<TARGET_FILE:tpw_platform>\n$<JOIN:$<TARGET_OBJECTS:${objects}>,\n>\n")
    add_custom_command(
      OUTPUT ${out}
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/launcher/gen_stubs.py @${args_file}
      DEPENDS tpw tpw_platform ${TPW_SDL_LIBRARY} tpw_zlib tpw_libjpeg tpw_launcher_ui tpw_assets ${TPW_MOVIE_TARGET} $<TARGET_OBJECTS:${objects}>
              launcher/gen_stubs.py ${args_file}
      VERBATIM
      COMMENT "${comment}")
  endfunction()
  tpw_gen_stubs(${TPW_STUBS} tpw_launcher_objects "Generating stand-ins for untranslated and unimplemented functions")
  if(ANDROID)
    add_library(tpw_launcher SHARED $<TARGET_OBJECTS:tpw_launcher_objects> ${TPW_STUBS})
  else()
    add_executable(tpw_launcher $<TARGET_OBJECTS:tpw_launcher_objects> ${TPW_STUBS})
  endif()
  target_include_directories(tpw_launcher PRIVATE ${TPW_INCLUDE_DIR} launcher)
  target_link_libraries(tpw_launcher PRIVATE tpw tpw_platform tpw_launcher_ui)
  if(TPW_LINUX)
    # GNU ld reads each static library once, in order: the game functions only the platform layer calls (the JPEG loader's
    # constructor body, a mail attachment's) are asked for after libtpw.a has gone by, so it is read once more at the end.
    target_link_libraries(tpw_launcher PRIVATE $<TARGET_FILE:tpw>)
    # The C++ runtime goes into the launcher, so that it needs only the C library of the machine it runs on: the file
    # built on one distribution runs on another with a glibc as new. Off, the launcher uses the machine's libstdc++ and
    # libgcc_s, as a distribution's package would.
    option(TPW_STATIC_RUNTIME "Link libstdc++ and libgcc into the launcher, so it needs only glibc" ON)
    if(TPW_STATIC_RUNTIME)
      target_link_options(tpw_launcher PRIVATE -static-libstdc++ -static-libgcc)
    endif()
  endif()
  if(WIN32)
    # A Windows app, not a console one: started from Explorer it opens no console window, and what it prints goes into
    # the log file, logs/launcher.log (launcher/main.cpp, platform/host_win.h). Its symbols are exported, so that the game's
    # dlsym(RTLD_DEFAULT, ...) of its own functions finds them (platform/win/dlfcn.h).
    set_target_properties(tpw_launcher PROPERTIES WIN32_EXECUTABLE ON)
    target_link_options(tpw_launcher PRIVATE -Wl,--export-all-symbols)
  endif()

  # What can be checked of the platform layer without a display (path mapping, key
  # tables, string helpers): ctest runs it.
  enable_testing()
  add_executable(tpw_platform_tests platform/tests/platform_tests.cpp)
  # TestSound drives the real CSprocketsModule (platform/sound_module.cpp) over the real TbSoundSystemModule base; the pipe
  # channel it pulls from is the test program's own fake, so the game library is not linked.
  # The player's mail files (unit v5L48): the real SaveStream and outbox stream glue, on the user folder's paths. The
  # tests build only those functions of their src files (platform/tests/platform_tests_keep.cmake).
  include(platform/tests/platform_tests_keep.cmake)
  list(TRANSFORM TPW_PLATFORM_TESTS_SOURCES PREPEND ${TPW_DECOMP_DIR}/src/)
  target_sources(tpw_platform_tests PRIVATE ${TPW_PLATFORM_TESTS_SOURCES})
  target_include_directories(tpw_platform_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  tpw_slice(TARGET tpw_platform_tests NAME platform_tests KEEP ${TPW_PLATFORM_TESTS_KEEP})
  target_link_libraries(tpw_platform_tests PRIVATE tpw_platform)
  add_test(NAME platform COMMAND tpw_platform_tests)
  # The test runs' fixed clock (TPW_FIXED_CLOCK, platform/sams_core.cpp), which is read once a run: a run of its own.
  add_test(NAME fixed_clock COMMAND tpw_platform_tests --fixed-clock)
  set_tests_properties(fixed_clock PROPERTIES ENVIRONMENT "TPW_FIXED_CLOCK=1000")
  if(WIN32)
    # Its src files are cut by tpw-decomp's slicer, which runs on libclang, and llvm-mingw ships none: on Windows the
    # tests are made when TPW_LIBCLANG names one (an LLVM release's bin/libclang.dll), and the slicer runs through
    # devtools/slicer_win.py, by way of a script written here that gives it that libclang. The script carries the
    # wrapper's hash, so a change to the wrapper cuts the copies again.
    set(TPW_LIBCLANG "$ENV{TPW_LIBCLANG}" CACHE FILEPATH "libclang.dll, for the platform tests' slicer on Windows")
    if(EXISTS "${TPW_LIBCLANG}")
      set(wrapper ${CMAKE_CURRENT_SOURCE_DIR}/devtools/slicer_win.py)
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${wrapper})
      file(SHA1 ${wrapper} wrapper_sha1)
      set(runner ${CMAKE_CURRENT_BINARY_DIR}/slicer_win_run.py)
      file(WRITE ${runner}.new "# Written by CMakeLists.txt: devtools/slicer_win.py (${wrapper_sha1}) with this build's libclang.\n"
                               "import os, runpy\n"
                               "os.environ[\"TPW_LIBCLANG\"] = r\"${TPW_LIBCLANG}\"\n"
                               "runpy.run_path(r\"${wrapper}\", run_name=\"__main__\")\n")
      configure_file(${runner}.new ${runner} COPYONLY)
      set_property(GLOBAL PROPERTY TPW_SLICER ${runner})
    else()
      set_target_properties(tpw_platform_tests PROPERTIES EXCLUDE_FROM_ALL ON)
      set_tests_properties(platform fixed_clock PROPERTIES DISABLED ON)
      message(STATUS "tpw: platform tests not made (TPW_LIBCLANG names no libclang.dll)")
    endif()
  elseif(TPW_LINUX)
    # The same on Linux, where a GCC build has no libclang beside the compiler: the tests are made when a libclang is
    # found, the distribution's (libclang-NN-dev or libclang1-NN on Debian and Ubuntu, /usr/lib/llvm-NN/lib) or the one
    # TPW_LIBCLANG names, and the slicer runs through devtools/slicer_linux.py, which gives it that libclang and clang's
    # resource folder beside it.
    set(TPW_LIBCLANG "$ENV{TPW_LIBCLANG}" CACHE FILEPATH "libclang (a .so), for the platform tests' slicer on Linux")
    set(tpw_libclang "${TPW_LIBCLANG}")
    if(NOT EXISTS "${tpw_libclang}")
      file(GLOB tpw_libclang_candidates /usr/lib/llvm-*/lib/libclang-*.so.* /usr/lib/llvm-*/lib/libclang.so.* /usr/lib/*/libclang-*.so.*
           /usr/lib64/libclang.so.* /usr/lib/libclang.so.* /usr/local/lib/libclang.so.*)
      list(FILTER tpw_libclang_candidates EXCLUDE REGEX "libclang-cpp")
      if(tpw_libclang_candidates)
        list(SORT tpw_libclang_candidates COMPARE NATURAL ORDER DESCENDING)
        list(GET tpw_libclang_candidates 0 tpw_libclang)
      endif()
    endif()
    if(EXISTS "${tpw_libclang}")
      set(wrapper ${CMAKE_CURRENT_SOURCE_DIR}/devtools/slicer_linux.py)
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${wrapper})
      file(SHA1 ${wrapper} wrapper_sha1)
      set(runner ${CMAKE_CURRENT_BINARY_DIR}/slicer_linux_run.py)
      file(WRITE ${runner}.new "# Written by CMakeLists.txt: devtools/slicer_linux.py (${wrapper_sha1}) with this build's libclang.\n"
                               "import os, runpy\n"
                               "os.environ[\"TPW_LIBCLANG\"] = r\"${tpw_libclang}\"\n"
                               "runpy.run_path(r\"${wrapper}\", run_name=\"__main__\")\n")
      configure_file(${runner}.new ${runner} COPYONLY)
      set_property(GLOBAL PROPERTY TPW_SLICER ${runner})
      message(STATUS "tpw: platform tests sliced with ${tpw_libclang}")
    else()
      set_target_properties(tpw_platform_tests PROPERTIES EXCLUDE_FROM_ALL ON)
      set_tests_properties(platform fixed_clock PROPERTIES DISABLED ON)
      message(STATUS "tpw: platform tests not made (no libclang found; TPW_LIBCLANG names one)")
    endif()
  endif()
  # The tpw-mods mods (platform/mods.h, platform/mods.cmake: TPW_MODS_DIR, their catalog and tests), with the port's
  # fixes only: a build without them has no mods and no Mods box.
  if(TPW_PORT_FIX)
    include(platform/mods.cmake)
  else()
    get_target_property(platform_sources tpw_platform SOURCES)
    list(REMOVE_ITEM platform_sources ${CMAKE_CURRENT_SOURCE_DIR}/platform/mods.cpp)
    set_property(TARGET tpw_platform PROPERTY SOURCES ${platform_sources})
  endif()
  # The sound library's pools taken from on one thread and given back on another (the game and SDL's audio thread): no
  # object handed out twice. The program builds only the pools' functions of their src files (tests/host_sound_pools_keep.cmake),
  # cut by the same slicer as the platform tests, so it is made where they are. The original's pools are not locked (their
  # give-back ran at interrupt time), so ctest runs it only with the port's fixes; a build without them makes it, and it fails.
  find_package(Threads REQUIRED)
  add_executable(tpw_host_sound_pools ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sound_pools.cpp)
  include(${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sound_pools_keep.cmake)
  list(TRANSFORM TPW_SOUND_POOLS_SOURCES PREPEND ${TPW_DECOMP_DIR}/src/)
  target_sources(tpw_host_sound_pools PRIVATE ${TPW_SOUND_POOLS_SOURCES})
  target_include_directories(tpw_host_sound_pools PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_host_sound_pools PRIVATE Threads::Threads)
  tpw_slice(TARGET tpw_host_sound_pools NAME sound_pools KEEP ${TPW_SOUND_POOLS_KEEP})
  get_target_property(tpw_platform_tests_skipped tpw_platform_tests EXCLUDE_FROM_ALL)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_sound_pools PROPERTIES EXCLUDE_FROM_ALL ON)
  elseif(TPW_PORT_FIX)
    add_test(NAME sound_pools COMMAND tpw_host_sound_pools)
  endif()
  # Two MPEG decoders at work on two threads at once (a new sound's first pull on the game's thread, the sounds already playing
  # on SDL's audio thread; a crash report from a Linux player): each gives the samples it gives alone; and a layer II step
  # without a group table is a silent band, not a read through a null pointer. The program builds the whole decoder of its src
  # files (tests/host_sound_mpeg_threads_keep.cmake). The original's work areas are shared by all decoders (the Mac decoded one
  # sample at a time), so ctest runs it only with the port's fixes; a build without them makes it, and it fails.
  add_executable(tpw_host_sound_mpeg_threads ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sound_mpeg_threads.cpp)
  include(${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sound_mpeg_threads_keep.cmake)
  list(TRANSFORM TPW_SOUND_MPEG_THREADS_SOURCES PREPEND ${TPW_DECOMP_DIR}/src/)
  target_sources(tpw_host_sound_mpeg_threads PRIVATE ${TPW_SOUND_MPEG_THREADS_SOURCES})
  target_include_directories(tpw_host_sound_mpeg_threads PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_host_sound_mpeg_threads PRIVATE Threads::Threads)
  tpw_slice(TARGET tpw_host_sound_mpeg_threads NAME sound_mpeg_threads KEEP ${TPW_SOUND_MPEG_THREADS_KEEP})
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_sound_mpeg_threads PROPERTIES EXCLUDE_FROM_ALL ON)
  elseif(TPW_PORT_FIX)
    add_test(NAME sound_mpeg_threads COMMAND tpw_host_sound_mpeg_threads)
  endif()
  # The PCM samples of a streaming bank played by an endless sentence, the bank's file left at its end (the crash in Land of
  # Invention): each sample's own bytes, no read past the pull buffer, the chain of one pull bounded. The program builds only
  # the pipes' and codecs' functions of their src files (tests/host_sound_wavfile_keep.cmake). The original reads from the
  # wrong place and chains without end, so ctest runs it only with the port's fixes; a build without them makes it, and it fails.
  add_executable(tpw_host_sound_wavfile ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sound_wavfile.cpp)
  include(${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sound_wavfile_keep.cmake)
  list(TRANSFORM TPW_SOUND_WAVFILE_SOURCES PREPEND ${TPW_DECOMP_DIR}/src/)
  target_sources(tpw_host_sound_wavfile PRIVATE ${TPW_SOUND_WAVFILE_SOURCES})
  target_include_directories(tpw_host_sound_wavfile PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  tpw_slice(TARGET tpw_host_sound_wavfile NAME sound_wavfile KEEP ${TPW_SOUND_WAVFILE_KEEP})
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_sound_wavfile PROPERTIES EXCLUDE_FROM_ALL ON)
  elseif(TPW_PORT_FIX)
    add_test(NAME sound_wavfile COMMAND tpw_host_sound_wavfile)
  endif()
  # A streaming bank whose offsets point at music data (Theme Park Inc's Arabian Nights and Polar Zone music banks): every
  # sample's cache at most 0x2000 bytes, no new[] of 2 to 4 GB. The program builds only the streaming bank's functions of
  # src/sound/TbMMFileBank.cpp (the file, the bank's base and new[] are the test's). The original asks new[] for the
  # negative sizes taken as unsigned, so ctest runs it only with the port's fixes; a build without them makes it, and it fails.
  add_executable(tpw_host_sound_mmbank ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sound_mmbank.cpp ${TPW_DECOMP_DIR}/src/sound/TbMMFileBank.cpp
                 ${TPW_DECOMP_DIR}/src/bullfrog/TbRefRelease.cpp)
  target_include_directories(tpw_host_sound_mmbank PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  tpw_slice(TARGET tpw_host_sound_mmbank NAME sound_mmbank SOURCES sound/TbMMFileBank.cpp KEEP
            __ZN12TbMMFileBank12RegisterBankEPKcj   # TbMMFileBank::RegisterBank(char const*, unsigned int)
            __ZN12TbMMFileBank10DeregisterEv   # TbMMFileBank::Deregister()
            __ZN12TbMMFileBank14RetrieveSampleEPP14TbSampleHeaderj   # TbMMFileBank::RetrieveSample(TbSampleHeader**, unsigned int)
            __ZN12TbMMFileBank17GetSamplePositionEj   # TbMMFileBank::GetSamplePosition(unsigned int)
            __ZN12TbMMFileBank9GetHandleEv   # TbMMFileBank::GetHandle()
            __ZNK12TbMMFileBank6IsTypeEj   # TbMMFileBank::IsType(unsigned int) const
            __ZNK12TbMMFileBank11IsStreamingEv   # TbMMFileBank::IsStreaming() const
            __ZN12TbMMFileBankD1Ev)   # TbMMFileBank::~TbMMFileBank()
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_sound_mmbank PROPERTIES EXCLUDE_FROM_ALL ON)
  elseif(TPW_PORT_FIX)
    add_test(NAME sound_mmbank COMMAND tpw_host_sound_mmbank)
  endif()
  # A sentence's next sample that fails to start inside the pull (the hang in Arabian Nights): the running callback pipe is
  # not released under itself, its pool holds each block once, and the channel ends once. The program builds the same
  # functions as tpw_host_sound_wavfile and _TbSoundSampleCallback::CallsBackIn. The original deletes the running pipe twice,
  # so ctest runs it only with the port's fixes; a build without them makes it, and it fails.
  add_executable(tpw_host_sound_callback_release ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sound_callback_release.cpp)
  target_sources(tpw_host_sound_callback_release PRIVATE ${TPW_SOUND_WAVFILE_SOURCES})
  target_include_directories(tpw_host_sound_callback_release PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  # the test's own switch for the fixed path: the export takes TPW_PORT_FIX out of tests/, so the test cannot use it
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_sound_callback_release PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_sound_callback_release NAME sound_callback_release KEEP ${TPW_SOUND_WAVFILE_KEEP}
    __ZN22_TbSoundSampleCallback11CallsBackInEPK17TbSoundSamplePipe)   # _TbSoundSampleCallback::CallsBackIn(TbSoundSamplePipe const*)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_sound_callback_release PROPERTIES EXCLUDE_FROM_ALL ON)
  elseif(TPW_PORT_FIX)
    add_test(NAME sound_callback_release COMMAND tpw_host_sound_callback_release)
  endif()
  # Quitting with the park map open: the map's destroy message cancels its advisor message after the world is deleted. The
  # program builds only UIMain_CancelAdvisorMessage of src/game/ui/ui_main.cpp (the world and the advisor are the test's
  # stand-ins). The original asks the null world, so ctest runs it only with the port's fixes; a build without them fails.
  add_executable(tpw_host_map_quit ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_map_quit.cpp ${TPW_DECOMP_DIR}/src/game/ui/ui_main.cpp)
  target_include_directories(tpw_host_map_quit PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  if(WIN32)
    # ui_main.cpp includes dlfcn.h, which MinGW has no copy of: platform/win's, as the game library gets it (the slicer
    # indexes the file with this target's own include folders).
    target_include_directories(tpw_host_map_quit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/win)
  endif()
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_map_quit PRIVATE TPW_HOST_MAP_QUIT_GUARD)   # the test sets the fix's flag
  endif()
  tpw_slice(TARGET tpw_host_map_quit NAME map_quit KEEP __Z27UIMain_CancelAdvisorMessage14AdvisorMessage)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_map_quit PROPERTIES EXCLUDE_FROM_ALL ON)
  elseif(TPW_PORT_FIX)
    add_test(NAME map_quit COMMAND tpw_host_map_quit)
  endif()
  # The colours of the sky's cloud layers (yellow or magenta clouds): each grid point has the colour of its pixel of the
  # sky's colour picture. The program builds the real converter and only CSky::InitColors of src/engine/tb_sky.cpp. The
  # original draws them so too, so ctest runs it with and without the port's fixes.
  add_executable(tpw_host_sky_colours ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_sky_colours.cpp ${TPW_DECOMP_DIR}/src/engine/tb_sky.cpp
                 ${TPW_DECOMP_DIR}/platform/upixels.cpp)
  target_include_directories(tpw_host_sky_colours PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  tpw_slice(TARGET tpw_host_sky_colours NAME sky_colours SOURCES engine/tb_sky.cpp KEEP __ZN4CSky10InitColorsEv)   # CSky::InitColors()
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_sky_colours PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME sky_colours COMMAND tpw_host_sky_colours)
  endif()
  # A sound bank's reference count raised by the game and lowered by SDL's audio thread at once: no change lost. The program
  # builds src/bullfrog/TbRefRelease.cpp whole (it holds only the count). The original counts with a plain load and store, so
  # ctest runs it only with the port's fixes; a build without them makes it, and it fails.
  add_executable(tpw_host_ref_count ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_ref_count.cpp ${TPW_DECOMP_DIR}/src/bullfrog/TbRefRelease.cpp)
  target_include_directories(tpw_host_ref_count PRIVATE ${TPW_INCLUDE_DIR})
  target_link_libraries(tpw_host_ref_count PRIVATE Threads::Threads)
  if(TPW_PORT_FIX)
    add_test(NAME ref_count COMMAND tpw_host_ref_count)
  endif()
  # The game's file calls from two threads (platform/file_handles.cpp): the game opens and closes files while the sound reads
  # its own, by reference number and by handle, and closes a file the sound is reading. The program builds that file whole;
  # the paths are the test's. The platform layer's own code, so ctest runs it with and without the port's fixes.
  add_executable(tpw_host_file_handles_threads ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_file_handles_threads.cpp
                 ${CMAKE_CURRENT_SOURCE_DIR}/platform/file_handles.cpp)
  target_include_directories(tpw_host_file_handles_threads PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  if(WIN32)
    target_include_directories(tpw_host_file_handles_threads PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/platform/win)
    target_compile_options(tpw_host_file_handles_threads PRIVATE "SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/platform/win/posix_win.h\"")
  endif()
  target_link_libraries(tpw_host_file_handles_threads PRIVATE Threads::Threads)
  add_test(NAME file_handles_threads COMMAND tpw_host_file_handles_threads)
  set_tests_properties(file_handles_threads PROPERTIES TIMEOUT 120)   # a walk of a broken table may never end
  # The launcher's "W A S D move the camera" (the port's fix wasd-camera, include/port_wasd.h): which camera key each of the four
  # presses, over the park and in first person, on another layout and with a modifier. The original has no such function, so
  # the program is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_wasd_camera ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_wasd_camera.cpp)
    target_include_directories(tpw_host_wasd_camera PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    add_test(NAME wasd_camera COMMAND tpw_host_wasd_camera)
    # The same through the real run loop (platform/gamework.cpp, the port's fix wasd-stuck): a held A with another key
    # pressed and let go before it, as --hold and the host's key events send them, leaves no camera key down.
    add_executable(tpw_host_wasd_keys ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_wasd_keys.cpp)
    target_include_directories(tpw_host_wasd_keys PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    target_link_libraries(tpw_host_wasd_keys PRIVATE tpw_platform)
    add_test(NAME wasd_keys COMMAND tpw_host_wasd_keys)
    # The pointer after a trip to another window (the port's fix focuspointer, tpw-port PR #133 by samueleagle91): the real
    # run loop with the host's pointer and focus events, the game dropping moves while inactive as its UI does.
    add_executable(tpw_host_focus_pointer ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_focus_pointer.cpp)
    target_include_directories(tpw_host_focus_pointer PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    target_link_libraries(tpw_host_focus_pointer PRIVATE tpw_platform)
    add_test(NAME focus_pointer COMMAND tpw_host_focus_pointer)
    # Letters typed into an edit box keep their order (the port's fix typing-order, tpw-port PR #132 by samueleagle91): the
    # real run loop with the launcher's choice of keys that stay down together (PortKeyTogetherFor, include/port_wasd.h) and
    # an edit box that has the keyboard or takes it while keys are held, with Free camera, W A S D or Several keys at once.
    add_executable(tpw_host_typing_order ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_typing_order.cpp)
    target_include_directories(tpw_host_typing_order PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    target_link_libraries(tpw_host_typing_order PRIVATE tpw_platform)
    add_test(NAME typing_order COMMAND tpw_host_typing_order)
  endif()
  # The launcher's "Free camera" (the port's fix freecam, include/PortFreeCamera.h), its input side and math: the keys, the
  # trackpad's swipes and pinch, the drags, the tilt for a zoom, the easing and the ground floor. The original has no such
  # functions, so the program is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_free_camera ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_free_camera.cpp)
    target_include_directories(tpw_host_free_camera PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    add_test(NAME free_camera COMMAND tpw_host_free_camera)
  endif()
  # The Free camera from a gamepad (the port's fix gamepad, include/PortFreeCamera.h): SDL's standard layout's axis levels
  # and buttons fed in, and the deltas, fly shares and camera table keys they give checked (the dead zone, the curve, the
  # frame's ms, the settings). Made only with the port's fixes, as free_camera is.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_gamepad ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_gamepad.cpp)
    target_include_directories(tpw_host_gamepad PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    add_test(NAME gamepad COMMAND tpw_host_gamepad)
  endif()
  # The TPI Worlds and Rides mod's second ring of islands (TPW_MOD_HOOK tpi_islands, include/tpi_island_ring.h): which ring a
  # world is in, where the arrows go inside a ring, where Tab lands, and that ring two stands out of ring one's fog. The original
  # has one ring, so the program is made only with the port's fixes. No game data.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_island_ring ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_island_ring.cpp)
    target_include_directories(tpw_host_tpi_island_ring PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    add_test(NAME tpi_island_ring COMMAND tpw_host_tpi_island_ring)
  endif()
  # The ps1-rides mod's repair of parks saved with its 0.4.0 rides (TPW_MOD_HOOK ps1_save_repair, include/Ps1SaveRepair.h)
  # on a stand-in for the map's cells: each way a door moved, a door with nothing to join, and a second run that changes
  # nothing. The original has no such repair, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_ps1_save_repair ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_ps1_save_repair.cpp)
    target_include_directories(tpw_host_ps1_save_repair PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME ps1_save_repair COMMAND tpw_host_ps1_save_repair)
  endif()
  # The ps1-rides mod's starting turn of its rides picked from Buy Ride (TPW_MOD_HOOK ps1_pick_rotation,
  # include/Ps1PickRotation.h): each rotation with no ride held and with a PC or a PlayStation ride held, and the
  # player's steps (pick, turn, pick again, place). The original has no such turn, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_ps1_pick_rotation ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_ps1_pick_rotation.cpp)
    target_include_directories(tpw_host_ps1_pick_rotation PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME ps1_pick_rotation COMMAND tpw_host_ps1_pick_rotation)
  endif()
  # The walk over a park's ride records before its modules are read (fix heldpark, include/SavedRideTypes.h): a ride type
  # no loaded type carries is found, alone or followed by another, past an old autosave's ride preview, on made-up modules
  # read both ways round. The original has no such walk, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_saved_ride_types ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_saved_ride_types.cpp)
    target_include_directories(tpw_host_saved_ride_types PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME saved_ride_types COMMAND tpw_host_saved_ride_types)
  endif()
  # The record of mods in a saved park (fix savedmods, include/SavedMods.h) and the launcher's note of a refused park
  # (launcher/ui/held_park.h): what is written, what a damaged or later record does, which mods a park needs, and when the
  # launcher offers to turn them on. No game data and no file.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_saved_mods ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_saved_mods.cpp)
    target_include_directories(tpw_host_saved_mods PRIVATE ${TPW_INCLUDE_DIR} launcher/ui)
    add_test(NAME saved_mods COMMAND tpw_host_saved_mods)
  endif()
  # The PS2 Guest Models mod's pure helpers (TPW_MOD_HOOK ps2_characters, include/Ps2Characters.h): the sprite sets'
  # models, the actions' clips, the render side's hash, a model's anchor and facing, the sprite's edges lifted onto the
  # view's up axis and the TGA reader, on synthetic packs. The original has no such mod, so it is made only with the
  # port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_ps2_characters ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_ps2_characters.cpp)
    target_include_directories(tpw_host_ps2_characters PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME ps2_characters COMMAND tpw_host_ps2_characters)
  endif()
  # The TPI Worlds and Rides mod's hook helpers (TPW_MOD_HOOK tpi_worlds, include/TpiWorlds.h): the world table and its
  # lookups, each title's gate words, the settings file's theme numbers, and the wide-text helpers the hooks answer with,
  # without game data. The original has no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_worlds ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_worlds.cpp)
    target_include_directories(tpw_host_tpi_worlds PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_worlds COMMAND tpw_host_tpi_worlds)
  endif()
  # TPW_MOD_HOOK tpi_worlds: synthetic footbridge floors, path joins at both mouths, and guest walks without saved links.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_footbridge ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_footbridge.cpp)
    target_include_directories(tpw_host_tpi_footbridge PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_footbridge COMMAND tpw_host_tpi_footbridge)
    # Cleared tunnel ground beside the unchanged floor route: heights, ownership, reload and movement separation.
    add_executable(tpw_host_tpi_tunnel_top ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_tunnel_top.cpp)
    target_include_directories(tpw_host_tpi_tunnel_top PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_tunnel_top COMMAND tpw_host_tpi_tunnel_top)
    # A path crossing over the tunnel's fixed floor: its columns, the two walker layers, lifts and shadows.
    add_executable(tpw_host_tpi_tunnel_cross ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_tunnel_cross.cpp)
    target_include_directories(tpw_host_tpi_tunnel_cross PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_tunnel_cross COMMAND tpw_host_tpi_tunnel_cross)
  endif()
  # TPW_MOD_HOOK tpi_worlds: a footbridge's sides are walls (MAP_wall_in_way), so a guest's walk through a made-up tunnel
  # reaches exactly its floor and the paths at both mouths.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_footbridge_walls ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_footbridge_walls.cpp)
    target_include_directories(tpw_host_tpi_footbridge_walls PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_footbridge_walls COMMAND tpw_host_tpi_footbridge_walls)
  endif()
  # The TPI Worlds and Rides mod's broken music samples (TPW_MOD_HOOK tpi_worlds, include/TpiSoundStandIns.h): which
  # .sdt headers are a sample's, and the samples of an event that stand in for the ones a bank does not have (laid out as
  # Arabian Nights' and Polar Zone's park music), without game data. The original has no such mod, so it is made only
  # with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_sound_stand_ins ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_sound_stand_ins.cpp)
    target_include_directories(tpw_host_tpi_sound_stand_ins PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_sound_stand_ins COMMAND tpw_host_tpi_sound_stand_ins)
  endif()
  # The TPI Worlds and Rides mod's advisor rule (include/TpiAdvisor.h, TPW_MOD_HOOK tpi_worlds in ADV_Call): in the mod's
  # worlds a line of the world's own speech is said as the game's welcome that names no world, on made-up rows, without game
  # data. The original has no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_advisor ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_advisor.cpp)
    target_include_directories(tpw_host_tpi_advisor PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_advisor COMMAND tpw_host_tpi_advisor)
  endif()
  # The TPI Worlds and Rides mod's walks outside the park gate (TPW_MOD_HOOK tpi_worlds, include/TpiGateFlow.h): the cells a
  # visitor leaving waits for the bus on, the crossing's bus side, when the mod's walks are used, and how many entrance
  # flags are drawn, without game data.
  # The original has no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_gate_flow ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_gate_flow.cpp)
    target_include_directories(tpw_host_tpi_gate_flow PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_gate_flow COMMAND tpw_host_tpi_gate_flow)
  endif()
  # The TPI Worlds and Rides mod's extra visitors (TPW_MOD_HOOK tpi_worlds, include/TpiGuests.h): the looks' tags, the
  # spread of Theme Park Inc's kids, parents and grandparents among the visitors in the mod's worlds (70/20/10, the kid
  # looks evenly), the body and the head alike, and that nothing changes elsewhere, without game data. The original has
  # no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_guests ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_guests.cpp)
    target_include_directories(tpw_host_tpi_guests PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_guests COMMAND tpw_host_tpi_guests)
  endif()
  # The TPI Worlds and Rides mod's men's and women's toilets (TPW_MOD_HOOK tpi_worlds, include/TpiToilets.h): the kind
  # of toilet from an item's folder, a visitor's sex from its look, and the rule (each sex its own kind while the park has
  # both, everyone either while it has one), without game data. The original has no such mod, so it is made only with
  # the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_toilets ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_toilets.cpp)
    target_include_directories(tpw_host_tpi_toilets PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_toilets COMMAND tpw_host_tpi_toilets)
  endif()
  # The TPI Worlds and Rides mod's three generations of visitors (TPW_MOD_HOOK tpi_worlds, include/TpiGenerations.h):
  # the converter's TpiPeeps.sam read back, each visitor's Theme Park Inc type of its look's generation, its starting
  # cash, speed and preferred excitement, the weather's kind, days and effect, and that nothing changes elsewhere,
  # without game data. The original has no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_generations ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_generations.cpp)
    target_include_directories(tpw_host_tpi_generations PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_generations COMMAND tpw_host_tpi_generations)
  endif()
  # The TPI Worlds and Rides mod's umbrellas (TPW_MOD_HOOK tpi_worlds, include/TpiUmbrellas.h): the converter's
  # TpiUmbrellas.sam read back, the umbrella shops only in the mod's worlds, a visitor holding one by its balloon life,
  # the balloon thrown away for it, its colour, each look's height and its place toward the camera, the bad weather it
  # keeps off, and that nothing changes elsewhere, without game data. The original has no such mod, so it is made only
  # with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_umbrellas ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_umbrellas.cpp)
    target_include_directories(tpw_host_tpi_umbrellas PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_umbrellas COMMAND tpw_host_tpi_umbrellas)
  endif()
  # The TPI Worlds and Rides mod's opening gate (TPW_MOD_HOOK tpi_worlds, include/TpiObstacleGate.h): a leaf's node name
  # read back as the converter writes it, the rule that opens it (the park owns a cell of its footprint or one next to
  # it) and its swing, without game data. The original has no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_obstacle_gate ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_obstacle_gate.cpp)
    target_include_directories(tpw_host_tpi_obstacle_gate PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_obstacle_gate COMMAND tpw_host_tpi_obstacle_gate)
  endif()
  # The TPI Worlds and Rides mod's obstacles that stay until their land is bought (TPW_MOD_HOOK tpi_worlds,
  # include/TpiObstacleShut.h): a node's name read back as the converter writes it, the gate's rule that clears it, the
  # folded node and what its closed cells get, without game data. The original has no such mod, so it is made only with
  # the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_obstacle_shut ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_obstacle_shut.cpp)
    target_include_directories(tpw_host_tpi_obstacle_shut PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_obstacle_shut COMMAND tpw_host_tpi_obstacle_shut)
    # The mod's outside features (include/TpiOutside.h): TpiOutside.sam's lines and which a loaded park lacks.
    add_executable(tpw_host_tpi_outside ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_outside.cpp)
    target_include_directories(tpw_host_tpi_outside PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_outside COMMAND tpw_host_tpi_outside)
  endif()
  # The TPI Worlds and Rides mod's doorway floors (TPW_MOD_HOOK tpi_worlds, include/TpiDoorway.h): which face sets are
  # marked, on a made-up mesh, and the umbrella shop's entrance floor against its base through the port's depth math as
  # the camera turns at four zooms, without game data. The original has no such mod, so it is made only with the port's
  # fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_doorway ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_doorway.cpp)
    target_include_directories(tpw_host_tpi_doorway PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_doorway COMMAND tpw_host_tpi_doorway)
  endif()
  # tpw-port #125's two switches (TPW_PORT_FIX groundpad and glerrors, include/PortGroundPad.h and PortGlErrors.h): a
  # ride's base against the ground under it through the port's depth math, and the OpenGL errors earlier calls leave
  # against a texture's bind, on a made-up error queue. No game data; the original has neither switch, so they are made
  # only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_ground_pad ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_ground_pad.cpp)
    target_include_directories(tpw_host_ground_pad PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME ground_pad COMMAND tpw_host_ground_pad)
    add_executable(tpw_host_gl_errors ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_gl_errors.cpp)
    target_include_directories(tpw_host_gl_errors PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME gl_errors COMMAND tpw_host_gl_errors)
  endif()
  # The TPI Worlds and Rides mod's start of a ride script (TPW_MOD_HOOK tpi_worlds, include/TpiRideScript.h): which scripts
  # start with SPECIAL set (a ride with an O animation), on made-up flags, without game data. The original has no such mod,
  # so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_ride_script ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_ride_script.cpp)
    target_include_directories(tpw_host_tpi_ride_script PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_ride_script COMMAND tpw_host_tpi_ride_script)
  endif()
  # The TPI Worlds and Rides mod's bumper ride kind (TPW_MOD_HOOK tpi_worlds, include/TpiBumperKind.h): Theme Park World's
  # kinds kept, any other built as the stand-in, on made-up kinds, without game data. The original has no such mod, so it
  # is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_bumper_kind ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_bumper_kind.cpp)
    target_include_directories(tpw_host_tpi_bumper_kind PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_bumper_kind COMMAND tpw_host_tpi_bumper_kind)
    # Its load of a park saved with The Scorpions before 0.5.2 (TpiBumperLoadId, BMP_Load and PostLoadOperations): the ids
    # such a park keeps load as the stand-in's, Theme Park World's as saved.
    add_executable(tpw_host_tpi_bumper_load ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_bumper_load.cpp)
    target_include_directories(tpw_host_tpi_bumper_load PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_bumper_load COMMAND tpw_host_tpi_bumper_load)
    # Its ride camera node (include/TpiRideCamera.h): a mesh with no camera node rides at its first rider's head.
    add_executable(tpw_host_tpi_ride_camera ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_ride_camera.cpp)
    target_include_directories(tpw_host_tpi_ride_camera PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_ride_camera COMMAND tpw_host_tpi_ride_camera)
    # Its Great Lake (include/TpiGreatLake.h): placed only with its back on the lake's water, its boats' circles over water
    # and the plot, a long run of boats never over land, off the circles or stuck, on a made-up lake, and a water track's
    # crossroad centre still entered by its own bumps.
    add_executable(tpw_host_tpi_great_lake ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_great_lake.cpp)
    target_include_directories(tpw_host_tpi_great_lake PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_great_lake COMMAND tpw_host_tpi_great_lake)
    # Its litter bins (include/TpiBins.h): TpiBins.sam read, which dirty bins a handyman takes, his walk and sweep, the
    # dirty effector, the contents an older script keeps on loading, and a small park that plays the same saved and
    # loaded mid-job, a deleted bin among it.
    add_executable(tpw_host_tpi_bins ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_bins.cpp)
    target_include_directories(tpw_host_tpi_bins PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_bins COMMAND tpw_host_tpi_bins)
  endif()
  # A map or track cell found by its 1 based id (include/CellIdLookup.h): the id 0 lands one cell before the grid, inside
  # the world, as the Mac's 32 bit sum puts it, and map cell 0's thing list is empty, without game data. The original
  # needs no such helper, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_cell_id_lookup ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_cell_id_lookup.cpp)
    target_include_directories(tpw_host_cell_id_lookup PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME cell_id_lookup COMMAND tpw_host_cell_id_lookup)
  endif()
  # Where a flying ride's car starts and where a leaving car goes (include/FlyZone.h): always on an edge of the fly zone,
  # for every random word, and the Mac's own point whenever labs(rand) * 100 does not wrap, without game data. The
  # original needs no such helper, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_fly_zone ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_fly_zone.cpp)
    target_include_directories(tpw_host_fly_zone PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME fly_zone COMMAND tpw_host_fly_zone)
  endif()
  # The fence extents a loaded park gets (include/HoardingExtents.h): the read-only walk of the loaded fence records what
  # LLCC_BuildHoardingDB's walk records, on a start fence and on land bought beyond it, changing no cell, and a fence with
  # a hole falls back on the saved fly zone's extents, without game data. The original needs no such helper, so it is made
  # only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_hoarding_extents ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_hoarding_extents.cpp)
    target_include_directories(tpw_host_hoarding_extents PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME hoarding_extents COMMAND tpw_host_hoarding_extents)
  endif()
  # The TPI Worlds and Rides mod's repair of parks saved before a converter showed more ground (TPW_MOD_HOOK tpi_worlds,
  # include/TpiSaveRepair.h): which saved map and track cells are reset as land on loading, without game data. The
  # original has no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_save_repair ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_save_repair.cpp)
    target_include_directories(tpw_host_tpi_save_repair PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_save_repair COMMAND tpw_host_tpi_save_repair)
  endif()
  # The same mod's repair of a park's fence over the walkways (TPW_MOD_HOOK tpi_worlds, include/TpiSaveRepair.h): the
  # walkway repair keeps hoarding posts and a load step puts back the ones 0.5.5 reset, on a made-up fence crossing a
  # corridor of footbridge cells, with a capped model of LLCC_BuildHoardingDB's walk, without game data. The original has
  # no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_hoarding ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_hoarding.cpp)
    target_include_directories(tpw_host_tpi_hoarding PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_hoarding COMMAND tpw_host_tpi_hoarding)
  endif()
  # The TPI Worlds and Rides mod's land buying round the park gate (TPW_MOD_HOOK tpi_worlds, include/TpiLandBuy.h): a
  # Buy Land rectangle that meets the gate is refused in the mod's worlds, as the freeform run refuses it in the original's,
  # and the fill's scans stop at the level's edge, on a made-up level with models of the edit check's freeform run and the
  # fill's scans, without game data. The original has no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_land_buy ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_land_buy.cpp)
    target_include_directories(tpw_host_tpi_land_buy PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_land_buy COMMAND tpw_host_tpi_land_buy)
  endif()
  # The TPI Worlds and Rides mod's soft edge of the park's land (TPW_MOD_HOOK tpi_worlds, include/TpiParkEdge.h): which
  # corners of a height field cell are darkened, each from the cell under its grid point, and which cell a mesh vertex a hair
  # before a grid line takes, on made-up ownership maps,
  # without game data. The original has no such mod, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_tpi_park_edge ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_park_edge.cpp)
    target_include_directories(tpw_host_tpi_park_edge PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME tpi_park_edge COMMAND tpw_host_tpi_park_edge)
  endif()
  # The far ground's procedural texture sizes (the port's fix groundpool, include/PortGroundPool.h): the size chosen for the
  # pixels a cell covers, the step down that keeps a view's cells in the pool's budget and the shrink of a tile, without
  # game data. The original has no pool, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_ground_pool ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_ground_pool.cpp)
    target_include_directories(tpw_host_ground_pool PRIVATE ${TPW_INCLUDE_DIR})
    target_compile_definitions(tpw_host_ground_pool PRIVATE TPW_TEST_PORT_FIX)
    add_test(NAME ground_pool COMMAND tpw_host_ground_pool)
  endif()
  # A park file's packed block cut short or damaged, unpacked with the block's length (the port's fixes parkload and
  # truncsave): no read past the block, and only a whole block unpacks. The program builds the packing and that unpacking of
  # src/bullfrog/LbZLib.cpp, with the host's zlib; the original has no such call, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_truncated_save ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_truncated_save.cpp ${TPW_DECOMP_DIR}/src/bullfrog/LbZLib.cpp)
    target_include_directories(tpw_host_truncated_save PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    target_link_libraries(tpw_host_truncated_save PRIVATE ZLIB::ZLIB)
    tpw_slice(TARGET tpw_host_truncated_save NAME truncated_save KEEP
      __Z31LbZLib_PortMemDecompressCheckedPvjS_j   # LbZLib_PortMemDecompressChecked(void*, unsigned int, void*, unsigned int)
      __Z18LbZLib_MemCompressPvS_jS_   # LbZLib_MemCompress(void*, void*, unsigned int, void*)
      __ZNK3bfl8compress5CZLib11MemCompressEPhPKhjS2_   # bfl::compress::CZLib::MemCompress(unsigned char*, unsigned char const*, unsigned int, unsigned char*) const
      __ZNK3bfl8compress5CZLib21CompressWorkspaceSizeEv   # bfl::compress::CZLib::CompressWorkspaceSize() const
      __Z10SwapHeaderP14ZLibCompHeader)   # SwapHeader(ZLibCompHeader*)
    if(tpw_platform_tests_skipped)
      set_target_properties(tpw_host_truncated_save PROPERTIES EXCLUDE_FROM_ALL ON)
    else()
      add_test(NAME truncated_save COMMAND tpw_host_truncated_save)
    endif()
  endif()
  # Old parks' pylon codes (the port's fix loopcode): recordings of coaster building as the game writes them, with the 0s the
  # Mac's recorder wrote for the pylon types and undos, put back by the real PortRepairOldPylonCodes of src/game/ActionRecorder.cpp.
  # The original has no such repair, so it is made only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_pylon_codes ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_pylon_codes.cpp ${TPW_DECOMP_DIR}/src/game/ActionRecorder.cpp)
    target_include_directories(tpw_host_pylon_codes PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    tpw_slice(TARGET tpw_host_pylon_codes NAME pylon_codes KEEP
      __Z23PortRepairOldPylonCodesPhjPKj)   # PortRepairOldPylonCodes(unsigned char*, unsigned int, unsigned int const*)
    if(tpw_platform_tests_skipped)
      set_target_properties(tpw_host_pylon_codes PROPERTIES EXCLUDE_FROM_ALL ON)
    else()
      add_test(NAME pylon_codes COMMAND tpw_host_pylon_codes)
    endif()
  endif()
  # A park's recording that selects a ride type the ride database does not have (the port's fix replayride): the real
  # selection and click replays of src/game/ActionRecorder.cpp, LLCC_SystemSetRide, CWorld::FlagItemAsSelected and
  # CRideDatabase::GetRideInfo on a database of two types. The original selects the missing type and faults as the game did, so
  # ctest runs it only with the port's fixes; a build without them makes it, and it fails.
  add_executable(tpw_host_replay_missing_ride ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_replay_missing_ride.cpp
    ${TPW_DECOMP_DIR}/src/game/ActionRecorder.cpp ${TPW_DECOMP_DIR}/src/game/park/LLCellSystem.cpp
    ${TPW_DECOMP_DIR}/src/game/World.cpp ${TPW_DECOMP_DIR}/src/game/rides/RideDB.cpp)
  target_include_directories(tpw_host_replay_missing_ride PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  tpw_slice(TARGET tpw_host_replay_missing_ride NAME replay_missing_ride KEEP
    __ZN15CActionRecorder13ProcessActionEith   # CActionRecorder::ProcessAction(int, unsigned short, unsigned char)
    __ZN15CActionRecorder13ProcessActionEihh   # CActionRecorder::ProcessAction(int, unsigned char, unsigned char)
    __ZN15CActionRecorder13ProcessActionEihht   # CActionRecorder::ProcessAction(int, unsigned char, unsigned char, unsigned short)
    __Z18LLCC_SystemSetRideRK12tag_IDX_TYPEI25IDXTYPEUniqueNameObjectIdtEi   # LLCC_SystemSetRide(tag_IDX_TYPE<...> const&, int)
    __Z17LLCC_SystemIsModei   # LLCC_SystemIsMode(int)
    __ZN6CWorld18FlagItemAsSelectedE12tag_IDX_TYPEI25IDXTYPEUniqueNameObjectIdtE   # CWorld::FlagItemAsSelected(tag_IDX_TYPE<...>)
    __ZN13CRideDatabase11GetRideInfoE12tag_IDX_TYPEI25IDXTYPEUniqueNameObjectIdtE)   # CRideDatabase::GetRideInfo(tag_IDX_TYPE<...>)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_replay_missing_ride PROPERTIES EXCLUDE_FROM_ALL ON)
  elseif(TPW_PORT_FIX)
    add_test(NAME replay_missing_ride COMMAND tpw_host_replay_missing_ride)
  endif()
  # The bus of a park with more visitors than its limit (the port's fix arrivals): the real CArrival::CreatePeople and
  # HowManyPeople for a made-up park. In the original the bus keeps those who go home waiting then, so ctest runs it only
  # with the port's fixes; a build without them makes it, and it fails.
  add_executable(tpw_host_arrival_over_limit ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_arrival_over_limit.cpp
    ${TPW_DECOMP_DIR}/src/game/people/Arrival.cpp)
  target_include_directories(tpw_host_arrival_over_limit PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  tpw_slice(TARGET tpw_host_arrival_over_limit NAME arrival_over_limit KEEP
    __ZN8CArrival12CreatePeopleEv   # CArrival::CreatePeople()
    __ZN8CArrival13HowManyPeopleEv)   # CArrival::HowManyPeople()
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_arrival_over_limit PROPERTIES EXCLUDE_FROM_ALL ON)
  elseif(TPW_PORT_FIX)
    add_test(NAME arrival_over_limit COMMAND tpw_host_arrival_over_limit)
  endif()
  # The research projects a park gets on loading for the rides it did not have when it began (the port's fix newrides,
  # tests/host_new_rides_research.cpp): the real tpw::AddResearchForNewRides, the projects' setup, NextProject and the ride
  # database's walk on a made-up lab; the world, the lab and the object controls being the test's stand-ins. Made only with
  # the port's fixes: the original sets a park's projects up once, when it starts.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_new_rides_research ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_new_rides_research.cpp
      ${TPW_DECOMP_DIR}/src/game/save/SaveLoad.cpp ${TPW_DECOMP_DIR}/src/game/buildings/ResearchLab.cpp
      ${TPW_DECOMP_DIR}/src/game/rides/RideDB.cpp)
    target_include_directories(tpw_host_new_rides_research PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    tpw_slice(TARGET tpw_host_new_rides_research NAME new_rides_research KEEP
      __ZN3tpw22AddResearchForNewRidesEv   # tpw::AddResearchForNewRides()
      __ZN16CResearchProject12SetupProjectEPK8RideInfo   # CResearchProject::SetupProject(RideInfo const*)
      __ZN16CResearchProject16SetupStatUpgradeEPK8RideInfo   # CResearchProject::SetupStatUpgrade(RideInfo const*)
      __ZNK16CResearchProject18IsProjectCompletedEv   # CResearchProject::IsProjectCompleted() const
      __ZN12CResearchLab11NextProjectE11ResearchCat   # CResearchLab::NextProject(ResearchCat)
      __ZN13CRideDatabase12GetFirstRideEv   # CRideDatabase::GetFirstRide()
      __ZN13CRideDatabase11GetNextRideEv   # CRideDatabase::GetNextRide()
      __ZN13CRideDatabase11GetRideInfoE12tag_IDX_TYPEI25IDXTYPEUniqueNameObjectIdtE)   # CRideDatabase::GetRideInfo(tag_IDX_TYPE<...>)
    if(tpw_platform_tests_skipped)
      set_target_properties(tpw_host_new_rides_research PROPERTIES EXCLUDE_FROM_ALL ON)
    else()
      add_test(NAME new_rides_research COMMAND tpw_host_new_rides_research)
    endif()
  endif()
  # An online park whose world the server does not list (the port's fix unlistedtheme, tpw-port PR #130 by samueleagle91,
  # tests/host_unlisted_theme.cpp): the real PortParkThemeListed, the theme list's ReturnOnlineThemeName and the goto by park
  # id's callback on a made-up theme list, the online system, the parks and the download calls being the test's stand-ins.
  # Made only with the port's fixes: the original opened such a park in another world.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_unlisted_theme ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_unlisted_theme.cpp
      ${TPW_DECOMP_DIR}/src/game/online/FS_OnlineList.cpp ${TPW_DECOMP_DIR}/src/game/online/FS_Online.cpp)
    target_include_directories(tpw_host_unlisted_theme PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    tpw_slice(TARGET tpw_host_unlisted_theme NAME unlisted_theme KEEP
      __Z19PortParkThemeListedPK13CFSOnlinePark   # PortParkThemeListed(CFSOnlinePark const*)
      __ZN24CFSOnlineSystemThemeList21ReturnOnlineThemeNameEi   # CFSOnlineSystemThemeList::ReturnOnlineThemeName(int)
      __ZN15CFSOnlineSystem36GotoPlayerFTPPostGetParkInfoCallbackEiPKvPK13CFSOnlinePark)   # CFSOnlineSystem::GotoPlayerFTPPostGetParkInfoCallback(int, void const*, CFSOnlinePark const*)
    if(tpw_platform_tests_skipped)
      set_target_properties(tpw_host_unlisted_theme PROPERTIES EXCLUDE_FROM_ALL ON)
    else()
      add_test(NAME unlisted_theme COMMAND tpw_host_unlisted_theme)
    endif()
  endif()
  # The start-up and loading pictures at every size the game can run at (the port's fix smallres, tests/host_splash_sizes.cpp):
  # the real src/engine/tb_splash.cpp, whole, the file loader, OpenGL, the clock and the log being the test's stand-ins. Made
  # only with the port's fixes: the original has only its three sizes. It needs no slicer, so every build has it.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_splash_sizes ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_splash_sizes.cpp ${TPW_DECOMP_DIR}/src/engine/tb_splash.cpp)
    target_include_directories(tpw_host_splash_sizes PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    add_test(NAME splash_sizes COMMAND tpw_host_splash_sizes)
  endif()
  # The options panel's Screen resolution slider in the launcher (the port's fix resslider): the real DoScroll,
  # CPlayerSettings::SetResolution and PortApplyGameSize, the windows and the clock being the test's stand-ins. Made only with
  # the port's fixes: the original has no such choice of sizes.
  if(TPW_PORT_FIX)
    add_executable(tpw_host_resolution_slider ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_resolution_slider.cpp ${TPW_DECOMP_DIR}/src/game/ui/ui_parkStatus.cpp
                   ${TPW_DECOMP_DIR}/src/game/TPSettings.cpp ${TPW_DECOMP_DIR}/src/game/ui/ui_gamesize.cpp ${TPW_DECOMP_DIR}/platform/msl.cpp)
    target_include_directories(tpw_host_resolution_slider PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    tpw_slice(TARGET tpw_host_resolution_slider NAME resolution_slider KEEP
      __ZN13options_panel8DoScrollEii   # options_panel::DoScroll(int, int)
      __ZN15CPlayerSettings13SetResolutionENS_11eRESOLUTIONE   # CPlayerSettings::SetResolution(CPlayerSettings::eRESOLUTION)
      __Z17PortApplyGameSizev   # PortApplyGameSize()
      __Z13PortShowShapei)   # PortShowShape(int)
    if(tpw_platform_tests_skipped)
      set_target_properties(tpw_host_resolution_slider PROPERTIES EXCLUDE_FROM_ALL ON)
    else()
      add_test(NAME resolution_slider COMMAND tpw_host_resolution_slider)
    endif()
    # Walking in first person in a park visited online (the port's fix movethrottle): the real UpdateAvatarPos,
    # ChatGoFirstPerson and ChatBackToThirdPerson, the control, the windows and the clock being the test's stand-ins. Made only
    # with the port's fixes: the original sends a Move every frame.
    add_executable(tpw_host_move_throttle ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_move_throttle.cpp ${TPW_DECOMP_DIR}/src/game/ui/ui_onlinePanel.cpp)
    target_include_directories(tpw_host_move_throttle PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    tpw_slice(TARGET tpw_host_move_throttle NAME move_throttle KEEP
      __Z15UpdateAvatarPosv   # UpdateAvatarPos()
      __Z17ChatGoFirstPersonv   # ChatGoFirstPerson()
      __Z21ChatBackToThirdPersonv   # ChatBackToThirdPerson()
      _gOnlineFirstPersonCountdown _gOnlineMapX _gOnlineMapZ _gOnlineSavedFlags)
    if(tpw_platform_tests_skipped)
      set_target_properties(tpw_host_move_throttle PROPERTIES EXCLUDE_FROM_ALL ON)
    else()
      add_test(NAME move_throttle COMMAND tpw_host_move_throttle)
    endif()
    # A live change of shape reaches the mesh and gradient draw objects (the port's fix resslider): the real objects with the real
    # Change and GetUIMatrix; the engine's meshes and textures and the base class are the test's stand-ins.
    add_executable(tpw_host_ui_follow ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_ui_follow.cpp ${TPW_DECOMP_DIR}/src/game/ui/InterfaceDrawEngine.cpp
                   ${TPW_DECOMP_DIR}/src/game/TPMesh.cpp ${TPW_DECOMP_DIR}/src/game/LMatrix.cpp ${TPW_DECOMP_DIR}/src/game/ui/CoolRect.cpp
                   ${TPW_DECOMP_DIR}/src/game/ui/CoolRegion.cpp ${TPW_DECOMP_DIR}/platform/arena.cpp)
    # fake_strings.h, the difftest units' fixture, stays in the submodule's tests folder
    target_include_directories(tpw_host_ui_follow PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform
                               ${TPW_DECOMP_DIR}/tests)
    tpw_slice(TARGET tpw_host_ui_follow NAME ui_follow KEEP
      __Z15PortFollowUnitsv   # PortFollowUnits()
      __Z11GetUIMatrixP7sMatrixssssffffsss   # GetUIMatrix(...)
      __Z21UpdateMeshLocalMatrixP9tag_sMeshP7sMatrix   # UpdateMeshLocalMatrix(tag_sMesh*, sMatrix*)
      __Z25CombineMatricesNoWDest1stP7sMatrixS0_   # CombineMatricesNoWDest1st(sMatrix*, sMatrix*)
      __Z17SetMatrixIdentityP7sMatrix   # SetMatrixIdentity(sMatrix*)
      __Z23VectorThroughLMatrixNoWP7sMatrixP8s3DPoint   # VectorThroughLMatrixNoW(sMatrix*, s3DPoint*)
      __ZN23InterfaceDrawEngineMeshC1EPv __ZN23InterfaceDrawEngineMeshD1Ev __ZN23InterfaceDrawEngineMeshD0Ev
      __ZN23InterfaceDrawEngineMesh4ShowEs __ZN23InterfaceDrawEngineMesh4DrawEsP8CoolRects __ZN23InterfaceDrawEngineMesh4DrawEsP8CoolRectsPDs
      __ZN23InterfaceDrawEngineMesh6ChangeEjP8DOChange __ZN23InterfaceDrawEngineMesh14CalculateFrameEjP8DOChange __ZN23InterfaceDrawEngineMesh10InstanceMeEv
      __ZN33InterfaceDrawEngineResizableFrameC1EPv __ZN33InterfaceDrawEngineResizableFrameD1Ev __ZN33InterfaceDrawEngineResizableFrameD0Ev
      __ZN33InterfaceDrawEngineResizableFrame6ChangeEjP8DOChange __ZN33InterfaceDrawEngineResizableFrame10InstanceMeEv
      __ZN34InterfaceDrawEngineResizableSliderC1EPv __ZN34InterfaceDrawEngineResizableSliderD1Ev __ZN34InterfaceDrawEngineResizableSliderD0Ev
      __ZN34InterfaceDrawEngineResizableSlider6ChangeEjP8DOChange __ZN34InterfaceDrawEngineResizableSlider10InstanceMeEv
      __ZN28InterfaceDrawEngineVGradientC1EPv __ZN28InterfaceDrawEngineVGradientD1Ev __ZN28InterfaceDrawEngineVGradientD0Ev
      __ZN28InterfaceDrawEngineVGradient4ShowEs __ZN28InterfaceDrawEngineVGradient6ChangeEjP8DOChange
      __ZN28InterfaceDrawEngineVGradient9CalcVertsEv __ZN28InterfaceDrawEngineVGradient7CalcUVsEv
      __ZN28InterfaceDrawEngineHGradientC1EPv __ZN28InterfaceDrawEngineHGradientD1Ev __ZN28InterfaceDrawEngineHGradientD0Ev
      __ZN28InterfaceDrawEngineHGradient4ShowEs __ZN28InterfaceDrawEngineHGradient6ChangeEjP8DOChange
      __ZN28InterfaceDrawEngineHGradient9CalcVertsEv __ZN28InterfaceDrawEngineHGradient7CalcUVsEv
      __ZN10CoolRegion5ShiftEss __ZN10CoolRegion6AdjustEssss __ZN10CoolRegion6MiddleEPsS0_ __ZN10CoolRegion7PointInEss
      __ZN10CoolRegionD1Ev __ZN10CoolRegioneqERS_ __ZN8CoolRect14RectIntersectsEPS_ __ZN8CoolRect3GetEPsS0_S0_S0_
      __ZN8CoolRect3SetEssss __ZN8CoolRect5ShiftEss __ZN8CoolRect6AdjustEssss __ZN8CoolRect6MiddleEPsS0_
      __ZN8CoolRect7GetDimsEPsS0_ __ZN8CoolRect7PointInEss __ZN8CoolRectC1Essss __ZN8CoolRectC1Ev __ZN8CoolRectD1Ev
      __ZN8CoolRectC1Ev __ZN8CoolRectD1Ev)
    if(tpw_platform_tests_skipped)
      set_target_properties(tpw_host_ui_follow PROPERTIES EXCLUDE_FROM_ALL ON)
    else()
      add_test(NAME ui_follow COMMAND tpw_host_ui_follow)
    endif()
  endif()
  # The launcher's log file (platform/log_file.cpp): one file that each run adds to, its run headers, the cut to its newest
  # 5 MB, the old files folded in, and Export logs (platform/log_export.cpp), in a temporary folder.
  add_executable(tpw_log_tests platform/tests/log_tests.cpp)
  target_include_directories(tpw_log_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_log_tests PRIVATE tpw_platform)
  add_test(NAME log_file COMMAND tpw_log_tests)
  # What the log files and Export logs scrub (platform/log_scrub.h): the rules for the Mac's and Windows' names and paths.
  add_executable(tpw_log_scrub_tests platform/tests/log_scrub_tests.cpp)
  target_include_directories(tpw_log_scrub_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_log_scrub_tests PRIVATE tpw_platform)
  add_test(NAME log_scrub COMMAND tpw_log_scrub_tests)
  # The same rules with made-up players, home folders and computers of the Mac, Linux and Windows, in every spelling a path
  # has in a log (slashes, doubled backslashes, \\?\, percent-encoded, quoted, any case): nothing of them may be left.
  add_executable(tpw_log_private_tests platform/tests/log_private_tests.cpp)
  target_include_directories(tpw_log_private_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_log_private_tests PRIVATE tpw_platform)
  add_test(NAME log_private COMMAND tpw_log_private_tests)
  # Every way text gets out in a log (the log file, stderr, a crash's frames, Windows' captured output, the online code, old
  # logs, Export logs), driven with a player made up of random letters planted in the environment and in a home folder of its
  # own: no byte of what was written may name them.
  add_executable(tpw_log_exits_tests platform/tests/log_exits_tests.cpp)
  target_include_directories(tpw_log_exits_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_log_exits_tests PRIVATE tpw_platform)
  add_test(NAME log_exits COMMAND tpw_log_exits_tests)
  # Integer division as the Mac does it, on every system and processor (platform/divide.cpp): each width divided by zero for
  # real, the decoder's instruction forms, and the process that ends without it.
  add_executable(tpw_divide_tests platform/tests/divide_tests.cpp)
  target_include_directories(tpw_divide_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_divide_tests PRIVATE tpw_platform)
  add_test(NAME divide COMMAND tpw_divide_tests)
  # The ride badges (include/RideBadges.h, platform/ride_badges.cpp): which rides get the GOLD and PS1 tags, none with
  # "Show Ride Badges" off, and the tag's place in the Buy Ride picture. Only with the port's fixes.
  if(TPW_PORT_FIX)
    add_executable(tpw_ride_badges_tests platform/tests/ride_badges_tests.cpp)
    target_include_directories(tpw_ride_badges_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    target_link_libraries(tpw_ride_badges_tests PRIVATE tpw_platform)
    add_test(NAME ride_badges COMMAND tpw_ride_badges_tests)
  endif()
  # The online server client (platform/online_boss.cpp) against a fake connection: the framing, every request and every reply
  # parser, byte for byte, with malformed and oversized replies.
  add_executable(tpw_online_boss_tests platform/tests/online_boss_tests.cpp)
  target_include_directories(tpw_online_boss_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_online_boss_tests PRIVATE tpw_platform)
  add_test(NAME online_boss COMMAND tpw_online_boss_tests)
  # The online sign-up (platform/online_signup.cpp) against a fake connection: the request, every reply, the name rules, the
  # job and the texts. Its popup (platform/online_signup_ui.cpp, the fix `signup`) with the game's window calls as fakes.
  add_executable(tpw_online_signup_tests platform/tests/online_signup_tests.cpp)
  target_include_directories(tpw_online_signup_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_online_signup_tests PRIVATE tpw_platform)
  add_test(NAME online_signup COMMAND tpw_online_signup_tests)
  add_executable(tpw_online_signup_ui_tests platform/tests/online_signup_ui_tests.cpp)
  target_include_directories(tpw_online_signup_ui_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_online_signup_ui_tests PRIVATE tpw_platform)
  add_test(NAME online_signup_ui COMMAND tpw_online_signup_ui_tests)
  # The online server's park downloads (platform/online_ftp.cpp) against fake connections: each FTP step, its errors and bounds,
  # and the park checks with malformed parks built in the test.
  add_executable(tpw_online_ftp_tests platform/tests/online_ftp_tests.cpp)
  target_include_directories(tpw_online_ftp_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_online_ftp_tests PRIVATE tpw_platform ZLIB::ZLIB)
  add_test(NAME online_ftp COMMAND tpw_online_ftp_tests)
  # The same client against a running online server (decomp-onlinesrv's tpw-online) on this computer: skips (77) unless
  # TPW_ONLINE_SERVER names one.
  # The numbers on the online globe's chat satellites through the real code (tests/host_chat_satellites.cpp), with only the
  # connection a fake. It is linked as tpw_launcher is, with its own stand-ins, so a body that is empty or missing answers 0 here as
  # it does in the game instead of being a link error or a test's fake.
  if(TARGET tpw_launcher)
    add_library(tpw_host_chat_satellites_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_chat_satellites.cpp launcher/pending_manual.cpp)
    target_include_directories(tpw_host_chat_satellites_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
    set(TPW_CHAT_SATELLITES_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_chat_satellites.cpp)
    tpw_gen_stubs(${TPW_CHAT_SATELLITES_STUBS} tpw_host_chat_satellites_objects "Generating stand-ins for the chat satellites test")
    add_executable(tpw_host_chat_satellites $<TARGET_OBJECTS:tpw_host_chat_satellites_objects> ${TPW_CHAT_SATELLITES_STUBS})
    target_include_directories(tpw_host_chat_satellites PRIVATE ${TPW_INCLUDE_DIR} launcher)
    target_link_libraries(tpw_host_chat_satellites PRIVATE tpw tpw_platform tpw_launcher_ui)
    if(TPW_LINUX)
      target_link_libraries(tpw_host_chat_satellites PRIVATE $<TARGET_FILE:tpw>)
    endif()
    if(WIN32)
      target_link_options(tpw_host_chat_satellites PRIVATE -Wl,--export-all-symbols)
    endif()
    add_test(NAME chat_satellites COMMAND tpw_host_chat_satellites)
  endif()
  # Starting the game when no sound device opens (tests/host_no_sound_device.cpp): the real SOUND_Init down to SoundDevice, linked
  # as tpw_launcher is, with its own stand-ins. It needs no slicer, so Windows CI runs it. The original crashes there, so ctest
  # runs it only with the port's fixes; a build without them makes it, and it fails.
  if(TARGET tpw_launcher)
    add_library(tpw_host_no_sound_device_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_no_sound_device.cpp launcher/pending_manual.cpp)
    target_include_directories(tpw_host_no_sound_device_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
    target_link_libraries(tpw_host_no_sound_device_objects PRIVATE SDL3::SDL3)
    set(TPW_NO_SOUND_DEVICE_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_no_sound_device.cpp)
    tpw_gen_stubs(${TPW_NO_SOUND_DEVICE_STUBS} tpw_host_no_sound_device_objects "Generating stand-ins for the no sound device test")
    add_executable(tpw_host_no_sound_device $<TARGET_OBJECTS:tpw_host_no_sound_device_objects> ${TPW_NO_SOUND_DEVICE_STUBS})
    target_include_directories(tpw_host_no_sound_device PRIVATE ${TPW_INCLUDE_DIR} launcher)
    target_link_libraries(tpw_host_no_sound_device PRIVATE tpw tpw_platform tpw_launcher_ui)
    if(TPW_LINUX)
      target_link_libraries(tpw_host_no_sound_device PRIVATE $<TARGET_FILE:tpw>)
    endif()
    if(WIN32)
      target_link_options(tpw_host_no_sound_device PRIVATE -Wl,--export-all-symbols)
    endif()
    if(TPW_PORT_FIX)
      add_test(NAME no_sound_driver COMMAND tpw_host_no_sound_device driver)
      add_test(NAME no_sound_device COMMAND tpw_host_no_sound_device open)
    endif()
    foreach(mode silent arrive late lost stale mute stress)
      add_test(NAME no_sound_${mode} COMMAND tpw_host_no_sound_device ${mode})
      set_tests_properties(no_sound_${mode} PROPERTIES TIMEOUT 120)
    endforeach()
  endif()
  # Building beside the park gate over the TPI mod's hidden hoarding, and the gate ground a park owns (include/TpiGateBuild.h),
  # using the real map and track cells, with no game data or window. Linked as the launcher is, so this also runs on
  # Windows and checks the original refusal with the fixes OFF.
  if(TARGET tpw_launcher)
    add_library(tpw_host_tpi_gate_build_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_gate_build.cpp launcher/pending_manual.cpp)
    target_include_directories(tpw_host_tpi_gate_build_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
    target_link_libraries(tpw_host_tpi_gate_build_objects PRIVATE SDL3::SDL3)
    target_compile_definitions(tpw_host_tpi_gate_build_objects PRIVATE TPW_HOST_TPI_GATE_BUILD_FIXED=$<BOOL:${TPW_PORT_FIX}>)
    set(TPW_TPI_GATE_BUILD_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_tpi_gate_build.cpp)
    tpw_gen_stubs(${TPW_TPI_GATE_BUILD_STUBS} tpw_host_tpi_gate_build_objects "Generating stand-ins for the TPI gate building test")
    add_executable(tpw_host_tpi_gate_build $<TARGET_OBJECTS:tpw_host_tpi_gate_build_objects> ${TPW_TPI_GATE_BUILD_STUBS})
    target_include_directories(tpw_host_tpi_gate_build PRIVATE ${TPW_INCLUDE_DIR} launcher)
    target_link_libraries(tpw_host_tpi_gate_build PRIVATE tpw tpw_platform tpw_launcher_ui)
    if(TPW_LINUX)
      target_link_libraries(tpw_host_tpi_gate_build PRIVATE $<TARGET_FILE:tpw>)
    endif()
    if(WIN32)
      target_link_options(tpw_host_tpi_gate_build PRIVATE -Wl,--export-all-symbols)
    endif()
    add_test(NAME tpi_gate_build COMMAND tpw_host_tpi_gate_build)
    if(TPW_PORT_FIX)
      add_library(tpw_host_tpi_tunnel_top_engine_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_tunnel_top_engine.cpp ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_ground_colour.cpp launcher/pending_manual.cpp)
      target_include_directories(tpw_host_tpi_tunnel_top_engine_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
      target_link_libraries(tpw_host_tpi_tunnel_top_engine_objects PRIVATE SDL3::SDL3)
      set(TPW_TPI_TUNNEL_TOP_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_tpi_tunnel_top_engine.cpp)
      tpw_gen_stubs(${TPW_TPI_TUNNEL_TOP_STUBS} tpw_host_tpi_tunnel_top_engine_objects "Generating stand-ins for the tunnel top engine test")
      add_executable(tpw_host_tpi_tunnel_top_engine $<TARGET_OBJECTS:tpw_host_tpi_tunnel_top_engine_objects> ${TPW_TPI_TUNNEL_TOP_STUBS})
      target_include_directories(tpw_host_tpi_tunnel_top_engine PRIVATE ${TPW_INCLUDE_DIR} launcher)
      target_link_libraries(tpw_host_tpi_tunnel_top_engine PRIVATE tpw tpw_platform tpw_launcher_ui)
      if(TPW_LINUX)
        target_link_libraries(tpw_host_tpi_tunnel_top_engine PRIVATE $<TARGET_FILE:tpw>)
      endif()
      if(WIN32)
        target_link_options(tpw_host_tpi_tunnel_top_engine PRIVATE -Wl,--export-all-symbols)
      endif()
      add_test(NAME tpi_tunnel_top_engine COMMAND tpw_host_tpi_tunnel_top_engine)
      add_test(NAME tpi_ground_colour COMMAND tpw_host_tpi_tunnel_top_engine --ground-colour)
    endif()
  endif()
  # Building on the TPI mod's worlds' own fences, walls and banks (Base.map attribute bit 1, include/TpiFenceBuild.h),
  # using the real map and track cells, with no game data or window. Linked as the launcher is, so this also runs on
  # Windows and checks the Mac's answers with the fixes OFF.
  if(TARGET tpw_launcher)
    add_library(tpw_host_tpi_fence_build_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_fence_build.cpp launcher/pending_manual.cpp)
    target_include_directories(tpw_host_tpi_fence_build_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
    target_link_libraries(tpw_host_tpi_fence_build_objects PRIVATE SDL3::SDL3)
    target_compile_definitions(tpw_host_tpi_fence_build_objects PRIVATE TPW_HOST_TPI_FENCE_BUILD_FIXED=$<BOOL:${TPW_PORT_FIX}>)
    set(TPW_TPI_FENCE_BUILD_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_tpi_fence_build.cpp)
    tpw_gen_stubs(${TPW_TPI_FENCE_BUILD_STUBS} tpw_host_tpi_fence_build_objects "Generating stand-ins for the TPI fence building test")
    add_executable(tpw_host_tpi_fence_build $<TARGET_OBJECTS:tpw_host_tpi_fence_build_objects> ${TPW_TPI_FENCE_BUILD_STUBS})
    target_include_directories(tpw_host_tpi_fence_build PRIVATE ${TPW_INCLUDE_DIR} launcher)
    target_link_libraries(tpw_host_tpi_fence_build PRIVATE tpw tpw_platform tpw_launcher_ui)
    if(TPW_LINUX)
      target_link_libraries(tpw_host_tpi_fence_build PRIVATE $<TARGET_FILE:tpw>)
    endif()
    if(WIN32)
      target_link_options(tpw_host_tpi_fence_build PRIVATE -Wl,--export-all-symbols)
    endif()
    add_test(NAME tpi_fence_build COMMAND tpw_host_tpi_fence_build)
  endif()
  # A whole made-up park (tests/headless_park.h: no game data, no window) with the game's own turns, arrivals, saves and
  # drawing lists: the large-crowds mod's 10,000 visitors. The mod is the port's, so these run only with its fixes. Linked as
  # the launcher is, so they also run on Windows.
  if(TPW_PORT_FIX AND TARGET tpw_launcher)
    foreach(park_source ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_large_crowds_world.cpp ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_thing_list_check.cpp)
      string(REGEX REPLACE "^.*/host_(.*)\\.cpp$" "\\1" park_test ${park_source})
      add_library(tpw_host_${park_test}_objects OBJECT ${park_source} launcher/pending_manual.cpp)
      target_include_directories(tpw_host_${park_test}_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
      target_link_libraries(tpw_host_${park_test}_objects PRIVATE SDL3::SDL3)
      set(TPW_PARK_TEST_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_${park_test}.cpp)
      tpw_gen_stubs(${TPW_PARK_TEST_STUBS} tpw_host_${park_test}_objects "Generating stand-ins for the ${park_test} test")
      add_executable(tpw_host_${park_test} $<TARGET_OBJECTS:tpw_host_${park_test}_objects> ${TPW_PARK_TEST_STUBS})
      target_include_directories(tpw_host_${park_test} PRIVATE ${TPW_INCLUDE_DIR} launcher)
      target_link_libraries(tpw_host_${park_test} PRIVATE tpw tpw_platform tpw_launcher_ui)
      if(TPW_LINUX)
        target_link_libraries(tpw_host_${park_test} PRIVATE $<TARGET_FILE:tpw>)
      endif()
      if(WIN32)
        target_link_options(tpw_host_${park_test} PRIVATE -Wl,--export-all-symbols)
      endif()
    endforeach()
    foreach(part count save sprites speed)
      add_test(NAME large_crowds_${part} COMMAND tpw_host_large_crowds_world ${part})
      set_tests_properties(large_crowds_${part} PROPERTIES TIMEOUT 900)
    endforeach()
    # A saved park whose list of things names one past the table is refused and kept.
    add_test(NAME thing_list_check COMMAND tpw_host_thing_list_check)
  endif()
  # First person over the TPI mod's bridges and through its tunnels, walked with the camera's own frame (HandleCamera, the Up
  # and Down keys) on made-up ground, with no game data or window. Linked as the launcher is, so this also runs on Windows
  # and checks the Mac's walls with the fixes OFF.
  if(TARGET tpw_launcher)
    add_library(tpw_host_tpi_first_person_crossings_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_tpi_first_person_crossings.cpp launcher/pending_manual.cpp)
    target_include_directories(tpw_host_tpi_first_person_crossings_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
    target_link_libraries(tpw_host_tpi_first_person_crossings_objects PRIVATE SDL3::SDL3)
    target_compile_definitions(tpw_host_tpi_first_person_crossings_objects PRIVATE TPW_HOST_TPI_FP_CROSSINGS_FIXED=$<BOOL:${TPW_PORT_FIX}>)
    set(TPW_TPI_FP_CROSSINGS_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_tpi_first_person_crossings.cpp)
    tpw_gen_stubs(${TPW_TPI_FP_CROSSINGS_STUBS} tpw_host_tpi_first_person_crossings_objects "Generating stand-ins for the TPI first person test")
    add_executable(tpw_host_tpi_first_person_crossings $<TARGET_OBJECTS:tpw_host_tpi_first_person_crossings_objects> ${TPW_TPI_FP_CROSSINGS_STUBS})
    target_include_directories(tpw_host_tpi_first_person_crossings PRIVATE ${TPW_INCLUDE_DIR} launcher)
    target_link_libraries(tpw_host_tpi_first_person_crossings PRIVATE tpw tpw_platform tpw_launcher_ui)
    if(TPW_LINUX)
      target_link_libraries(tpw_host_tpi_first_person_crossings PRIVATE $<TARGET_FILE:tpw>)
    endif()
    if(WIN32)
      target_link_options(tpw_host_tpi_first_person_crossings PRIVATE -Wl,--export-all-symbols)
    endif()
    add_test(NAME tpi_first_person_crossings COMMAND tpw_host_tpi_first_person_crossings)
  endif()
  # The checks on a mod's mod.json and on the mods' number list (platform/mods.cmake), on made-up mods folders.
  if(TPW_PORT_FIX)
    add_test(NAME mod_manifests COMMAND ${CMAKE_COMMAND} -DMODS_CMAKE=${CMAKE_CURRENT_SOURCE_DIR}/platform/mods.cmake
             -DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}/mod-manifests -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/mod_manifests.cmake)
  endif()
  # What each mod does to saved parks (tests/host_mod_saves.cpp): the game's own save and load on a made-up park, with each mod
  # of the build on and off, against the level its mod.json gives. No game data and no window. A new mod is one row of its
  # table. Linked as tpw_launcher is, with its own stand-ins.
  if(TARGET tpw_launcher AND TPW_PORT_FIX)
    add_library(tpw_host_mod_saves_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_mod_saves.cpp launcher/pending_manual.cpp)
    target_include_directories(tpw_host_mod_saves_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher ${TPW_DECOMP_DIR}/assets)
    target_link_libraries(tpw_host_mod_saves_objects PRIVATE SDL3::SDL3)
    set(TPW_MOD_SAVES_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_mod_saves.cpp)
    tpw_gen_stubs(${TPW_MOD_SAVES_STUBS} tpw_host_mod_saves_objects "Generating stand-ins for the mods' saved parks test")
    add_executable(tpw_host_mod_saves $<TARGET_OBJECTS:tpw_host_mod_saves_objects> ${TPW_MOD_SAVES_STUBS})
    target_include_directories(tpw_host_mod_saves PRIVATE ${TPW_INCLUDE_DIR} launcher)
    target_link_libraries(tpw_host_mod_saves PRIVATE tpw tpw_platform tpw_launcher_ui tpw_assets)
    if(TPW_LINUX)
      target_link_libraries(tpw_host_mod_saves PRIVATE $<TARGET_FILE:tpw>)
    endif()
    if(WIN32)
      target_link_options(tpw_host_mod_saves PRIVATE -Wl,--export-all-symbols)
    endif()
    add_test(NAME mod_saves COMMAND tpw_host_mod_saves ${CMAKE_CURRENT_BINARY_DIR}/mod-saves)
  endif()
  # The keys each build gets (tests/host_pc_keys.cpp, the port's fix pc-keys): the seven real key tables and the keys SDL
  # gives them. Windows and Linux with the port's fixes have the PC original's Key Command Card, the Mac and a build without
  # them the Mac original's. Linked as tpw_launcher is, with its own stand-ins, so Windows CI runs it.
  if(TARGET tpw_launcher)
    add_library(tpw_host_pc_keys_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_pc_keys.cpp launcher/pending_manual.cpp)
    target_include_directories(tpw_host_pc_keys_objects PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
    target_link_libraries(tpw_host_pc_keys_objects PRIVATE SDL3::SDL3)
    target_compile_definitions(tpw_host_pc_keys_objects PRIVATE TPW_HOST_PC_KEYS_FIXED=$<BOOL:${TPW_PORT_FIX}>)
    set(TPW_PC_KEYS_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_pc_keys.cpp)
    tpw_gen_stubs(${TPW_PC_KEYS_STUBS} tpw_host_pc_keys_objects "Generating stand-ins for the PC keys test")
    add_executable(tpw_host_pc_keys $<TARGET_OBJECTS:tpw_host_pc_keys_objects> ${TPW_PC_KEYS_STUBS})
    target_include_directories(tpw_host_pc_keys PRIVATE ${TPW_INCLUDE_DIR} launcher)
    target_link_libraries(tpw_host_pc_keys PRIVATE tpw tpw_platform tpw_launcher_ui)
    if(TPW_LINUX)
      target_link_libraries(tpw_host_pc_keys PRIVATE $<TARGET_FILE:tpw>)
    endif()
    if(WIN32)
      target_link_options(tpw_host_pc_keys PRIVATE -Wl,--export-all-symbols)
    endif()
    add_test(NAME pc_keys COMMAND tpw_host_pc_keys)
  endif()
  # The intro films' proof for the import cards: the genuine GAMESYSTEM_Tick intro states with an empty data/Movies reach the
  # lobby, each missing film skipped and no window made (tests/host_intro_sequence.cpp). Linked as tpw_launcher is.
  if(TARGET tpw_launcher)
    add_library(tpw_host_intro_sequence_objects OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_intro_sequence.cpp
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_intro_sequence_config.cpp launcher/pending_manual.cpp)
    target_include_directories(tpw_host_intro_sequence_objects PRIVATE ${TPW_INCLUDE_DIR}
                               ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform launcher)
    target_link_libraries(tpw_host_intro_sequence_objects PRIVATE SDL3::SDL3)
    set(TPW_INTRO_SEQUENCE_STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs_intro_sequence.cpp)
    tpw_gen_stubs(${TPW_INTRO_SEQUENCE_STUBS} tpw_host_intro_sequence_objects "Generating stand-ins for the intro sequence test")
    add_executable(tpw_host_intro_sequence $<TARGET_OBJECTS:tpw_host_intro_sequence_objects> ${TPW_INTRO_SEQUENCE_STUBS})
    target_include_directories(tpw_host_intro_sequence PRIVATE ${TPW_INCLUDE_DIR} launcher)
    target_link_libraries(tpw_host_intro_sequence PRIVATE tpw tpw_platform tpw_launcher_ui)
    if(TPW_LINUX)
      target_link_libraries(tpw_host_intro_sequence PRIVATE $<TARGET_FILE:tpw>)
    endif()
    if(WIN32)
      target_link_options(tpw_host_intro_sequence PRIVATE -Wl,--export-all-symbols)
    endif()
    add_test(NAME intro_sequence COMMAND tpw_host_intro_sequence)
  endif()
  add_executable(tpw_online_boss_e2e platform/tests/online_boss_e2e.cpp)
  target_include_directories(tpw_online_boss_e2e PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_link_libraries(tpw_online_boss_e2e PRIVATE tpw_platform)
  add_test(NAME online_boss_e2e COMMAND tpw_online_boss_e2e)
  set_tests_properties(online_boss_e2e PROPERTIES SKIP_RETURN_CODE 77)

  if(NOT ANDROID AND TPW_PORT_FIX)
    add_executable(tpw_pixel_bounds_tests platform/tests/pixel_bounds_tests.cpp)
    target_include_directories(tpw_pixel_bounds_tests PRIVATE ${TPW_INCLUDE_DIR})
    add_test(NAME pixel_bounds COMMAND tpw_pixel_bounds_tests)
  endif()

  if(TPW_LINUX)
    # The Vulkan renderer against the system's OpenGL, through the game's OpenGL calls (platform/tests/renderer_tests.cpp):
    # needs a display and a Vulkan device (CI runs it under Xvfb with Mesa's software ones), skips (77) without them.
    add_executable(tpw_renderer_tests platform/tests/renderer_tests.cpp)
    target_include_directories(tpw_renderer_tests PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    target_link_libraries(tpw_renderer_tests PRIVATE tpw_platform)
    add_test(NAME renderer COMMAND tpw_renderer_tests)
    set_tests_properties(renderer PROPERTIES SKIP_RETURN_CODE 77)
  endif()

  # Where the intro films are drawn (include/platform/filmbox.h): pure arithmetic, no game or window.
  add_executable(tpw_host_filmbox ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_filmbox.cpp)
  target_include_directories(tpw_host_filmbox PRIVATE ${TPW_INCLUDE_DIR})
  add_test(NAME filmbox COMMAND tpw_host_filmbox)
  if(TPW_MOVIES)
    # A PC CD's film (an EA .TGQ file) made in the test, opened and decoded the way platform/quicktime.cpp plays one:
    # the ea demuxer, EA TQI pictures, EA ADPCM sound. No game file, no window.
    add_executable(tpw_tgq_tests platform/tests/tgq_tests.cpp)
    target_link_libraries(tpw_tgq_tests PRIVATE tpw_ffmpeg)
    add_test(NAME tgq COMMAND tpw_tgq_tests)
  endif()
  # An older build's language files read by the later program (include/platform/old_text_tables.h): its UITEXT and
  # CHAT_COMMANDS made the later build's, its fonts found by file name. No game, no files.
  add_executable(tpw_host_old_text_tables ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_old_text_tables.cpp)
  target_include_directories(tpw_host_old_text_tables PRIVATE ${TPW_INCLUDE_DIR})
  add_test(NAME old_text_tables COMMAND tpw_host_old_text_tables)
  # A sprite of the particle sprite file read as the texture a particle is drawn with (include/tb_particle.h, include/tb_starfield.h):
  # the record's words line up on the host, so a textured particle has its width. No game, no files.
  add_executable(tpw_host_particle_texture ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_particle_texture.cpp)
  target_include_directories(tpw_host_particle_texture PRIVATE ${TPW_INCLUDE_DIR} ${TPW_DECOMP_DIR}/platform)
  add_test(NAME particle_texture COMMAND tpw_host_particle_texture)
  # The procedural textures of the cells in view when more of the procedural window is in view than Prepare's list and the
  # handler's ring hold (the port's fix proccap): the real CHField::Prepare and GetTexturesUsed on a map of 128 by 128 cells,
  # the gamut, the texture cache and the handler being the test's stand-ins. Made in both builds; without the port's fixes
  # it checks only a view the list holds, since the original reads past the list in the others, as the game did.
  add_executable(tpw_host_proc_cap ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_proc_cap.cpp ${TPW_DECOMP_DIR}/src/engine/tb_hfield.cpp
                 ${TPW_DECOMP_DIR}/platform/arena.cpp)
  target_include_directories(tpw_host_proc_cap PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  # the test's own switch for the fixed path: the export takes TPW_PORT_FIX out of tests/, so the test cannot use it
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_proc_cap PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_proc_cap NAME proc_cap KEEP
    __ZN7CHField7PrepareEv   # CHField::Prepare()
    __ZN7CHField15GetTexturesUsedEPPvRiPP13CTextureEntry   # CHField::GetTexturesUsed(void**, int&, CTextureEntry**)
    __ZN7CHField14QSort_texturesEPPvii   # CHField::QSort_textures(void**, int, int)
    _gPortProcCapped   # the port's fix proccap (only in the port's builds)
    _gTileOverlays)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_proc_cap PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME proc_cap COMMAND tpw_host_proc_cap)
  endif()
  # The texture cache's pages when a frame asks for more than they hold (the port's fix cachegrow): the real
  # CTextureCache::GenerateTexturePages and PortCacheGrow, the packing and the making of pages being the test's stand-ins.
  # Made in both builds; without the port's fixes it checks only the original's settings, which never grow the cache.
  add_executable(tpw_host_cache_grow ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_cache_grow.cpp ${TPW_DECOMP_DIR}/src/engine/TextureCache.cpp)
  target_include_directories(tpw_host_cache_grow PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  # the test's own switch for the fixed path, as proc_cap's
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_cache_grow PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_cache_grow NAME cache_grow KEEP
    __ZN13CTextureCache20GenerateTexturePagesEv   # CTextureCache::GenerateTexturePages()
    __Z13PortCacheGrowR13CTextureCacheP13CTextureEntry   # PortCacheGrow(CTextureCache&, CTextureEntry*) (only in the port's builds)
    _gPortCachePagesAdded   # the port's fix cachegrow (only in the port's builds)
    _gPortCachePagesOpened)   # the same
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_cache_grow PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME cache_grow COMMAND tpw_host_cache_grow)
  endif()
  # How much one view of the park may hold (the port's fix farlimits): the real CRenderList::AddEntry and RenderByTexture and
  # the real CRenderMemory with more mesh nodes, vertices and face sets than the original has room for, on made-up nodes.
  # Made in both builds; without the port's fixes it checks the original's limits.
  add_executable(tpw_host_far_limits ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_far_limits.cpp
    ${TPW_DECOMP_DIR}/src/engine/RenderList.cpp ${TPW_DECOMP_DIR}/src/engine/RenderMemory.cpp ${TPW_DECOMP_DIR}/platform/arena.cpp)
  target_include_directories(tpw_host_far_limits PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  # the test's own switch for the fixed path, as proc_cap's
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_far_limits PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_far_limits NAME far_limits KEEP
    __ZN11CRenderList8AddEntryER7CMatrixS1_PP6CLightP9tag_sNodei   # CRenderList::AddEntry(CMatrix&, CMatrix&, CLight**, tag_sNode*, int)
    __ZN11CRenderList5ResetEv   # CRenderList::Reset()
    __ZN11CRenderList15RenderByTextureEv   # CRenderList::RenderByTexture()
    __ZN13CRenderMemoryC1Ev   # CRenderMemory::CRenderMemory()
    __ZN13CRenderMemory4InitEv   # CRenderMemory::Init()
    __ZN13CRenderMemory5CloseEv   # CRenderMemory::Close()
    __ZN13CRenderMemory5ResetEi   # CRenderMemory::Reset(int)
    __ZN13CRenderMemory18GetVertexBufferPtrEi   # CRenderMemory::GetVertexBufferPtr(int)
    __ZN13CRenderMemory8LoadInfoEi   # CRenderMemory::LoadInfo(int)
    __ZN13CRenderMemory8SaveInfoEPcPt   # CRenderMemory::SaveInfo(char*, unsigned short*)
    __ZN13CRenderMemory20GetVertexEndPositionEv   # CRenderMemory::GetVertexEndPosition()
    __ZN13CRenderMemory19GetIndexEndPositionEv   # CRenderMemory::GetIndexEndPosition()
    _gRenderFaces
    _gRenderGroups)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_far_limits PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME far_limits COMMAND tpw_host_far_limits)
  endif()
  # The cut-out textures' alpha test on cards that calculate alpha differently (the port's fix opaquealpha): the real
  # COpenGLDrawPrimitive::SetBlendingMode, OpenGL being the test's stand-in. Made in both builds; without the port's fixes it
  # checks the original's test.
  add_executable(tpw_host_opaque_alpha ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_opaque_alpha.cpp
    ${TPW_DECOMP_DIR}/src/engine/DrawPrimitiveOpenGL.cpp)
  target_include_directories(tpw_host_opaque_alpha PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  # the test's own switch for the fixed path, as proc_cap's
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_opaque_alpha PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_opaque_alpha NAME opaque_alpha KEEP
    __ZN20COpenGLDrawPrimitive15SetBlendingModeEi   # COpenGLDrawPrimitive::SetBlendingMode(int)
    _gOpenGLBlendModes)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_opaque_alpha PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME opaque_alpha COMMAND tpw_host_opaque_alpha)
  endif()
  # The shadows on the ground at the port's farther zooms (the port's fix fardepth): the engine's own projection, transform and
  # depth curve. Made in both builds; without the port's fixes it shows the original's depths and their fault at zoom 800.
  add_executable(tpw_host_far_depth ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_far_depth.cpp
    ${TPW_DECOMP_DIR}/src/engine/MatrixPowerPC.cpp ${TPW_DECOMP_DIR}/src/engine/tb_matrix.cpp
    ${TPW_DECOMP_DIR}/src/engine/tb_resource_display.cpp)
  target_include_directories(tpw_host_far_depth PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  # the test's own switch for the fixed path, as proc_cap's
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_far_depth PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_far_depth NAME far_depth KEEP
    __ZN14CMatrixPowerPC10MultMatrixEPKfS1_Pf   # CMatrixPowerPC::MultMatrix(float const*, float const*, float*)
    __ZN14CMatrixPowerPC11TransformUVEP16STMCoordinateSetP6sUVSetiii   # CMatrixPowerPC::TransformUV(STMCoordinateSet*, sUVSet*, int, int, int)
    __ZN14CMatrixPowerPC5LightEP11SFVF_TLCTEXP9tag_sNodeP8sFaceSeti   # CMatrixPowerPC::Light(SFVF_TLCTEX*, tag_sNode*, sFaceSet*, int)
    __ZN14CMatrixPowerPC7ProjectEPviii   # CMatrixPowerPC::Project(void*, int, int, int)
    __ZN14CMatrixPowerPC9TransformEP7sMatrixPvP14sVertexPosnSetiii   # CMatrixPowerPC::Transform(sMatrix*, void*, sVertexPosnSet*, int, int, int)
    __ZN14CMatrixPowerPC9TransformEP7sMatrixPvS2_iiii   # CMatrixPowerPC::Transform(sMatrix*, void*, void*, int, int, int, int)
    __ZN14CMatrixPowerPCD1Ev   # CMatrixPowerPC::~CMatrixPowerPC()
    __ZN14CTransformBaseD1Ev   # CTransformBase::~CTransformBase()
    __Z11Matrix_Initv   # Matrix_Init()
    __Z12Matrix_Closev   # Matrix_Close()
    __Z18PreprocessMatricesv   # PreprocessMatrices()
    __ZN7CMatrix7InverseEv   # CMatrix::Inverse()
    __ZN7CMatrix10ProjectionEfff   # CMatrix::Projection(float, float, float)
    __ZN7CMatrix16AdjustProjectionEf   # CMatrix::AdjustProjection(float)
    __Z6ludcmpR7sMatrixPiPf   # ludcmp(sMatrix&, int*, float*)
    __Z6lubksbR7sMatrixPiPf   # lubksb(sMatrix&, int*, float*)
    __ZN8CDisplay6ZSetupEfff   # CDisplay::ZSetup(float, float, float)
    _gProjectionFOV
    _gProjectionFar
    _gProjectionNear
    _gScreenMatrix
    _gViewAngle
    _gViewDir2D
    _gViewDir2DPtr
    _gei_FinalMatrix
    _gei_InternalFinalMatrix
    _gei_InternalInvViewMatrix
    _gei_InternalViewMatrix
    _gei_InvViewMatrix
    _gei_LightMatrix
    _gei_MathUnit
    _gei_ProjectionMatrix
    _gei_ViewMatrix)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_far_depth PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME far_depth COMMAND tpw_host_far_depth)
  endif()
  # Tall coaster supports whose ground footprint is outside the ride camera's view.
  add_executable(tpw_host_pylon_visibility ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_pylon_visibility.cpp
    ${TPW_DECOMP_DIR}/src/game/TPMesh.cpp ${TPW_DECOMP_DIR}/src/engine/MapWho.cpp
    ${TPW_DECOMP_DIR}/src/engine/tb_hfield.cpp ${TPW_DECOMP_DIR}/src/engine/Clipping.cpp ${TPW_DECOMP_DIR}/platform/arena.cpp)
  target_include_directories(tpw_host_pylon_visibility PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_pylon_visibility PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_pylon_visibility NAME pylon_visibility KEEP
    __Z20PortDrawCoasterPylonP16tag_sRideAnimSet
    __Z14EnableMeshDrawP9tag_sMesh8HFieldXZS1_
    __Z14EnableMeshDrawP9tag_sMesh
    __Z15DisableMeshDrawP9tag_sMesh8HFieldXZS1_
    __Z15DisableMeshDrawP9tag_sMesh
    __ZN7CMapWho8Link_AddEPP12SMapLinkTypeP12CMapLinkBase
    __ZN7CMapWho4LinkEP12CMapLinkBasei
    __ZN7CMapWho4LinkEiiiiP12CMapLinkBasei
    __ZN7CMapWho6UnlinkEP12CMapLinkBasei
    __ZN7CMapWho6UnlinkEiiiiP12CMapLinkBase
    __ZN7CMapWho17PrepareWorldspaceEv
    __ZN12SMapLinkType13PrepareLightsEv
    __ZN7CHField16DivideAndConquerEv
    __ZN7CHField11TestConQuadEiiii
    __ZN9CClipping12CPP_TestDataEPhPvS0_PKviij)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_pylon_visibility PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME pylon_visibility COMMAND tpw_host_pylon_visibility)
  endif()
  # The ground the free camera sees toward the horizon (the port's fix freecam): the real CHField::DivideAndConquer and
  # TestConQuad and the clipper's outside codes on Land of Invention's map, the math unit being the test's stand-in. Made
  # in both builds; without the port's fixes it checks only the normal camera, the original's cells and far plane.
  add_executable(tpw_host_free_view ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_free_view.cpp ${TPW_DECOMP_DIR}/src/engine/tb_hfield.cpp
                 ${TPW_DECOMP_DIR}/src/engine/Clipping.cpp ${TPW_DECOMP_DIR}/src/engine/Gamut.cpp)
  target_include_directories(tpw_host_free_view PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  # the test's own switch for the fixed path, as proc_cap's
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_free_view PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_free_view NAME free_view KEEP
    __ZN7CHField16DivideAndConquerEv   # CHField::DivideAndConquer()
    __ZN7CHField11TestConQuadEiiii   # CHField::TestConQuad(int, int, int, int)
    __ZN9CClipping12CPP_TestDataEPhPvS0_PKviij   # CClipping::CPP_TestData(unsigned char*, void*, unsigned char*, void const*, int, int, unsigned int)
    __ZN6CGamut14CalculateGamutEv   # CGamut::CalculateGamut()
    __ZN6CGamut21GetHFieldIntersectionEP10_D3DVECTOR   # CGamut::GetHFieldIntersection(_D3DVECTOR*)
    __ZN6CGamut8GetQuadsEv   # CGamut::GetQuads()
    __Z19GenerateClipXVector10_D3DVECTORS_f   # GenerateClipXVector(_D3DVECTOR, _D3DVECTOR, float)
    __Z19GenerateClipZVector10_D3DVECTORS_f   # GenerateClipZVector(_D3DVECTOR, _D3DVECTOR, float)
    __ZN8CPolygon16IsOutsideOfPlaneE10_D3DVECTORi   # CPolygon::IsOutsideOfPlane(_D3DVECTOR, int)
    __ZN8CPolygon25GetNewVertexOutsideStatusE10_D3DVECTOR   # CPolygon::GetNewVertexOutsideStatus(_D3DVECTOR)
    __ZN8CPolygon8DumpDataEP10_D3DVECTOR)   # CPolygon::DumpData(_D3DVECTOR*)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_free_view PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME free_view COMMAND tpw_host_free_view)
  endif()
  # The launcher's "Hide lightning flash" (the port's fix lightflash, include/PortLightningFlash.h): a strike's flash over the
  # whole screen and the bolts, frame after frame, with the setting off and on; the real CRain::__RenderLightning,
  # __LightningFlash, LightningFlash, AddLightning and SLightning::Init, the clock, the random numbers and the two drawings
  # being the test's stand-ins. Made in both builds; without the port's fixes it checks only the original's flash.
  add_executable(tpw_host_lightning_flash ${CMAKE_CURRENT_SOURCE_DIR}/tests/host_lightning_flash.cpp ${TPW_DECOMP_DIR}/src/engine/Rain.cpp)
  target_include_directories(tpw_host_lightning_flash PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
  target_compile_options(tpw_host_lightning_flash PRIVATE -Wno-invalid-offsetof)   # the game's headers check their layouts with offsetof
  # the test's own switch for the fixed path, as proc_cap's
  if(TPW_PORT_FIX)
    target_compile_definitions(tpw_host_lightning_flash PRIVATE TPW_TEST_PORT_FIX)
  endif()
  tpw_slice(TARGET tpw_host_lightning_flash NAME lightning_flash KEEP
    __ZN5CRain17__RenderLightningEv   # CRain::__RenderLightning()
    __ZN5CRain16__LightningFlashEv   # CRain::__LightningFlash()
    __ZN5CRain14LightningFlashEv   # CRain::LightningFlash()
    __ZN5CRain12AddLightningE10_D3DVECTORS0_ii   # CRain::AddLightning(_D3DVECTOR, _D3DVECTOR, int, int)
    __ZN10SLightning4InitE10_D3DVECTORS0_ii)   # SLightning::Init(_D3DVECTOR, _D3DVECTOR, int, int)
  if(tpw_platform_tests_skipped)
    set_target_properties(tpw_host_lightning_flash PROPERTIES EXCLUDE_FROM_ALL ON)
  else()
    add_test(NAME lightning_flash COMMAND tpw_host_lightning_flash)
  endif()

  # The launcher's own window (launcher/ui/): widgets drawn with SDL_Renderer, text with stb_truetype
  # (third_party/stb/), in the fonts of third_party/fonts/, which are compiled in as byte arrays written here at
  # configure time, so the launcher needs no files beside it to draw its window.
  set(TPW_UI_FONTS
      kFredokaBold third_party/fonts/fredoka/Fredoka-Bold.ttf
      kFredokaSemiBold third_party/fonts/fredoka/Fredoka-SemiBold.ttf
      kNunitoRegular third_party/fonts/nunito/Nunito-Regular.ttf
      kNunitoBold third_party/fonts/nunito/Nunito-Bold.ttf)
  set(TPW_UI_FONTS_CPP ${CMAKE_CURRENT_BINARY_DIR}/ui_fonts.cpp)
  set(fonts_text "// Written by CMakeLists.txt from third_party/fonts/ (SIL Open Font License 1.1, see the OFL.txt files).\n")
  string(APPEND fonts_text "#include <cstddef>\nnamespace tpw::ui::fontdata {\n")
  list(LENGTH TPW_UI_FONTS fonts_length)
  math(EXPR fonts_last "${fonts_length} - 1")
  foreach(i RANGE 0 ${fonts_last} 2)
    math(EXPR j "${i} + 1")
    list(GET TPW_UI_FONTS ${i} name)
    list(GET TPW_UI_FONTS ${j} font)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${font})
    file(READ ${CMAKE_CURRENT_SOURCE_DIR}/${font} hex HEX)
    string(LENGTH "${hex}" hex_length)
    math(EXPR size "${hex_length} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
    string(APPEND fonts_text "extern const unsigned char ${name}[];\nconst unsigned char ${name}[] = {\n${hex}\n};\n")
    string(APPEND fonts_text "extern const size_t ${name}Size;\nconst size_t ${name}Size = ${size};\n")
  endforeach()
  string(APPEND fonts_text "}  // namespace tpw::ui::fontdata\n")
  file(WRITE ${TPW_UI_FONTS_CPP}.new "${fonts_text}")
  configure_file(${TPW_UI_FONTS_CPP}.new ${TPW_UI_FONTS_CPP} COPYONLY)
  # The libraries' license texts, as published beside their sources, compiled in the same way (as text ending in a
  # zero) for the About / Game Data box's Licenses box (versions.cpp): their licenses ask that the notices go with every
  # copy of the program, and the release archives hold only the program and README.md.
  set(TPW_UI_LICENSES
      kSdl ${CMAKE_CURRENT_SOURCE_DIR}/third_party/SDL3/LICENSE.txt
      kZlib ${TPW_DECOMP_DIR}/third_party/zlib/LICENSE
      kLibarchive ${TPW_DECOMP_DIR}/third_party/libarchive/COPYING
      kXz ${TPW_DECOMP_DIR}/third_party/xz/COPYING.0BSD
      kStb ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb/LICENSE
      kFredoka ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/fredoka/OFL.txt
      kNunito ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/nunito/OFL.txt
      kLgpl ${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/COPYING.LGPLv2.1)
  set(TPW_UI_LICENSES_CPP ${CMAKE_CURRENT_BINARY_DIR}/ui_licenses.cpp)
  set(licenses_text "// Written by CMakeLists.txt from the license files in third_party/.\n")
  string(APPEND licenses_text "namespace tpw::ui::licensedata {\n")
  list(LENGTH TPW_UI_LICENSES licenses_length)
  math(EXPR licenses_last "${licenses_length} - 1")
  foreach(i RANGE 0 ${licenses_last} 2)
    math(EXPR j "${i} + 1")
    list(GET TPW_UI_LICENSES ${i} name)
    list(GET TPW_UI_LICENSES ${j} license)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${license})
    file(READ ${license} hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
    string(APPEND licenses_text "extern const char ${name}[];\nconst char ${name}[] = {\n${hex}0x00\n};\n")
  endforeach()
  string(APPEND licenses_text "}  // namespace tpw::ui::licensedata\n")
  file(WRITE ${TPW_UI_LICENSES_CPP}.new "${licenses_text}")
  configure_file(${TPW_UI_LICENSES_CPP}.new ${TPW_UI_LICENSES_CPP} COPYONLY)

  file(GLOB TPW_LAUNCHER_UI_SOURCES CONFIGURE_DEPENDS launcher/ui/*.cpp)
  # launcher/net/: the only network code of the port (the update check's questions, over the system's curl). Nothing else
  # may talk to the internet: devtools/check_offline.py holds the tree to that (port_CONTRIBUTING.md, "Playable offline").
  add_library(tpw_launcher_ui STATIC ${TPW_LAUNCHER_UI_SOURCES} launcher/net/net.cpp ${TPW_UI_FONTS_CPP}
              ${TPW_UI_LICENSES_CPP})
  target_include_directories(tpw_launcher_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/launcher/ui ${CMAKE_CURRENT_SOURCE_DIR}/launcher/net)
  target_include_directories(tpw_launcher_ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb ${TPW_DECOMP_DIR}/platform)   # path_text.h
  target_link_libraries(tpw_launcher_ui PUBLIC SDL3::SDL3 tpw_assets ZLIB::ZLIB)
  # Lets the tests of Update and Relaunch answer in GitHub's place (launcher/net/net.h). Never on in a launcher given to
  # players: nothing that builds one sets it, and ctest "update_test_hooks" reads the built program for it.
  option(TPW_UPDATE_TEST_HOOKS "For the updater's own tests: TPW_NET_CURL names the program asked instead of curl" OFF)
  if(TPW_UPDATE_TEST_HOOKS)
    target_compile_definitions(tpw_launcher_ui PRIVATE TPW_UPDATE_TEST_HOOKS=1)
  endif()
  # The launcher's version: launcher/VERSION.txt is the one place it is written (not launcher/VERSION: launcher/ is an
  # include folder, and on a case-blind disk that name would stand in for the C++ header <version>). The window's corner,
  # the About box, --version and the log file's first line all take it from here. A release is X.Y.Z, and only its tag
  # (vX.Y.Z) says so; between releases main says the next one with -dev (0.0.4-dev), so a build of main never passes for a
  # release. The Windows version resource and the macOS Info.plist take the numbers only (TPW_LAUNCHER_VERSION_NUMBER).
  file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/launcher/VERSION.txt TPW_LAUNCHER_VERSION LIMIT_COUNT 1)
  if(NOT TPW_LAUNCHER_VERSION MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)(-dev)?$")
    message(FATAL_ERROR "launcher/VERSION.txt: \"${TPW_LAUNCHER_VERSION}\" is not a version like 0.1.0 or 0.2.0-dev")
  endif()
  set(TPW_LAUNCHER_VERSION_NUMBER "${CMAKE_MATCH_1}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/launcher/VERSION.txt)
  target_compile_definitions(tpw_launcher_ui PUBLIC TPW_LAUNCHER_VERSION="${TPW_LAUNCHER_VERSION}")
  # The product's name as the system shows it, read from launcher/ui/theme.h (TPW_UI_PRODUCT_NAME), its one place, for the
  # Windows version resource and the macOS Info.plist below.
  file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/launcher/ui/theme.h tpw_name_line REGEX "^#define TPW_UI_PRODUCT_NAME \"" LIMIT_COUNT 1)
  if(NOT tpw_name_line MATCHES "^#define TPW_UI_PRODUCT_NAME \"([^\"]+)\"")
    message(FATAL_ERROR "launcher/ui/theme.h: no #define TPW_UI_PRODUCT_NAME \"...\" line")
  endif()
  set(TPW_BUNDLE_NAME "${CMAKE_MATCH_1}")
  set(TPW_BUNDLE_EXECUTABLE tpw_launcher)
  string(REPLACE "." "," TPW_LAUNCHER_VERSION_COMMAS "${TPW_LAUNCHER_VERSION_NUMBER}")
  if(WIN32)
    # The executable's resources (launcher/win/launcher.rc.in): the version resource (FileVersion, ProductVersion,
    # ProductName and a FileDescription of the name with its version, which Explorer's Details and the Task Manager show)
    # and the icon Explorer, the taskbar and the Start menu shortcut show for tpw_launcher.exe. The icon is the launcher's
    # stand-in (launcher/app_icon_standin.cpp, the same code the window shows before a game is imported), written as a
    # multi-size .ico into the build folder by tpw_make_ico (launcher/win/make_ico.cpp) at build time: no picture file is
    # in the tree. The manifest (launcher/win/tpw_launcher.manifest) makes UTF-8 the process's code page, for the paths of a
    # player's name outside plain ASCII (platform/path_text.h). Compiled by the toolchain's resource compiler (llvm-mingw's
    # windres, or MSVC's rc); without one the build goes on without the resources, as before, and build.yml's check fails.
    include(CheckLanguage)
    check_language(RC)
    if(CMAKE_RC_COMPILER)
      enable_language(RC)
      add_executable(tpw_make_ico launcher/win/make_ico.cpp launcher/app_icon_standin.cpp)
      target_include_directories(tpw_make_ico PRIVATE launcher)
      target_link_libraries(tpw_make_ico PRIVATE tpw_assets)
      set(TPW_LAUNCHER_ICO ${CMAKE_CURRENT_BINARY_DIR}/tpw_launcher.ico)
      add_custom_command(
        OUTPUT ${TPW_LAUNCHER_ICO}
        COMMAND tpw_make_ico ${TPW_LAUNCHER_ICO}
        DEPENDS tpw_make_ico
        VERBATIM
        COMMENT "Drawing the launcher's icon")
      set(TPW_LAUNCHER_MANIFEST ${CMAKE_CURRENT_SOURCE_DIR}/launcher/win/tpw_launcher.manifest)
      configure_file(launcher/win/launcher.rc.in ${CMAKE_CURRENT_BINARY_DIR}/launcher.rc @ONLY)
      # the .ico is listed as a source so that its command belongs to the target; the .rc is compiled again when it or the
      # manifest changes
      set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/launcher.rc PROPERTIES OBJECT_DEPENDS "${TPW_LAUNCHER_ICO};${TPW_LAUNCHER_MANIFEST}")
      target_sources(tpw_launcher PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/launcher.rc ${TPW_LAUNCHER_ICO})
    else()
      message(STATUS "tpw: no resource compiler, tpw_launcher.exe has no version resource and no icon")
    endif()
  endif()
  if(APPLE)
    # The launcher's Info.plist (launcher/macos/Info.plist.in). The bare tpw_launcher, the one file the scripts, the README,
    # the installer and CI all run (build/tpw_launcher), carries it embedded in its __TEXT,__info_plist section: that names
    # the program in Cmd-Tab and Force Quit (CFBundleName, "STP/TPW Launcher"; the maintainer, 2026-10-25), gives it its identifier,
    # and is the plist of the application bundle the launcher makes beside itself at run time and runs from, which names it
    # in the Dock (launcher/app_bundle.cpp). Its icon is set at run time too (launcher/app_icon.cpp). TPW_BUNDLE (off by
    # default) builds a .app bundle around it instead, with the same plist.
    option(TPW_BUNDLE "Build the macOS launcher as an .app bundle (launcher/macos/Info.plist.in)" OFF)
    set(TPW_BUNDLE_IDENTIFIER "org.tpw-port.launcher" CACHE STRING "The launcher's CFBundleIdentifier")
    configure_file(launcher/macos/Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)
    if(TPW_BUNDLE)
      set_target_properties(tpw_launcher PROPERTIES MACOSX_BUNDLE ON
                            MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist)
    else()
      target_link_options(tpw_launcher PRIVATE "LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
      set_property(TARGET tpw_launcher APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/Info.plist)
    endif()
  endif()
  # The About box's versions (launcher/ui/versions.cpp) come from the libraries' own headers: libjpeg's, libarchive's,
  # liblzma's and FFmpeg's (headers only; the game's platform layer and tpw_assets link them), and the stb headers' first
  # lines, which carry their versions.
  target_include_directories(tpw_launcher_ui PRIVATE $<TARGET_PROPERTY:tpw_libjpeg,INTERFACE_INCLUDE_DIRECTORIES>)
  target_include_directories(tpw_launcher_ui PRIVATE $<TARGET_PROPERTY:tpw_archive,INTERFACE_INCLUDE_DIRECTORIES>
                             $<TARGET_PROPERTY:tpw_lzma,INTERFACE_INCLUDE_DIRECTORIES>)
  target_compile_definitions(tpw_launcher_ui PRIVATE LIBARCHIVE_STATIC LZMA_API_STATIC)
  if(TPW_MOVIES)
    target_include_directories(tpw_launcher_ui PRIVATE $<TARGET_PROPERTY:tpw_ffmpeg,INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_definitions(tpw_launcher_ui PRIVATE TPW_HAVE_FFMPEG=1)
  endif()
  foreach(stb_header truetype rect_pack)
    file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb/stb_${stb_header}.h stb_first LIMIT_COUNT 1)
    if(NOT stb_first MATCHES " - v([0-9.]+) - ")
      message(FATAL_ERROR "third_party/stb/stb_${stb_header}.h: no version on its first line")
    endif()
    string(TOUPPER ${stb_header} stb_upper)
    target_compile_definitions(tpw_launcher_ui PRIVATE TPW_STB_${stb_upper}_VERSION="${CMAKE_MATCH_1}")
  endforeach()

  # Every screen of the launcher's window drawn offscreen (SDL's software renderer, no window) from a scripted import,
  # written as PNG files for a look by eye: to TPW_UI_SCREENS_DIR, or to ui-screens/ in the build folder.
  add_executable(tpw_launcher_ui_tests launcher/ui/tests/host_ui_screens.cpp)
  target_link_libraries(tpw_launcher_ui_tests PRIVATE tpw_launcher_ui)
  target_include_directories(tpw_launcher_ui_tests PRIVATE $<TARGET_PROPERTY:tpw_archive,INTERFACE_INCLUDE_DIRECTORIES>
                             $<TARGET_PROPERTY:tpw_lzma,INTERFACE_INCLUDE_DIRECTORIES>)
  target_compile_definitions(tpw_launcher_ui_tests PRIVATE LIBARCHIVE_STATIC LZMA_API_STATIC)
  if(TPW_MOVIES)
    target_compile_definitions(tpw_launcher_ui_tests PRIVATE TPW_TEST_FFMPEG=1)
  endif()
  target_compile_definitions(tpw_launcher_ui_tests PRIVATE TPW_UI_SCREENS_DEFAULT="${CMAKE_CURRENT_BINARY_DIR}/ui-screens")
  add_test(NAME launcher_ui COMMAND tpw_launcher_ui_tests)
  # The bundled libraries' headers win over other copies of them in CPATH, which Apple's cc sets to /usr/local/include
  # (tests/host_bundled_headers.cpp, tpw-port #142): compiled with CPATH naming headers that stop the build.
  set(TPW_OTHER_HEADERS ${CMAKE_CURRENT_BINARY_DIR}/other-headers)
  foreach(header archive.h lzma.h zlib.h zconf.h libavcodec/avcodec.h libavutil/avconfig.h
                 libavutil/common.h)
    file(WRITE ${TPW_OTHER_HEADERS}/${header} "#error \"${header} is not the bundled one (tpw-port #142)\"\n")
  endforeach()
  add_executable(tpw_bundled_headers_tests tests/host_bundled_headers.cpp)
  target_link_libraries(tpw_bundled_headers_tests PRIVATE tpw_archive tpw_lzma tpw_zlib)
  if(TPW_MOVIES)
    target_link_libraries(tpw_bundled_headers_tests PRIVATE tpw_ffmpeg)
    target_compile_definitions(tpw_bundled_headers_tests PRIVATE TPW_HAVE_FFMPEG=1)
  endif()
  set_target_properties(tpw_bundled_headers_tests PROPERTIES
                        CXX_COMPILER_LAUNCHER "${CMAKE_COMMAND};-E;env;CPATH=${TPW_OTHER_HEADERS}")
  add_test(NAME bundled_headers COMMAND tpw_bundled_headers_tests)
  add_test(NAME launcher_language_ui COMMAND tpw_launcher_ui_tests --language-only
           "${CMAKE_BINARY_DIR}/language-ui-screens")
  if(TPW_PORT_FIX)
    add_executable(tpw_unofficial_language_tests launcher/ui/tests/host_unofficial_language.cpp launcher/sam_originals.cpp)
    target_link_libraries(tpw_unofficial_language_tests PRIVATE tpw_launcher_ui)
    # the archive and InstallShield fixture writers (assets/tests: in tpw-port, the tpw-decomp submodule's)
    target_include_directories(tpw_unofficial_language_tests PRIVATE ${TPW_DECOMP_DIR}/assets/tests launcher)
    add_test(NAME unofficial_language COMMAND tpw_unofficial_language_tests
             "${CMAKE_BINARY_DIR}/unofficial-language-test")
  endif()
  # The launcher's reads and writes of the game's settings files (launcher/ui/game_settings.h).
  add_executable(tpw_game_settings_tests launcher/ui/tests/game_settings_tests.cpp)
  target_link_libraries(tpw_game_settings_tests PRIVATE tpw_launcher_ui)
  add_test(NAME game_settings COMMAND tpw_game_settings_tests)
  # The same files against the game's own code: the real CPlayerSettings load and save, the file calls and the sound table being
  # the test's stand-ins, and the real size lists (launcher/game_size_rules.h). Made only with the port's fixes, as the
  # Settings box's Game options are.
  if(TPW_PORT_FIX)
    add_executable(tpw_settings_sync_test launcher/ui/tests/settings_sync_game_test.cpp ${TPW_DECOMP_DIR}/src/game/TPSettings.cpp)
    target_include_directories(tpw_settings_sync_test PRIVATE ${TPW_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/launcher
                               ${CMAKE_CURRENT_SOURCE_DIR}/platform ${TPW_DECOMP_DIR}/platform)
    target_link_libraries(tpw_settings_sync_test PRIVATE tpw_launcher_ui)
    tpw_slice(TARGET tpw_settings_sync_test NAME settings_sync KEEP
      __ZN15CPlayerSettings4InitEv   # CPlayerSettings::Init()
      __ZN15CPlayerSettingsD1Ev   # CPlayerSettings::~CPlayerSettings()
      __ZN15CPlayerSettingsD2Ev
      __ZN15CPlayerSettings10LoadGlobalER23TbDynamicStringTemplateIcE   # CPlayerSettings::LoadGlobal
      __ZN15CPlayerSettings10SaveGlobalER23TbDynamicStringTemplateIcE   # CPlayerSettings::SaveGlobal
      __ZN15CPlayerSettings15SerialiseGlobalEPvij   # CPlayerSettings::SerialiseGlobal
      __ZN15CPlayerSettings14SerialiseLocalEPvij   # CPlayerSettings::SerialiseLocal
      __ZN15CPlayerSettings13SetResolutionENS_11eRESOLUTIONE)   # CPlayerSettings::SetResolution
    if(tpw_platform_tests_skipped)
      set_target_properties(tpw_settings_sync_test PROPERTIES EXCLUDE_FROM_ALL ON)
    else()
      add_test(NAME settings_sync COMMAND tpw_settings_sync_test)
    endif()
  endif()
  # The network module (launcher/net/) and the update check (launcher/ui/updater.h): no answer, fast, when nothing
  # answers; junk refused; the Update button's runs of the script. Its curl is the test program itself (TPW_NET_CURL, in
  # this program's own copy of net.cpp: the launcher's has no such hook), so it needs no internet and runs where networking
  # is blocked (the CI's offline runs).
  add_executable(tpw_update_tests launcher/net/tests/update_tests.cpp launcher/net/net.cpp)
  target_link_libraries(tpw_update_tests PRIVATE tpw_launcher_ui)
  target_compile_definitions(tpw_update_tests PRIVATE TPW_UPDATE_TEST_HOOKS=1
                             TPW_LAUNCHER_HAS_TEST_HOOKS=$<BOOL:${TPW_UPDATE_TEST_HOOKS}>)
  # The online.txt to publish in tpw-port (at its root there, devtools/split here) parses to the built-in address.
  foreach(online_txt online.txt devtools/split/online.txt)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${online_txt})
      target_compile_definitions(tpw_update_tests PRIVATE TPW_ONLINE_TXT="${CMAKE_CURRENT_SOURCE_DIR}/${online_txt}")
      break()
    endif()
  endforeach()
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/install.sh)
    target_compile_definitions(tpw_update_tests PRIVATE TPW_INSTALL_SH="${CMAKE_CURRENT_SOURCE_DIR}/install.sh")
  endif()
  add_test(NAME update COMMAND tpw_update_tests)
  # "Update and Relaunch" of the Linux AppImage (launcher/ui/appimage_update.h), on files the test makes: every way it can
  # fail, each leaving a whole launcher. The real thing: .github/installer-ci/appimage_e2e.py.
  add_executable(tpw_appimage_update_tests launcher/ui/tests/appimage_update_tests.cpp)
  target_link_libraries(tpw_appimage_update_tests PRIVATE tpw_launcher_ui)
  add_test(NAME appimage_update COMMAND tpw_appimage_update_tests)
  # The launcher of this very build cannot be pointed at another server (or can, when the option is on: the control), and
  # nothing that makes a launcher for players turns the option on.
  if(TARGET tpw_launcher)
    add_test(NAME update_test_hooks COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_update_hooks.py
             --program $<TARGET_FILE:tpw_launcher> --hooks $<IF:$<BOOL:${TPW_UPDATE_TEST_HOOKS}>,on,off>)
  endif()
  # The game's own application on a Mac (launcher/game_app.h), the part that runs everywhere: the bundles' names, the
  # Info.plist the launcher writes for them, the arguments both ways and the .icns it writes from the icon.
  add_executable(tpw_game_app_tests launcher/tests/game_app_tests.cpp launcher/game_app.cpp)
  target_include_directories(tpw_game_app_tests PRIVATE launcher)
  target_link_libraries(tpw_game_app_tests PRIVATE tpw_assets)
  add_test(NAME game_app COMMAND tpw_game_app_tests)
  # The Settings switch Fill Around Camera (launcher/fill_notch.h, tpw-port issue #131): SDL's full-screen Spaces hint is
  # set only when launcher.ini's fill_notch is 1, and a full-screen start with it takes the screen's own shape.
  add_executable(tpw_fill_notch_tests launcher/tests/fill_notch_tests.cpp)
  target_include_directories(tpw_fill_notch_tests PRIVATE launcher ${TPW_INCLUDE_DIR})
  target_link_libraries(tpw_fill_notch_tests PRIVATE SDL3::SDL3)
  add_test(NAME fill_notch COMMAND tpw_fill_notch_tests)
  # macOS asks no question about reopening windows after a crash (launcher/window_state.h): the setting is registered for the
  # process, written nowhere, and makes no application; and LauncherMain does it before its arguments and SDL.
  add_executable(tpw_window_state_tests launcher/tests/window_state_tests.cpp launcher/window_state.cpp)
  target_include_directories(tpw_window_state_tests PRIVATE launcher)
  if(APPLE)
    target_link_libraries(tpw_window_state_tests PRIVATE "-framework AppKit" "-framework CoreFoundation")
  endif()
  add_test(NAME window_state COMMAND tpw_window_state_tests)
  add_test(NAME window_state_first COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_window_state.py)
  # The launcher's icon where the installer put it (launcher/installed_icon.h): which application in Applications is the
  # installer's for this launcher, the Start menu shortcut's icon file, and the icon written again only when it changed.
  add_executable(tpw_installed_icon_tests launcher/tests/installed_icon_tests.cpp launcher/installed_icon.cpp launcher/game_app.cpp)
  target_include_directories(tpw_installed_icon_tests PRIVATE launcher)
  target_link_libraries(tpw_installed_icon_tests PRIVATE tpw_assets)
  if(WIN32)
    target_link_libraries(tpw_installed_icon_tests PRIVATE shell32 ole32)   # TellExplorer
  endif()
  add_test(NAME installed_icon COMMAND tpw_installed_icon_tests)
  # The PlayStation rides an older converter wrote (launcher/ps1_refresh.h): converted again from the remembered disc at
  # the launcher's start, or the disc asked for again; the converter's stamp beside the rides.
  add_executable(tpw_ps1_refresh_tests launcher/tests/ps1_refresh_tests.cpp launcher/ps1_refresh.cpp)
  target_include_directories(tpw_ps1_refresh_tests PRIVATE launcher)
  target_link_libraries(tpw_ps1_refresh_tests PRIVATE tpw_platform tpw_assets)
  add_test(NAME ps1_refresh COMMAND tpw_ps1_refresh_tests)
  # The same for the Theme Park Inc worlds (launcher/tpi_refresh.h): from the remembered disc or installed folder.
  add_executable(tpw_tpi_refresh_tests launcher/tests/tpi_refresh_tests.cpp launcher/tpi_refresh.cpp launcher/ps1_refresh.cpp)
  target_include_directories(tpw_tpi_refresh_tests PRIVATE launcher)
  target_link_libraries(tpw_tpi_refresh_tests PRIVATE tpw_platform tpw_assets)
  add_test(NAME tpi_refresh COMMAND tpw_tpi_refresh_tests)
  # The built-in original .sam files (launcher/sam_originals.h) and the import's repair of a damaged .sam from them.
  add_executable(tpw_sam_originals_tests launcher/tests/sam_originals_tests.cpp launcher/sam_originals.cpp)
  target_include_directories(tpw_sam_originals_tests PRIVATE launcher)
  target_link_libraries(tpw_sam_originals_tests PRIVATE tpw_assets)
  add_test(NAME sam_originals COMMAND tpw_sam_originals_tests)
  add_executable(tpw_sam_import_tests launcher/tests/sam_import_tests.cpp launcher/sam_originals.cpp)
  target_include_directories(tpw_sam_import_tests PRIVATE launcher)
  target_link_libraries(tpw_sam_import_tests PRIVATE tpw_assets)
  add_test(NAME sam_import COMMAND tpw_sam_import_tests ${CMAKE_CURRENT_BINARY_DIR})
  # An older disc plus EA's 2.0 update (assets/update20.h), in every order, with a made-up disc and a made-up update.
  add_executable(tpw_update20_import_tests launcher/tests/update20_import_tests.cpp launcher/sam_originals.cpp)
  # rtp_writer.h, the writer of made-up patch files (assets/tests: in tpw-port, the tpw-decomp submodule's)
  target_include_directories(tpw_update20_import_tests PRIVATE launcher ${TPW_DECOMP_DIR}/assets/tests)
  target_link_libraries(tpw_update20_import_tests PRIVATE tpw_assets)
  add_test(NAME update20_import COMMAND tpw_update20_import_tests ${CMAKE_CURRENT_BINARY_DIR})
  # launcher/sam_originals_data.inc is devtools/gen_sam_defaults.py's own output (KNOWN_OUTPUT_SHA256); when the original
  # discs are at TPW_PC_ORIGINAL (default ~/tpw-local/pc-original) with the US Mac CD's zip at TPW_MAC_CD, it is written
  # again and must be the same bytes.
  if(NOT TPW_PC_ORIGINAL)
    set(TPW_PC_ORIGINAL "$ENV{HOME}/tpw-local/pc-original")
  endif()
  if(NOT TPW_MAC_CD)
    set(TPW_MAC_CD "${CMAKE_CURRENT_SOURCE_DIR}/../Theme_Park_World.toast_.zip")
  endif()
  add_test(NAME sam_originals_discs
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/gen_sam_defaults.py --check --if-present
                   --discs ${TPW_PC_ORIGINAL} --mac-disc ${TPW_MAC_CD})
  # devtools/import_eur.py's check of the European folder follows the manifest's required files; a made-up tree, no disc.
  add_test(NAME import_eur COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/import_eur_test.py)
  # Which icon.png the launcher shows: the run's data folder's, the per-user folder's, or the stand-in (launcher/app_icon.h).
  add_test(NAME launcher_icon COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/icon_choice_test.py $<TARGET_FILE:tpw_launcher>)
  # No function of the game or the launcher is looked up by its symbol at run time (a Linux launcher exports none of its
  # own, so the lookup finds nothing there and Save crashed; Discord, xoob, 2026-11-01): devtools/check_own_dlsym.py.
  add_test(NAME own_dlsym COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_own_dlsym.py)
  # A path's string() may throw on Windows under the UTF-8 process code page: tpw::PathText in its place (platform/path_text.h).
  add_test(NAME path_text COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_path_text.py)
  # What players send in public goes through the anonymizer (platform/log_scrub.h): no code prints a line, writes a file,
  # copies text or logs a password, an address or a player's names in another way than the ones the check lists.
  add_test(NAME log_privacy COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_log_privacy.py)
  add_test(NAME log_privacy_self COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_log_privacy.py --self-test)
  # No compile command of the build names a folder of this tree's headers with -isystem or -idirafter, which another copy
  # in CPATH or /usr/local/include would come before (tpw-port #142): devtools/check_bundled_headers.py reads the build's
  # compile_commands.json. Xcode and Visual Studio's own generators write none, so the check is not made there.
  if(CMAKE_GENERATOR MATCHES "Ninja|Makefiles")
    add_test(NAME bundled_header_folders
             COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_bundled_headers.py
                     --compile-commands ${CMAKE_BINARY_DIR}/compile_commands.json
                     --root ${CMAKE_CURRENT_SOURCE_DIR} --root ${CMAKE_BINARY_DIR})
  else()
    message(STATUS "tpw: ctest bundled_header_folders not made (${CMAKE_GENERATOR} writes no compile_commands.json)")
  endif()
else()
  message(STATUS "tpw: launcher not built (needs OpenGL and Python 3)")
endif()

if(NOT TARGET tpw_launcher)
  message(WARNING "tpw-port: the launcher needs SDL3, OpenGL and Python 3")
endif()

# The fixes, in every target of the port and of the submodule: a source under overrides/ is built in place of the
# submodule's file of the same path, and the submodule's include/ and platform/ folders are replaced by their copies with
# the overrides laid over them (TPW_OVERLAY_DIR, above).
file(GLOB_RECURSE TPW_OVERRIDE_SOURCES CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/overrides
     ${CMAKE_CURRENT_SOURCE_DIR}/overrides/*.cpp)
set(TPW_OVERRIDES_USED)
string(LENGTH "${TPW_DECOMP_DIR}/" prefix_length)
get_property(TPW_DECOMP_TARGETS DIRECTORY ${TPW_DECOMP_DIR} PROPERTY BUILDSYSTEM_TARGETS)
get_property(TPW_PORT_TARGETS DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY BUILDSYSTEM_TARGETS)
foreach(target ${TPW_DECOMP_TARGETS} ${TPW_PORT_TARGETS})
  get_target_property(type ${target} TYPE)
  if(type STREQUAL "UTILITY")
    continue()
  endif()
  get_target_property(sources ${target} SOURCES)
  if(sources)
    set(new_sources)
    foreach(source ${sources})
      if(NOT IS_ABSOLUTE "${source}" AND target IN_LIST TPW_DECOMP_TARGETS AND NOT source MATCHES "^\\$<")
        set(source ${TPW_DECOMP_DIR}/${source})
      endif()
      string(SUBSTRING "${source}" 0 ${prefix_length} prefix)
      if(prefix STREQUAL "${TPW_DECOMP_DIR}/")
        string(SUBSTRING "${source}" ${prefix_length} -1 rel)
        if(rel IN_LIST TPW_OVERRIDE_SOURCES)
          set(source ${CMAKE_CURRENT_SOURCE_DIR}/overrides/${rel})
          list(APPEND TPW_OVERRIDES_USED ${rel})
        endif()
      endif()
      list(APPEND new_sources ${source})
    endforeach()
    set_property(TARGET ${target} PROPERTY SOURCES ${new_sources})
  endif()
  set(props INTERFACE_INCLUDE_DIRECTORIES)
  if(NOT type STREQUAL "INTERFACE_LIBRARY")
    list(APPEND props INCLUDE_DIRECTORIES)
  endif()
  foreach(prop ${props})
    get_target_property(dirs ${target} ${prop})
    if(NOT dirs)
      continue()
    endif()
    set(new_dirs)
    foreach(dir ${dirs})
      if(dir STREQUAL "${TPW_DECOMP_DIR}/include")
        set(dir ${TPW_OVERLAY_DIR}/include)
      elseif(dir STREQUAL "${TPW_DECOMP_DIR}/platform")
        set(dir ${TPW_OVERLAY_DIR}/platform)
      endif()
      string(SUBSTRING "${dir}" 0 ${prefix_length} prefix)
      if(dir STREQUAL "${TPW_DECOMP_DIR}/assets" OR dir STREQUAL "${TPW_DECOMP_DIR}/assets/tests"
         OR dir STREQUAL "${TPW_DECOMP_DIR}/tests")
        # the launcher's asset library, and the tests' fixtures that a port-only test (tests/) finds in the submodule:
        # no header there has an override (check_overrides)
        list(APPEND new_dirs ${dir})
        continue()
      endif()
      if(dir STREQUAL "${TPW_DECOMP_DIR}" OR prefix STREQUAL "${TPW_DECOMP_DIR}/")
        message(FATAL_ERROR "tpw-port: ${target} reads headers from ${dir}, past the overrides")
      endif()
      list(APPEND new_dirs ${dir})
    endforeach()
    set_property(TARGET ${target} PROPERTY ${prop} ${new_dirs})
  endforeach()
endforeach()
foreach(rel ${TPW_OVERRIDE_SOURCES})
  if(NOT TPW_BUILD_ASSETS_TESTS AND rel MATCHES "^assets/tests/")
    continue()   # the assets' host tests are not built (TPW_BUILD_ASSETS_TESTS off), so their overrides replace nothing
  endif()
  if(NOT rel IN_LIST TPW_OVERRIDES_USED)
    message(FATAL_ERROR "overrides/${rel} has no file in tpw-decomp to replace")
  endif()
endforeach()
