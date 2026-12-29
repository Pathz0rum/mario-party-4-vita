# Mario Party 4 native port: host test build.  Target mp4_host32 = x86 32-bit (-m32), headless, null GX back end.
#   cmake -S port -B build/host32 -G Ninja && ninja -C build/host32 mp4_host32
#   MP5_DISC=/path/to/extracted-disc build/host32/mp4_host32 --frames 600
# Same with pictures: cmake -S port -B build/host32gl -G Ninja -DMP5_GX_BACKEND=gl
# (internal names keep the mp5_ / MP5_ prefix of the Mario Party 5 port this layer comes from; ids and paths: include/port/game_id.h)
cmake_minimum_required(VERSION 3.20)
# Shared compiler cache: every build dir (host32, p5b, e3gl, vita, ...) reuses the same compiles.
# Cache in $HOME/.ccache (MP5_NO_CCACHE=ON to turn off).
option(MP5_NO_CCACHE "do not use ccache" OFF)
find_program(MP5_CCACHE ccache)
if(MP5_CCACHE AND NOT MP5_NO_CCACHE)
  set(CMAKE_C_COMPILER_LAUNCHER ${MP5_CCACHE} CACHE STRING "" FORCE)
  set(CMAKE_CXX_COMPILER_LAUNCHER ${MP5_CCACHE} CACHE STRING "" FORCE)
endif()
project(mp5_port C CXX ASM)

set(MP5_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
get_filename_component(MP5_ROOT "${MP5_ROOT}" ABSOLUTE)
set(PORTD "${CMAKE_CURRENT_SOURCE_DIR}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# Host builds are for tests, and the machine that makes them is slow: -O1 -g1 takes about half the compiler time of -O2 -g (line numbers stay in crash
# reports, local variables do not).  -DMP5_HOST_OPT="-O0 -g" for a debugger, "-O2 -g1" for host speed measurements.  The Vita build does not use this.
set(MP5_HOST_OPT "-O1 -g1" CACHE STRING "host build: optimisation and debug flags of everything")
if(NOT MP5_VITA AND NOT CMAKE_CROSSCOMPILING)
  set(CMAKE_C_FLAGS_RELWITHDEBINFO "${MP5_HOST_OPT} -DNDEBUG")
  set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "${MP5_HOST_OPT} -DNDEBUG")
  separate_arguments(_mp5_hopt UNIX_COMMAND "${MP5_HOST_OPT}")
else()
  set(_mp5_hopt -g)
endif()

# ---- options --------------------------------------------------------------------------------------------------------
# SSE maths, not x87: floats are rounded to 32 bits at every step as on the console, whatever the optimisation level
set(MP5_HOST_FLAGS -m32 -fno-pie -msse2 -mfpmath=sse)                      # host test build is always x86 32-bit (32-bit pointers, little endian, as the Vita)
add_compile_options(${MP5_HOST_FLAGS})
add_link_options(${MP5_HOST_FLAGS})

# Modules (RELs) linked statically: the list port/generated/modules_ok.txt written by tools/sync_modules.sh (modules whose sources are
# complete). Every other overlay gets a generated stub. -DMP5_LINK_MODULES="a;b" overrides (then no file is used).
set(MP5_MODULES_FILE "")
set(MP5_LINK_MODULES "" CACHE STRING "REL modules linked into the executable (src/REL/<name>); empty = port/generated/modules_ok.txt")
if(NOT MP5_LINK_MODULES)
  if(EXISTS ${PORTD}/generated/modules_ok.txt)
    set(MP5_MODULES_FILE ${PORTD}/generated/modules_ok.txt)
  else()
    set(MP5_LINK_MODULES bootDll modeseldll instDll)
  endif()
endif()
# (no dtk-generated *.inc asset directory any more: the Nintendo data blobs are read from the player's disc at run time, port/runtime/nindata.c)
set(MP5_GX_BACKEND "null" CACHE STRING "vgx back end: null | gl")

# ---- flags common to everything compiled from game sources ------------------------------------------------------------
# -idirafter include: the decomp's include/ shadows libc (math.h, stdint.h ...); on the host the system headers win and
# port/include/port/pc_compat.h (force-included) neutralises the shadow copies that are reached by relative includes.
# include/version.h: 0 = USA revision 0, 1 = USA revision 1 (the primary target)
set(MP4_VERSION 1 CACHE STRING "game revision the code is built for (0 | 1)")
set(MP5_DEFS MUSY_TARGET=MUSY_TARGET_PC TARGET_PC=1 BYTESWAPPING=1 TARGET_HOST=1 VERSION=${MP4_VERSION} NON_MATCHING=1
    MUSY_VERSION_MAJOR=1 MUSY_VERSION_MINOR=5 MUSY_VERSION_PATCH=4)

# case-insensitive module directory names (the decomp writes REL/m507Dll/ and REL/m507dll/ for the same dir)
set(CASEFIX ${CMAKE_BINARY_DIR}/casefix)
file(MAKE_DIRECTORY ${CASEFIX}/REL)
file(GLOB _reldirs LIST_DIRECTORIES true RELATIVE ${MP5_ROOT}/src/REL ${MP5_ROOT}/src/REL/*)
foreach(d ${_reldirs})
  if(IS_DIRECTORY ${MP5_ROOT}/src/REL/${d})
    set(_names ${d})
    string(TOLOWER ${d} _l)
    list(APPEND _names ${_l})
    string(REGEX REPLACE "[dD][lL][lL]$" "Dll" _a ${d})
    string(REGEX REPLACE "[dD][lL][lL]$" "dll" _b ${d})
    string(REGEX REPLACE "[dD][lL][lL]$" "DLL" _c ${d})
    list(APPEND _names ${_a} ${_b} ${_c})
    list(REMOVE_DUPLICATES _names)
    foreach(n ${_names})
      if(NOT EXISTS ${CASEFIX}/REL/${n})
        file(CREATE_LINK ${MP5_ROOT}/src/REL/${d} ${CASEFIX}/REL/${n} SYMBOLIC)
      endif()
    endforeach()
  endif()
endforeach()

set(MP5_INCS ${PORTD}/include ${PORTD}/config ${PORTD}/vita/src/ui ${PORTD}/net/ui ${PORTD}/third_party ${MP5_ROOT}/src ${CASEFIX})
# -fno-aggressive-loop-optimizations: the game's loops read past the end of small arrays (MWCC allowed it); without the flag GCC takes such a read as proof that
# the loop ends earlier and drops branches (ToueiDispInit's i != 7 case: black orbs on the file select screen)
set(MP5_C_FLAGS -funsigned-char -fno-strict-aliasing -fwrapv -fno-aggressive-loop-optimizations -ffp-contract=off -fpermissive -w ${_mp5_hopt}
    -include ${PORTD}/include/port/pc_compat.h -idirafter ${MP5_ROOT}/include)
# C++ minigames were written for MWCC, which does not enforce access control (private/protected members used across classes)
list(APPEND MP5_C_FLAGS $<$<COMPILE_LANGUAGE:CXX>:-fno-access-control>)
# the game's TARGET_PC header declares the aurora 4-argument GXSetArray; the retail SDK's is 3 arguments: wrap it
list(APPEND MP5_DEFS GXSetArray=port_GXSetArray MTX_USE_C=1)

# -DMP5_SANITIZE=ON (host): AddressSanitizer + UBSan's bounds and null checks over everything compiled from game sources and the port runtime (not over
# the renderer).  The game's own heap gets red zones and poisoned free blocks (src/game/memory.c); one run reports every finding once and goes on:
#   ASAN_OPTIONS=halt_on_error=0:detect_leaks=0:detect_odr_violation=0:quarantine_size_mb=24:symbolize=0  UBSAN_OPTIONS=print_stacktrace=1:symbolize=0
# port/tools/san_report.py turns the logs into one list.
option(MP5_SANITIZE "host build with AddressSanitizer and UBSan bounds/null" OFF)
set(MP5_SAN_FLAGS "")
if(MP5_SANITIZE)
  set(MP5_SAN_FLAGS -O1 -g1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-omit-frame-pointer -fno-optimize-sibling-calls -fno-common -fno-stack-protector
      -fsanitize=address,bounds,null -fsanitize-recover=address,bounds,null "SHELL:--param asan-instrumentation-with-call-threshold=1000000" -DMP5_SANITIZE=1)
  add_link_options(-fsanitize=address,undefined)
endif()

# native audio (P3-B): msm + AxioDL musyx + mixer (target mp5_audio); its musyx headers must win over include/musyx
include(${PORTD}/cmake/audio.cmake)
set(MP5_INCS ${MP5_AUDIO_INCLUDE_DIRS} ${MP5_INCS})

# THP movie decoder (P5-C): target mp5_thp
include(${PORTD}/cmake/thp.cmake)
if(MP5_SANITIZE)
  target_compile_options(mp5_audio PRIVATE ${MP5_SAN_FLAGS})
  target_compile_options(mp5_musyx_pc PRIVATE ${MP5_SAN_FLAGS})
  target_compile_options(mp5_thp PRIVATE ${MP5_SAN_FLAGS})
endif()

function(mp5_game_target tgt)
  target_include_directories(${tgt} PRIVATE ${MP5_INCS})
  target_compile_definitions(${tgt} PRIVATE ${MP5_DEFS})
  target_compile_options(${tgt} PRIVATE ${MP5_C_FLAGS} ${MP5_SAN_FLAGS})
endfunction()

# ---- 1. DOL engine -----------------------------------------------------------------------------------------------------
file(GLOB MP5_GAME_SRCS CONFIGURE_DEPENDS ${MP5_ROOT}/src/game/*.c ${MP5_ROOT}/src/libhu/*.c)
file(GLOB_RECURSE MP5_GAME_SUB_SRCS CONFIGURE_DEPENDS ${MP5_ROOT}/src/game/board/*.c ${MP5_ROOT}/src/game/mg/*.c)
list(FILTER MP5_GAME_SUB_SRCS INCLUDE REGEX "/src/game/board/")   # mp5_board below
# jmp.c is the PPC setjmp/longjmp used by the original process switching: replaced by libco under TARGET_PC
# kerent.c is the DOL's export table for RELs (a list of names, no code): the modules are linked statically
list(FILTER MP5_GAME_SRCS EXCLUDE REGEX "/src/game/(jmp|kerent)\\.c$")
add_library(mp5_game STATIC ${MP5_GAME_SRCS})
mp5_game_target(mp5_game)
# K&R / implicit declaration fixes for the DOL (tools/port/kr_audit.py): real prototypes, TARGET_PC builds only
file(GLOB _kr_dol CONFIGURE_DEPENDS ${PORTD}/include/port/kr/dol.h)
if(_kr_dol)
  target_compile_options(mp5_game PRIVATE "-include;${PORTD}/include/port/kr/dol.h")   # one list item so the spaced path stays one argument
endif()
# the board code of the DOL: its own object files, linked into one object with its own data sections (cmake/modules.cmake, netplay resets them)
add_library(mp5_board OBJECT ${MP5_GAME_SUB_SRCS})
mp5_game_target(mp5_board)
if(_kr_dol)
  target_compile_options(mp5_board PRIVATE "-include;${PORTD}/include/port/kr/dol.h")
endif()
include(${PORTD}/config/config.cmake)   # V2b: prompts / settings page / control layouts
target_sources(mp5_game PRIVATE ${PORTD}/net/ui/hub_page.c)   # M1-3: Multiplayer hub page (mode select hint)
set_source_files_properties(${PORTD}/net/ui/hub_page.c PROPERTIES COMPILE_OPTIONS "-I${PORTD}/net/vendor")   # its include of mp5net_hub.h -> hdnet.h
target_sources(mp5_game PRIVATE ${PORTD}/net/ui/report_page.c)   # P6: "Send a problem report" page (About tab of Settings); the queue is vita/src/vita_report.c
target_sources(mp5_game PRIVATE ${PORTD}/net/ui/lobby_page.c)   # M2-2: lobby page (a static library: only linked into the exe when the game hook calls mp5_lobby_run)
set_source_files_properties(${PORTD}/net/ui/lobby_page.c PROPERTIES COMPILE_OPTIONS "-I${PORTD}/net/vendor")   # its include of mp5net_hub.h -> hdnet.h
target_sources(mp5_game PRIVATE ${PORTD}/net/ui/online_page.c)   # M3-4: the Online pages (live with MP5HUB_ONLINE: Vita MP5_VITA_ONLINE in cmake/vita.cmake, host MP5_HOST_ONLINE below; else one "not available" screen)
set_source_files_properties(${PORTD}/net/ui/online_page.c PROPERTIES COMPILE_OPTIONS "-I${PORTD}/net/vendor")
# hub_page.c reaches mp5_online_page_run through a weak reference, which does not pull a member out of the static library: force it in
target_link_options(mp5_game INTERFACE "-Wl,-u,mp5_online_page_run")
target_sources(mp5_game PRIVATE ${PORTD}/net/ui/stall_overlay.c)   # M2-3: stall banner + Leave (pixels only; engine glue behind MP5_STALL_NET)
target_sources(mp5_game PRIVATE ${PORTD}/net/ui/ping_hud.c)   # P12b: Settings > Vita > Ping Display (drawn by window.c's overlay)
set_source_files_properties(${PORTD}/net/ui/ping_hud.c PROPERTIES COMPILE_DEFINITIONS MP5_PING_NET COMPILE_OPTIONS "-I${PORTD}/net;-I${PORTD}/net/vendor")
# the game side of the netplay reads and writes the game's own state: OFF = no-op stand-ins (net/mp5net_off.c): an offline-only build
#   mp5net_game.c  PADRead sync, begin / end at omDLLStart, CPU takeover, session card, stall banner glue, host test entry MP5_NET_ROLE
#   mp5net_det.c   session clock + seeds (MP5_NET_DET)      mp5net_digest.c  state digest + logs (MP5_NET_DIGEST_LOG, MP5_TEST_DESYNC_AT)
#   mp5net_save.c  end-of-party save merge
option(MP5_NET_GAME "compile the game side of the netplay" ON)
if(MP5_NET_GAME)
  target_sources(mp5_game PRIVATE ${PORTD}/net/mp5net_det.c ${PORTD}/net/mp5net_digest.c ${PORTD}/net/mp5net_game.c ${PORTD}/net/mp5net_save.c)
  if(NOT MP5_VITA)
    target_sources(mp5_game PRIVATE ${PORTD}/net/mp5net_wide.c)   # raw state logs for two-console tests (MP5_NET_WIDE_LOG)
  endif()
else()
  target_sources(mp5_game PRIVATE ${PORTD}/net/mp5net_off.c)
endif()
set_source_files_properties(${PORTD}/net/mp5net_game.c ${PORTD}/net/mp5net_off.c PROPERTIES INCLUDE_DIRECTORIES "${PORTD}/net;${PORTD}/net/vendor")
# the lockstep engine + LAN hub with the plain UDP link (C++17, own flags: the game's forced includes must not reach it); VLink / online transports: Vita build
add_library(mp5_net STATIC ${PORTD}/net/mp5net_core.cpp ${PORTD}/net/mp5net_hub.cpp ${PORTD}/net/vendor/hdnet_tx_udp.cpp ${PORTD}/net/vendor/hdnet_auth.cpp
            ${PORTD}/net/vendor/vlink/online/np_crypto.cpp ${PORTD}/net/vendor/vlink/online/third_party/monocypher/monocypher.c)
set_target_properties(mp5_net PROPERTIES CXX_STANDARD 17)
target_include_directories(mp5_net PRIVATE ${PORTD}/net ${PORTD}/net/vendor ${PORTD}/net/vendor/vlink ${PORTD}/net/vendor/vlink/online)
if(MP5_VITA)
  set(_mp5_opt -O3)
else()
  set(_mp5_opt ${_mp5_hopt})
endif()
target_compile_options(mp5_net PRIVATE ${_mp5_opt} -w)
target_link_libraries(mp5_game PUBLIC mp5_net)
# M3-4: online play on the host build (the service client, the hub's online part, the vendored VLink / online transport: STUN, punch, TURN; the desktop UDP backend and the
# plain-HTTP client for the local fake of the service, the test keyboard).  The Vita build gets the same code from cmake/vita.cmake (mp5_vita_net_wire).
option(MP5_HOST_ONLINE "host build: compile the online play code (mp5svc, MP5HUB_ONLINE) and turn the Online pages on" ON)
if(MP5_HOST_ONLINE AND NOT MP5_VITA)
  set(_nv ${PORTD}/net/vendor)
  set(_nvl ${_nv}/vlink)
  set(_nvo ${_nvl}/online)
  target_sources(mp5_net PRIVATE ${PORTD}/net/mp5svc.cpp ${_nv}/hdnet_tx_vlink.cpp ${_nv}/hdnet_port_log.cpp
    ${_nvl}/vlink.cpp ${_nvl}/vlink_udp.cpp ${_nvl}/vlink_online.cpp ${_nvl}/np_glue.cpp ${_nvl}/np_https.cpp ${_nvl}/np_https_sys.cpp ${_nvl}/np_keyboard_host.cpp
    ${_nvo}/np_net.cpp ${_nvo}/np_hash.cpp ${_nvo}/np_turn.cpp ${_nvo}/np_stun.cpp ${_nvo}/np_peer.cpp ${_nvo}/np_online.cpp ${_nvo}/np_fault.cpp ${_nvo}/np_signal_fake.cpp
    ${_nvo}/np_signal_http.cpp ${_nvo}/np_http.cpp ${_nvo}/np_http_plain.cpp ${_nvo}/np_udp_posix.cpp ${_nvo}/np_upnp.cpp ${_nvo}/np_natpmp.cpp)
  target_compile_definitions(mp5_net PRIVATE MP5HUB_VLINK=1 MP5HUB_ONLINE=1)
  target_link_libraries(mp5_net PUBLIC pthread)
  set_source_files_properties(${PORTD}/net/ui/online_page.c PROPERTIES COMPILE_DEFINITIONS MP5HUB_ONLINE=1)
  # Online Settings (name, input delay, Relay Only, account), as in the Vita build; the pages reach it through weak references, which fetch nothing from a library
  target_sources(mp5_game PRIVATE ${PORTD}/net/mp5net_settings.c)
  set_source_files_properties(${PORTD}/net/mp5net_settings.c PROPERTIES COMPILE_DEFINITIONS MP5_NETSET_SVC=1)
  target_link_options(mp5_game INTERFACE "-Wl,-u,mp5net_settings_apply")
endif()


# libco (ISC): stack switching for HuPrc processes
add_library(mp5_libco STATIC ${PORTD}/third_party/libco/libco.c)
target_compile_options(mp5_libco PRIVATE -w ${_mp5_opt} ${MP5_SAN_FLAGS})

# ---- 2. GX: retail SDK + vgx --------------------------------------------------------------------------------------------
add_subdirectory(${PORTD}/gx gx)

# ---- 3. portable Dolphin SDK pieces (Melee HD's decompiled SDK) ---------------------------------------------------------
set(MTXD ${PORTD}/sdk/dolphin/src/dolphin/mtx)
set(MTX_GEN "")
foreach(f mtx mtx44 mtxstack mtxvec vec)
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/mtx_gen/${f}.c
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/mtx_gen
    COMMAND python3 ${PORTD}/tools/strip_asm.py ${MTXD}/${f}.c ${CMAKE_BINARY_DIR}/mtx_gen/${f}.c
    DEPENDS ${MTXD}/${f}.c ${PORTD}/tools/strip_asm.py)
  list(APPEND MTX_GEN ${CMAKE_BINARY_DIR}/mtx_gen/${f}.c)
endforeach()
add_library(mp5_sdk STATIC ${MTX_GEN})
target_include_directories(mp5_sdk SYSTEM PRIVATE ${PORTD}/gx/vgx/include)
target_include_directories(mp5_sdk PRIVATE ${PORTD}/gx/sdk-gx/include ${PORTD}/sdk/dolphin/include ${MTXD})
target_compile_options(mp5_sdk PRIVATE -w ${_mp5_opt} -fno-strict-aliasing -fms-extensions "-include;${PORTD}/gx/sdk-gx/port/gx_prelude.h")
if(MP5_VITA)
  target_compile_definitions(mp5_sdk PRIVATE NDEBUG)
endif()

# ---- 4. port runtime ---------------------------------------------------------------------------------------------------
file(GLOB MP5_RT_C CONFIGURE_DEPENDS ${PORTD}/runtime/*.c ${PORTD}/runtime/*.cpp ${PORTD}/config/*.c)
add_library(mp5_runtime STATIC ${MP5_RT_C})
mp5_game_target(mp5_runtime)
target_include_directories(mp5_runtime PRIVATE ${PORTD}/runtime ${PORTD}/gx/sdk-gx/include)
option(MP5_HOST_SETTINGS_PAGE "host exe: link the real in-game Settings page (port/vita/src/ui/settings_page.c) instead of the no-op stubs in runtime/misc_stub.c" OFF)
if(MP5_HOST_SETTINGS_PAGE)
  set_source_files_properties(${PORTD}/runtime/misc_stub.c PROPERTIES COMPILE_DEFINITIONS MP5_HOST_REAL_SETTINGS=1)
endif()
set_source_files_properties(${PORTD}/runtime/minicoro.c PROPERTIES COMPILE_OPTIONS "${_mp5_opt}")

# ---- 5. modules --------------------------------------------------------------------------------------------------------
include(${PORTD}/cmake/modules.cmake)

# (port/cmake/vita.cmake is the Vita driver's (port/vita/build-vita.sh), not included here.)

# ---- 6. executable -----------------------------------------------------------------------------------------------------
add_executable(mp4_host32 ${PORTD}/host/host_main.c ${PORTD}/host/gfx/shots.c ${MP5_MODULE_TABLE_C} ${MP5_MODULE_OBJS})
mp5_game_target(mp4_host32)
target_include_directories(mp4_host32 PRIVATE ${PORTD}/runtime)
if(MP5_SANITIZE)
  add_library(mp5_sanhook OBJECT ${PORTD}/host/san_hook.c)
  target_compile_options(mp5_sanhook PRIVATE -O1 -g1 -fno-omit-frame-pointer)
  target_sources(mp4_host32 PRIVATE $<TARGET_OBJECTS:mp5_sanhook>)
endif()
option(MP5_ALLOW_UNDEFINED "link even with unresolved symbols (calls into them crash with a backtrace)" OFF)
if(MP5_ALLOW_UNDEFINED)
  target_link_options(mp4_host32 PRIVATE -Wl,--unresolved-symbols=ignore-all)
endif()
# the runtime's OSPanic (abort with message) must win over src/game/fault.c's console-style OSPanic: runtime comes first in the group
target_link_options(mp4_host32 PRIVATE -Wl,--allow-multiple-definition -no-pie -Wl,-Map=${CMAKE_BINARY_DIR}/mp4_host32.map)
# the functions timed for the "[hitch]" lines (runtime/hitch.c)
target_link_options(mp4_host32 PRIVATE -Wl,--wrap=HuDecodeData -Wl,--wrap=Hu3DModelCreate -Wl,--wrap=HuSprAnimRead -Wl,--wrap=msmSysLoadGroup)
if(MP5_HOST_ONLINE)
  target_link_options(mp4_host32 PRIVATE -Wl,-u,NpKeyboardOpen)
endif()
target_link_libraries(mp4_host32 PRIVATE
  -Wl,--start-group mp5_runtime mp5_game mp5_audio mp5_thp mp5_sdk mp5_libco mp5_gxglue mp5_gxvert mp5_gxsdk mp5_vgxcore -Wl,--end-group
  m pthread dl stdc++)
# the network code must be whole in the linked program (tools/check_weak.py says why)
if(MP5_HOST_ONLINE)
  add_custom_command(TARGET mp4_host32 POST_BUILD VERBATIM
    COMMAND python3 -I ${PORTD}/tools/check_weak.py host ${CMAKE_NM} $<TARGET_FILE:mp4_host32> $<TARGET_FILE:mp5_net> $<TARGET_FILE:mp5_game> $<TARGET_FILE:mp5_runtime>)
endif()
if(MP5_GX_BACKEND STREQUAL "gl")
  # 32-bit EGL / GLES libraries when the machine has them; else port/host/glproxy: a 64-bit process next to the exe makes the GL calls
  find_library(MP5_EGL32 EGL PATHS /usr/lib/i386-linux-gnu /usr/lib32 NO_DEFAULT_PATH)
  find_library(MP5_GLES32 GLESv2 PATHS /usr/lib/i386-linux-gnu /usr/lib32 NO_DEFAULT_PATH)
  if(MP5_EGL32 AND MP5_GLES32)
    target_link_libraries(mp4_host32 PRIVATE ${MP5_EGL32} ${MP5_GLES32})
  else()
    set(_glp ${PORTD}/host/glproxy)
    set(_glpo ${CMAKE_BINARY_DIR}/glproxy)
    file(MAKE_DIRECTORY ${_glpo})
    add_custom_command(OUTPUT ${_glpo}/gen_client.inc ${_glpo}/gen_server.inc
      COMMAND python3 ${_glp}/gen.py /usr/include/GLES3/gl3.h ${_glpo} DEPENDS ${_glp}/gen.py VERBATIM)
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/glproxy_server
      COMMAND cc -m64 -O2 -w -I${_glp} -I${_glpo} ${_glp}/server.c -o ${CMAKE_BINARY_DIR}/glproxy_server -lEGL -lGLESv2
      DEPENDS ${_glp}/server.c ${_glp}/common.h ${_glp}/proto.h ${_glpo}/gen_server.inc VERBATIM)
    add_custom_target(mp5_glproxy_server DEPENDS ${CMAKE_BINARY_DIR}/glproxy_server)
    add_library(mp5_glproxy STATIC ${_glp}/client.c ${_glpo}/gen_client.inc)
    target_include_directories(mp5_glproxy PRIVATE ${_glp} ${_glpo})
    target_compile_options(mp5_glproxy PRIVATE -w -O2)
    add_dependencies(mp4_host32 mp5_glproxy_server)
    target_link_libraries(mp4_host32 PRIVATE mp5_glproxy pthread)
    message(STATUS "GL: no 32-bit EGL / GLESv2 here, using the 64-bit GL process (port/host/glproxy)")
  endif()
endif()
