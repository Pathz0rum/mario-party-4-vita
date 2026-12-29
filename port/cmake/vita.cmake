# MP5 native port: PS Vita target (P3-C).  Everything Vita-specific lives here and in port/vita/.
#
# Integration contract for port/CMakeLists.txt (when the toolchain is vitasdk, i.e. `if(CMAKE_C_COMPILER MATCHES "arm-vita-eabi")`):
#   1. include(cmake/vita.cmake) BEFORE any target is created (and instead of the -m32 host flags): it sets MP5_VITA, the ARM flags, the TARGET_VITA define,
#      forces the gl vgx back end and defines mp5_vita_finish().
#   2. after every library target exists (mp5_game mp5_musyx|mp5_audio mp5_runtime mp5_sdk mp5_libco mp5_gxglue mp5_gxvert mp5_gxsdk mp5_vgxcore and the modules),
#      call mp5_vita_finish(): it builds the mp5_vita executable (eboot.bin) and the VPK, in place of the host executable.
#   3. REL modules: modules.cmake must partially link with the Vita binutils: use ${MP5_LD} = arm-vita-eabi-ld with `-m armelf` (not elf_i386) and
#      arm-vita-eabi-objcopy (variables MP5_VITA_LD / MP5_VITA_OBJCOPY below).
# port/vita/CMakeLists.txt is a driver that applies this contract to the current port/CMakeLists.txt on the fly (port/vita/build-vita.sh).
set(MP5_VITA ON)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)   # vita_create_self / vita_create_vpk
if(NOT DEFINED PORTD)
  get_filename_component(PORTD "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()
if(NOT DEFINED MP5_ROOT)
  get_filename_component(MP5_ROOT "${PORTD}/.." ABSOLUTE)
endif()
set(VITASDK_DIR "$ENV{VITASDK}")
if(NOT VITASDK_DIR)
  set(VITASDK_DIR /usr/local/vitasdk)
endif()
set(MP5_VITA_LD ${VITASDK_DIR}/bin/arm-vita-eabi-ld)
set(MP5_VITA_OBJCOPY ${VITASDK_DIR}/bin/arm-vita-eabi-objcopy)
set(MP5_VITA_LD_EMULATION armelf)

# ---- flags for every target (the decomp's data wants 32-bit enums: arm-none-eabi defaults to short enums) ----------------------------------------------
add_compile_options(-mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -fno-short-enums)
# Melee takeaways #2/#3/#17/#18 (every target, the renderer included): no type-based aliasing or signed-overflow assumptions (Hudson + vgx code
# type-puns like MWCC allowed), zeroed uninitialised locals (deterministic instead of stack garbage: lockstep), keep null checks (GameCube address 0
# was readable), and float flags that never change a result (-ffp-contract stays off in the game flags; never -ffast-math). Host builds: same flags
# to be added to port/CMakeLists.txt + port/gx/CMakeLists.txt once the host agents are idle (a full host rebuild).
add_compile_options(-O3 -fno-strict-aliasing -fwrapv -ftrivial-auto-var-init=zero -fno-delete-null-pointer-checks -fno-math-errno -fno-trapping-math -fno-unwind-tables -fno-asynchronous-unwind-tables -munaligned-access -ffunction-sections -fdata-sections -fomit-frame-pointer $<$<COMPILE_LANGUAGE:C,CXX>:-fno-semantic-interposition>)
add_compile_definitions(PATH_MAX=512 CLOCK_THREAD_CPUTIME_ID=CLOCK_MONOTONIC TARGET_VITA=1 __VGX_VITA__=1 GXV_ABSIDX_DEFAULT=0)

# Melee HD builds this renderer without its per-draw diagnostics and without the other games' subsystems (770-920 KB less code there). Both are
# opt-in here: they pass a syntax check and part of a compile, but were never linked or run for MP5. GEN and USE builds must use the same values.
option(MP5_VGX_SLIM "compile out vgx subsystems MP5 does not use (VGX_SLIM_MELEE)" OFF)
option(MP5_VGX_DIAG "compile vgx's per-draw diagnostics (PORT_RUNTIME_DIAGNOSTICS)" ON)
if(MP5_VGX_SLIM)
  add_compile_definitions(VGX_SLIM_MELEE=1)
endif()
if(NOT MP5_VGX_DIAG)
  add_compile_definitions(PORT_RUNTIME_DIAGNOSTICS=0)
endif()

# ---- GCC 15 PGO (OFF | GEN | USE) --------------------------------------------------------------------------------------------------------------------------
set(MP5_PGO "OFF" CACHE STRING "GCC PGO mode: OFF, GEN, or USE")
set(MP5_PGO_DIR "" CACHE PATH "Directory containing unpacked .gcda files for MP5_PGO=USE")
string(TOUPPER "${MP5_PGO}" _mp5_pgo)
if(NOT _mp5_pgo MATCHES "^(OFF|GEN|USE)$")
  message(FATAL_ERROR "Invalid MP5_PGO='${MP5_PGO}' (expected OFF, GEN, or USE)")
endif()
if(_mp5_pgo STREQUAL "GEN")
  # single, not atomic: 64-bit atomic counters (ldrexd / strexd) brought the game down to 3 pictures a second; the few counts lost between threads are
  # put right by -fprofile-correction
  add_compile_options(
    $<$<COMPILE_LANGUAGE:C,CXX>:-fprofile-arcs>
    $<$<COMPILE_LANGUAGE:C,CXX>:-fprofile-info-section>
    $<$<COMPILE_LANGUAGE:C,CXX>:-fprofile-update=single>
  )
elseif(_mp5_pgo STREQUAL "USE")
  if(NOT MP5_PGO_DIR OR NOT IS_DIRECTORY "${MP5_PGO_DIR}")
    message(FATAL_ERROR "MP5_PGO=USE requires MP5_PGO_DIR pointing to an existing directory of unpacked .gcda files (got '${MP5_PGO_DIR}')")
  endif()
  # GCC finds a .gcda by the object's absolute path: a profile from another build folder matches nothing and the build silently has no PGO.
  # Rename a copy of it for this folder (tools/pgo/remap_gcda.py). MP5_PGO_REMAP=OFF uses MP5_PGO_DIR as it is.
  set(_mp5_pgo_use "${MP5_PGO_DIR}")
  option(MP5_PGO_REMAP "rename the .gcda files of MP5_PGO_DIR to this build folder's names" ON)
  if(MP5_PGO_REMAP)
    execute_process(COMMAND python3 -I ${PORTD}/vita/tools/pgo/remap_gcda.py "${MP5_PGO_DIR}" "${CMAKE_BINARY_DIR}" "${MP5_ROOT}"
      OUTPUT_VARIABLE _mp5_remap OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _mp5_remap_rc)
    if(NOT _mp5_remap_rc EQUAL 0)
      message(FATAL_ERROR "MP5_PGO=USE: could not remap the profile in '${MP5_PGO_DIR}'")
    endif()
    list(GET _mp5_remap 0 _mp5_pgo_use)
    list(GET _mp5_remap 1 _mp5_pgo_count)
    message(STATUS "MP5 PGO: ${_mp5_pgo_count} profile files renamed into ${_mp5_pgo_use}")
  endif()
  # Ninja does not see that a profile changed (Melee HD built a release with half old objects): the profile's own hash is in every compile line.
  file(GLOB_RECURSE _mp5_pgo_files "${_mp5_pgo_use}/*.gcda")
  list(SORT _mp5_pgo_files)
  set(_mp5_pgo_sums "")
  foreach(_f IN LISTS _mp5_pgo_files)
    file(MD5 "${_f}" _m)
    string(APPEND _mp5_pgo_sums "${_f}${_m}")
  endforeach()
  string(MD5 _mp5_pgo_stamp "${_mp5_pgo_sums}")
  add_compile_definitions(MP5_PGO_STAMP=0x${_mp5_pgo_stamp})
  set(_mp5_pgo_use_dir "${_mp5_pgo_use}")   # mp5_vita_finish() checks that the objects really find these names
  add_compile_options(
    $<$<COMPILE_LANGUAGE:C,CXX>:-fprofile-use=${_mp5_pgo_use}>
    $<$<COMPILE_LANGUAGE:C,CXX>:-fprofile-partial-training>
    $<$<COMPILE_LANGUAGE:C,CXX>:-fprofile-correction>
    $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-coverage-mismatch>
    $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-missing-profile>
  )
endif()
# ---- code generation switches (22 Dec, agent codegen): every one OFF / empty by default, each can be changed alone; none changes what is drawn except where noted ----
# Extra compiler flags, put after all others of the target ("-O2" or "-O2;-fno-tree-vectorize"):
set(MP5_OPT_RENDER "" CACHE STRING "extra flags for the renderer (vgx, GX glue, GX SDK, GXM back end), e.g. -O2")
set(MP5_OPT_VGX "" CACHE STRING "extra flags for vgx (front end + finisher) only")
set(MP5_OPT_GXM "" CACHE STRING "extra flags for the GXM back end only")
set(MP5_OPT_GAME "" CACHE STRING "extra flags for the engine, the modules, the runtime and the SDK, e.g. -O2")
set(MP5_OPT_AUDIO "" CACHE STRING "extra flags for the audio code")
# -fprofile-use also turns -funroll-loops and -ftracer on for EVERY function, those the profile does not know included: with a stale profile that is only
# more code in a 32 KB instruction cache.
option(MP5_PGO_LEAN "MP5_PGO=USE without loop unrolling and tail duplication" OFF)
set(MP5_PGO_SKIP "" CACHE STRING "MP5_PGO=USE: regex of source paths compiled without the profile (as in MP5_PGO=OFF), e.g. /gxm/|/vgx_draw\\.cpp")
option(MP5_RENDER_LTO "link-time optimisation of the renderer (vgx + glue + GX SDK + GXM back end as one unit)" OFF)
option(MP5_RENDER_FASTMATH "let the renderer's float loops use NEON and reorder sums (last bits of vertex values can change; NaN and infinity tests stay)" OFF)
option(MP5_HOTORDER "put the functions listed in port/vita/hot_order.txt next to each other in the binary" OFF)
if(MP5_PGO_LEAN AND _mp5_pgo STREQUAL "USE")
  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-fno-unroll-loops> $<$<COMPILE_LANGUAGE:C,CXX>:-fno-tracer>)
endif()
if(MP5_RENDER_LTO)
  set(CMAKE_AR ${VITASDK_DIR}/bin/arm-vita-eabi-gcc-ar CACHE FILEPATH "" FORCE)          # archives with an index of the LTO objects
  set(CMAKE_RANLIB ${VITASDK_DIR}/bin/arm-vita-eabi-gcc-ranlib CACHE FILEPATH "" FORCE)
endif()
# no mmap on the Vita: runtime/os_host.c's one anonymous MEM1 mapping is served from the newlib heap by this shim header
include_directories(BEFORE ${PORTD}/vita/compat)
# Renderer: gxm = direct sceGxm back end (port/gxm, the default); vitagl = vgx_backend_gl on Galaxy's vitaGL (fallback build). Chosen at build time:
# the two back ends define the same vgx::backend symbols, so a runtime fallback inside one binary is not possible.
set(MP5_VITA_BACKEND "gxm" CACHE STRING "Vita renderer: gxm | vitagl")
set(MP5_GX_BACKEND "${MP5_VITA_BACKEND}" CACHE STRING "vgx back end: null | gl | gxm | vitagl" FORCE)

# ---- vitaGL (Galaxy's patched tree, third_party/vitagl; build with port/third_party/vitagl/build-vitagl-mp5.sh) -----------------------------------------
set(MP5_VITAGL_DIR ${PORTD}/third_party/vitagl/out CACHE PATH "directory with lib/libvitaGL.a and include/ (build-vitagl-mp5.sh)")
# the vdpm headers/libs (vitashark, mathneon, shacccg_ext, taihen, kubridge) are kept beside libvitaGL.a (no install into the SDK needed).  The committed
# copies in third_party/vitagl/libs/ come second: the source package leaves out/ away, and the default gxm build needs only these, not libvitaGL.a.
include_directories(AFTER SYSTEM ${MP5_VITAGL_DIR}/include ${PORTD}/third_party/vitagl/libs/include)
link_directories(${MP5_VITAGL_DIR}/lib ${PORTD}/third_party/vitagl/libs/lib)

# ---- the Vita platform layer sources ------------------------------------------------------------------------------------------------------------------------
set(MP5_VITA_SRC ${PORTD}/vita/src)
set(MP5_VITA_C_SRCS ${MP5_VITA_SRC}/vita_main.c ${MP5_VITA_SRC}/seg0_pad.c ${MP5_VITA_SRC}/fast_tls.c ${MP5_VITA_SRC}/vita_log.c ${MP5_VITA_SRC}/vita_config.c ${MP5_VITA_SRC}/vita_clocks.c
    ${MP5_VITA_SRC}/vita_pace.c ${MP5_VITA_SRC}/vita_pad_hw.c ${MP5_VITA_SRC}/pad_map.c ${MP5_VITA_SRC}/pad_map_core.c ${MP5_VITA_SRC}/pad_plan_core.c ${MP5_VITA_SRC}/pad_seats.c ${MP5_VITA_SRC}/vita_audio_sink.c
    ${MP5_VITA_SRC}/vita_bigmem.c ${MP5_VITA_SRC}/vita_psvshell.c ${MP5_VITA_SRC}/vita_power.c ${MP5_VITA_SRC}/launch_guard.c ${MP5_VITA_SRC}/vita_shots.c ${MP5_VITA_SRC}/vita_watchdog.c ${MP5_VITA_SRC}/vita_lang.c ${MP5_VITA_SRC}/vita_report.c ${MP5_VITA_SRC}/vita_disc_find.c ${MP5_VITA_SRC}/vita_disc_convert.c ${MP5_VITA_SRC}/vita_disc_prep.c
    ${MP5_VITA_SRC}/ui/boot.c ${MP5_VITA_SRC}/ui/boot_ctl.c ${MP5_VITA_SRC}/ui/boot_vita.c ${MP5_VITA_SRC}/ui/firstrun.c ${MP5_VITA_SRC}/ui/settings_screen.c ${MP5_VITA_SRC}/ui/settings_screen_vita.c)
set(MP5_VITA_CXX_SRCS ${MP5_VITA_SRC}/ui/boot_titleart.cpp ${MP5_VITA_SRC}/vita_cores.cpp ${MP5_VITA_SRC}/vgx_host_vita_mp5.cpp ${MP5_VITA_SRC}/vita_stdio_guard.cpp ${MP5_VITA_SRC}/vita_sampler.cpp ${MP5_VITA_SRC}/vita_premain.cpp ${MP5_VITA_SRC}/env_wrap.cpp ${MP5_VITA_SRC}/vita_rend_arena.cpp ${MP5_VITA_SRC}/vita_oom.cpp ${MP5_VITA_SRC}/smallcopy_wrap.cpp ${MP5_VITA_SRC}/smallcopy_aeabi.S)
set_source_files_properties(${MP5_VITA_SRC}/vita_rend_arena.cpp PROPERTIES COMPILE_OPTIONS "-O3;-fno-short-enums;-fno-exceptions;-fno-rtti")
set_source_files_properties(${MP5_VITA_SRC}/smallcopy_wrap.cpp PROPERTIES COMPILE_OPTIONS "-O3;-fno-strict-aliasing;-fno-short-enums;-fno-exceptions;-fno-rtti;-fno-builtin;-fno-tree-loop-distribute-patterns;-ftrivial-auto-var-init=uninitialized")
set_source_files_properties(${MP5_VITA_SRC}/smallcopy_aeabi.S PROPERTIES COMPILE_OPTIONS "-mthumb;-mcpu=cortex-a9")
if(_mp5_pgo STREQUAL "GEN")
  list(APPEND MP5_VITA_C_SRCS ${MP5_VITA_SRC}/pgo/gcov_vita.c)
  set_property(SOURCE
    ${MP5_VITA_SRC}/pgo/gcov_vita.c
    ${MP5_VITA_SRC}/vita_premain.cpp
    ${MP5_VITA_SRC}/fast_tls.c
    ${MP5_VITA_SRC}/vita_rend_arena.cpp
    ${MP5_VITA_SRC}/vita_stdio_guard.cpp
    ${MP5_VITA_SRC}/smallcopy_wrap.cpp
    ${PORTD}/third_party/libco/libco.c
    ${PORTD}/third_party/libco/arm.c
    APPEND PROPERTY COMPILE_OPTIONS "-fno-profile-arcs")
  set_property(SOURCE ${MP5_VITA_SRC}/pgo/gcov_vita.c ${MP5_VITA_SRC}/vita_main.c APPEND PROPERTY COMPILE_DEFINITIONS "MP5_PGO_GEN=1")
endif()
include(${CMAKE_CURRENT_LIST_DIR}/game_id.cmake)
set(MP5_VITA_TITLE_ID "${GAME_TITLE_ID}")   # port/include/port/game_id.h
set(MP5_VITA_VERSION "01.00" CACHE STRING "version shown in the bubble")
option(MP5_PLAYER "player release build: -DMELEE_VITA_RELEASE (capped log, config.txt allowlist); check with vita/tools/release/check_release_elf.py" OFF)
if(MP5_PLAYER AND _mp5_pgo STREQUAL "GEN")
  message(FATAL_ERROR "MP5_PLAYER=ON cannot be combined with MP5_PGO=GEN")
endif()
if(MP5_PLAYER)
  add_compile_definitions(MELEE_VITA_RELEASE=1 NDEBUG)
  # no build-machine paths in the binary (__FILE__ in asserts and the debug-info names): check_release_elf.py forbids "/home/" and "/Users/"
  get_filename_component(MP5_ROOT_REAL "${MP5_ROOT}" REALPATH)
  get_filename_component(VITASDK_REAL "${VITASDK_DIR}" REALPATH)
  get_filename_component(MP5_BINARY_REAL "${CMAKE_BINARY_DIR}" REALPATH)
  add_compile_options(
    -g0
    "-ffile-prefix-map=${MP5_ROOT}=/mp4"
    "-ffile-prefix-map=${MP5_ROOT_REAL}=/mp4"
    "-ffile-prefix-map=${VITASDK_DIR}=/vitasdk"
    "-ffile-prefix-map=${VITASDK_REAL}=/vitasdk"
    "-ffile-prefix-map=${CMAKE_BINARY_DIR}=build"
    "-ffile-prefix-map=${MP5_BINARY_REAL}=build"
  )
endif()

# ---- multiplayer (M2-5) ----------------------------------------------------------------------------------------------------------------------------------
# The shared net code (port/net: engine, hub, lobby / hub pages, game hooks, stall banner) is already part of mp5_game / mp5_net through port/CMakeLists.txt with the plain
# UDP link.  On the Vita mp5_vita_finish() adds what only the Vita has: the VLink transports (Same Wi-Fi, Nearby = ad hoc radio, online relay / TURN), the hub's
# -DMP5HUB_VLINK, Online Settings (mp5net_settings.c) and vita/src/vita_net.c (identity, stall banner).  mbedtls (HTTPS to the service) is optional: without a prefix
# the HTTPS client fails closed and Online stays "Coming soon" (it is anyway until the service is deployed).
set(MP5_VITA_MBEDTLS_DIR "" CACHE PATH "prefix with include/ and lib/libmbedtls.a libmbedx509.a libmbedcrypto.a built for the Vita (tools/mp/build-mbedtls.py --target vita); empty = no TLS")
option(MP5_VITA_ONLINE "compile the online code paths (mp5svc, MP5HUB_ONLINE); the Online row stays disabled in the UI until the service is deployed" ON)
set(MP5_NET_DIR ${PORTD}/net)
set(MP5_NETV ${MP5_NET_DIR}/vendor)
set(MP5_NETVL ${MP5_NETV}/vlink)
set(MP5_NETVO ${MP5_NETVL}/online)
set(MP5_NET_VLINK_SRCS
    ${MP5_NETV}/hdnet_tx_vlink.cpp ${MP5_NETV}/hdnet_port_log.cpp
    ${MP5_NETVL}/vlink.cpp ${MP5_NETVL}/vlink_udp.cpp ${MP5_NETVL}/vlink_online.cpp ${MP5_NETVL}/vlink_vita.cpp ${MP5_NETVL}/vlink_vita_radio.cpp
    ${MP5_NETVL}/np_glue.cpp ${MP5_NETVL}/np_https.cpp ${MP5_NETVL}/np_https_sys.cpp ${MP5_NETVL}/np_https_tls_mbedtls.cpp
    ${MP5_NETVL}/np_keyboard_vita.cpp ${MP5_NETVL}/np_online_ime_vita.cpp
    ${MP5_NETVO}/np_fault.cpp ${MP5_NETVO}/np_hash.cpp ${MP5_NETVO}/np_http.cpp ${MP5_NETVO}/np_http_plain.cpp ${MP5_NETVO}/np_natpmp.cpp ${MP5_NETVO}/np_net.cpp
    ${MP5_NETVO}/np_online.cpp ${MP5_NETVO}/np_peer.cpp ${MP5_NETVO}/np_signal_fake.cpp ${MP5_NETVO}/np_signal_http.cpp ${MP5_NETVO}/np_stun.cpp ${MP5_NETVO}/np_turn.cpp
    ${MP5_NETVO}/np_udp_posix.cpp ${MP5_NETVO}/np_udp_vita.cpp ${MP5_NETVO}/np_upnp.cpp)

function(mp5_vita_net_wire)
  # mp5_net (engine, hub, UDP link, auth, crypto: port/CMakeLists.txt) + the VLink stack, compiled for the Vita
  target_sources(mp5_net PRIVATE ${MP5_NET_VLINK_SRCS})
  target_compile_definitions(mp5_net PRIVATE MP5HUB_VLINK=1 NP_TARGET_VITA=1)
  if(MP5_VITA_ONLINE)
    target_sources(mp5_net PRIVATE ${MP5_NET_DIR}/mp5svc.cpp)
    target_compile_definitions(mp5_net PRIVATE MP5HUB_ONLINE=1)
    set_source_files_properties(${PORTD}/net/ui/online_page.c PROPERTIES COMPILE_DEFINITIONS MP5HUB_ONLINE=1)   # M3-4: the Online pages are live
  endif()
  if(MP5_VITA_MBEDTLS_DIR)
    target_compile_definitions(mp5_net PRIVATE NP_HAVE_MBEDTLS=1)
    target_include_directories(mp5_net SYSTEM PRIVATE ${MP5_VITA_MBEDTLS_DIR}/include)
    target_link_directories(mp5_net PUBLIC ${MP5_VITA_MBEDTLS_DIR}/lib)
    target_link_libraries(mp5_net PUBLIC mbedtls mbedx509 mbedcrypto)
  endif()
  target_link_libraries(mp5_net PUBLIC SceNet_stub SceNetCtl_stub ScePspnetAdhoc_stub_weak SceRtc_stub SceIme_stub SceCommonDialog_stub SceAppUtil_stub SceSysmodule_stub)
  # Online Settings -> engine (the hub page reads it through weak references; hub_page.c / lobby_page.c already get -I net/vendor in port/CMakeLists.txt)
  target_sources(mp5_game PRIVATE ${MP5_NET_DIR}/mp5net_settings.c)
  if(MP5_VITA_ONLINE)
    set_source_files_properties(${MP5_NET_DIR}/mp5net_settings.c PROPERTIES COMPILE_DEFINITIONS MP5_NETSET_SVC=1)
  endif()
  # build id: git commit + hash of the tracked changes, folded into the net fingerprint (a VPK only plays with a VPK of the same sources)
  set(_gen ${CMAKE_BINARY_DIR}/net_gen)
  add_custom_target(mp5_net_build_id ALL
    COMMAND ${CMAKE_COMMAND} -DOUT=${_gen}/mp5_build_id.h -DROOT=${MP5_ROOT} -DVER=${MP5_VITA_VERSION} -P ${PORTD}/cmake/mp5_build_id.cmake
    BYPRODUCTS ${_gen}/mp5_build_id.h VERBATIM)
  add_library(mp5_vita_net STATIC ${MP5_VITA_SRC}/vita_net.c ${PORTD}/net/ui/stall_draw.c)
  mp5_game_target(mp5_vita_net)
  add_dependencies(mp5_vita_net mp5_net_build_id)
  target_include_directories(mp5_vita_net PRIVATE ${_gen} ${PORTD}/runtime ${MP5_VITA_SRC} ${PORTD}/config ${MP5_VITA_SRC}/ui ${PORTD}/net ${PORTD}/net/vendor ${PORTD}/net/ui ${PORTD}/gxm ${PORTD}/gx/sdk-gx/include)
endfunction()

# vita_create_vpk splits its -a arguments on whitespace (the SDK's separate_arguments), so a source tree path with spaces
# breaks the packing. Each VPK resource is copied into the (space-free) build tree first and the copy is packed.
function(mp5_vpk_stage out src dest)
  set(_dst ${CMAKE_CURRENT_BINARY_DIR}/vpk_stage/${dest})
  get_filename_component(_dst_dir ${_dst} DIRECTORY)
  file(MAKE_DIRECTORY ${_dst_dir})
  configure_file(${src} ${_dst} COPYONLY)
  set(${out} ${_dst} PARENT_SCOPE)
endfunction()

function(mp5_vita_finish)
  # glue: compiled like the runtime (dolphin.h, the game's flags) -> mp5_game_target
  add_library(mp5_vita_glue STATIC ${PORTD}/vita/src/vita_glue.c ${PORTD}/vita/src/vita_disc_iso.c)
  mp5_game_target(mp5_vita_glue)
  target_include_directories(mp5_vita_glue PRIVATE ${PORTD}/runtime ${PORTD}/vita/src ${PORTD}/config ${PORTD}/vita/src/ui ${PORTD}/gx/sdk-gx/include ${PORTD}/audio)

  option(MP5_VITA_KUBRIDGE "GXM build: link kubridge for MP5_GXM_ARENA=1 (measurements only)" OFF)

  if(MP5_VITA_BACKEND STREQUAL "vitagl")
    # the vgx host replaces vgx_host_egl.cpp inside mp5_vgxcore
    get_target_property(_vs mp5_vgxcore SOURCES)
    list(FILTER _vs EXCLUDE REGEX "vgx_host_egl\\.cpp$")
    set_property(TARGET mp5_vgxcore PROPERTY SOURCES ${_vs})
    target_include_directories(mp5_vgxcore SYSTEM PRIVATE ${PORTD}/vita/gles ${MP5_VITAGL_DIR}/include)
    target_include_directories(mp5_vgxcore PRIVATE ${PORTD}/gx/sdk-gx/include ${PORTD}/vita/src)
    set(_vgl_libs ${MP5_VITAGL_DIR}/lib/libvitaGL.a ${MP5_VITAGL_DIR}/lib/libvitashark.a ${MP5_VITAGL_DIR}/lib/libSceShaccCgExt.a ${MP5_VITAGL_DIR}/lib/libmathneon.a
        ${MP5_VITAGL_DIR}/lib/libtaihen_stub.a ${MP5_VITAGL_DIR}/lib/libkubridge_stub_weak.a)
    target_compile_definitions(mp5_vgxcore PRIVATE GXV_STRICT_DRAW_PROFILE=1)   # relative default indices (GXV_ABSIDX_DEFAULT=0) need it
    set(_gxm_def MP5_VITA_GXM=0)
    list(APPEND MP5_VITA_C_SRCS ${MP5_VITA_SRC}/vita_kubridge_guard.c)
    set(_ku_wraps -Wl,--wrap=kuKernelFlushCaches -Wl,--wrap=kuPowerGetSysClockFrequency)
  else()
    # kubridge: only the cache write-back of MP5_GXM_ARENA=1, which was measured slower and is off, so it is not linked (its upstream has no licence file).
    # -DMP5_VITA_KUBRIDGE=ON brings it back for measurements: weak imports, and vita_kubridge_guard.c calls nothing when the module is missing or too old.
    set(_vgl_libs "")
    set(_gxm_def MP5_VITA_GXM=1)
    set(_ku_wraps "")
    if(MP5_VITA_KUBRIDGE)
      set(_vgl_libs ${PORTD}/third_party/vitagl/libs/lib/libkubridge_stub_weak.a)
      list(APPEND _gxm_def MP5_VITA_KUBRIDGE=1)
      list(APPEND MP5_VITA_C_SRCS ${MP5_VITA_SRC}/vita_kubridge_guard.c)
      set(_ku_wraps -Wl,--wrap=kuKernelFlushCaches -Wl,--wrap=kuPowerGetSysClockFrequency)
    endif()
    # GXV_ABSIDX_DEFAULT=0 (relative indices) is the vitaGL profile: it needs vgx_draw.cpp's strict-draw profile and 16-bit attribute offsets. The GXM back end
    # takes the front end's default (absolute indices); the global define above stays so that one flag set serves both builds.
    set_property(SOURCE ${PORTD}/gx/vgx/vgx/src/vgx_draw.cpp ${PORTD}/gx/vgx/vgx/src/vgx_twocore_b_draw.cpp DIRECTORY ${PORTD}/gx APPEND PROPERTY COMPILE_OPTIONS "-UGXV_ABSIDX_DEFAULT;-DGXV_ABSIDX_DEFAULT=1")
  endif()

  # The player's disc dump in any common format (ISO, GCM, NKit ISO, CISO, GCZ, WIA, RVZ) is read directly on the Vita: vita/src/disc (format layer, finder, disc thread)
  # plus the vendored decompressors in third_party/discfmt (zstd BSD, LZMA SDK public domain, bzip2 BSD-like; licences in licenses/).  Plain C, own flags.
  set(_dfmt ${PORTD}/third_party/discfmt)
  add_library(mp5_discfmt STATIC
    ${PORTD}/vita/src/disc/mp5_dimg.c ${PORTD}/vita/src/disc/mp5_dcodec.c ${PORTD}/vita/src/disc/mp5_inflate.c ${PORTD}/vita/src/disc/mp5_dfind.c ${PORTD}/vita/src/disc/mp5_dworker.c ${PORTD}/vita/src/disc/mp5_dahead.c ${PORTD}/vita/src/disc/mp5_dconv.c ${PORTD}/vita/src/disc/mp5_dprep.c
    ${_dfmt}/zstd/common/debug.c ${_dfmt}/zstd/common/entropy_common.c ${_dfmt}/zstd/common/error_private.c ${_dfmt}/zstd/common/fse_decompress.c ${_dfmt}/zstd/common/xxhash.c
    ${_dfmt}/zstd/common/zstd_common.c ${_dfmt}/zstd/decompress/huf_decompress.c ${_dfmt}/zstd/decompress/zstd_ddict.c ${_dfmt}/zstd/decompress/zstd_decompress.c
    ${_dfmt}/zstd/decompress/zstd_decompress_block.c ${_dfmt}/lzma/LzmaDec.c ${_dfmt}/lzma/Lzma2Dec.c
    ${_dfmt}/bzip2/blocksort.c ${_dfmt}/bzip2/bzlib.c ${_dfmt}/bzip2/compress.c ${_dfmt}/bzip2/crctable.c ${_dfmt}/bzip2/decompress.c ${_dfmt}/bzip2/huffman.c ${_dfmt}/bzip2/randtable.c)
  target_include_directories(mp5_discfmt PRIVATE ${PORTD}/vita/src/disc ${_dfmt}/zstd ${_dfmt}/zstd/common ${_dfmt}/zstd/decompress ${_dfmt}/lzma ${_dfmt}/bzip2)
  target_compile_definitions(mp5_discfmt PRIVATE ZSTD_DISABLE_ASM=1 ZSTD_LEGACY_SUPPORT=0 BZ_NO_STDIO=1)
  target_compile_options(mp5_discfmt PRIVATE -O3 -w)

  mp5_vita_net_wire()
  add_executable(mp5_vita ${MP5_VITA_C_SRCS} ${MP5_VITA_CXX_SRCS} ${MP5_MODULE_TABLE_C} ${MP5_MODULE_OBJS})
  set_source_files_properties(${MP5_MODULE_TABLE_C} PROPERTIES COMPILE_OPTIONS "-idirafter${MP5_ROOT}/include")   # its #include "port/modules.h" (the game include/)
  set_source_files_properties(${MP5_MODULE_TABLE_C} PROPERTIES INCLUDE_DIRECTORIES ${PORTD}/include)   # port/modules.h (only this file: the folder also shadows SDK headers)
  target_include_directories(mp5_vita PRIVATE ${PORTD} ${PORTD}/vita/src ${PORTD}/config ${PORTD}/vita/src/ui ${PORTD}/runtime ${PORTD}/audio)
  target_include_directories(mp5_vita SYSTEM PRIVATE ${PORTD}/vita/gles ${MP5_VITAGL_DIR}/include)
  target_include_directories(mp5_vita PRIVATE ${PORTD}/gx/sdk-gx/include ${PORTD}/gx/vgx/vgx/src ${PORTD}/gx/vgx/include ${PORTD}/gx/vgx/vgx/third_party)
  target_compile_definitions(mp5_vita PRIVATE ${_gxm_def})
  target_include_directories(mp5_vita PRIVATE ${PORTD}/gxm)
  target_compile_options(mp5_vita PRIVATE -O3 -w -fno-strict-aliasing)
  # short commit id for the log and the problem report: BUILD_REV (written into a source archive by port/tools/mac/pack.sh), else git.  Only the two files that
  # print it get it: on the whole target every commit rebuilt all of port/vita/src.
  set(_mp5_build_id "nogit")
  if(EXISTS ${MP5_ROOT}/BUILD_REV)
    file(STRINGS ${MP5_ROOT}/BUILD_REV _mp5_build_id LIMIT_COUNT 1)
    string(SUBSTRING "${_mp5_build_id}" 0 10 _mp5_build_id)
  else()
    find_program(_mp5_git git)
    if(_mp5_git)
      execute_process(COMMAND ${_mp5_git} -C "${MP5_ROOT}" rev-parse --short HEAD
        OUTPUT_VARIABLE _mp5_git_rev OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _mp5_git_rc)
      if(_mp5_git_rc EQUAL 0 AND _mp5_git_rev)
        set(_mp5_build_id "${_mp5_git_rev}")
      endif()
    endif()
  endif()
  target_compile_definitions(mp5_vita PRIVATE MP5_VITA_TITLE_ID_STR="${MP5_VITA_TITLE_ID}")
  set_property(SOURCE ${MP5_VITA_SRC}/vita_main.c ${MP5_VITA_SRC}/vita_report.c APPEND PROPERTY COMPILE_DEFINITIONS "MP5_BUILD_ID=\"${_mp5_build_id}\"")
  target_compile_options(mp5_vita PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20;-fno-exceptions;-fno-rtti>)
  # the network code must be whole in the player's program: the build fails when a weak stand-in or an empty weak reference is left (tools/check_weak.py)
  add_custom_command(TARGET mp5_vita POST_BUILD VERBATIM
    COMMAND python3 -I ${PORTD}/tools/check_weak.py vita ${CMAKE_NM} $<TARGET_FILE:mp5_vita> $<TARGET_FILE:mp5_net> $<TARGET_FILE:mp5_vita_net> $<TARGET_FILE:mp5_game> $<TARGET_FILE:mp5_runtime>)
  # the wraps that put the shared runtime on the Vita (see vita_glue.c, vgx_host_vita_mp5.cpp)
  target_link_options(mp5_vita PRIVATE
    -pthread -Wl,--require-defined=pthread_cancel
    -Wl,-O2 -Wl,--gc-sections -Wl,-z,nocopyreloc
    -Wl,-u,sceUserMainThreadStackSize
    -Wl,-u,NpKeyboardOpen
    -Wl,--wrap=host_log -Wl,--wrap=host_verbose -Wl,--wrap=OSReport -Wl,--wrap=OSPanic
    -Wl,--wrap=PADInit -Wl,--wrap=PADRead -Wl,--wrap=PADControlMotor -Wl,--wrap=VIWaitForRetrace -Wl,--wrap=gxglue_init
    -Wl,--wrap=DVDInit -Wl,--wrap=DVDConvertPathToEntrynum -Wl,--wrap=DVDFastOpen -Wl,--wrap=DVDOpen -Wl,--wrap=DVDReadPrio -Wl,--wrap=DVDReadAsyncPrio
    -Wl,--wrap=DVDGetDriveStatus -Wl,--wrap=DVDGetCommandBlockStatus -Wl,--wrap=DVDCancel -Wl,--wrap=host_dvd_deliver ${_ku_wraps}
    -Wl,--wrap=HuDecodeData -Wl,--wrap=Hu3DModelCreate -Wl,--wrap=HuSprAnimRead -Wl,--wrap=msmSysLoadGroup   # runtime/hitch.c
    -Wl,--wrap=fopen -Wl,--wrap=freopen -Wl,--wrap=fdopen -Wl,--wrap=tmpfile -Wl,--wrap=fclose -Wl,--wrap=remove -Wl,--wrap=_lseek_r
    -Wl,--wrap=__sfp -Wl,--wrap=__sfp_lock_acquire -Wl,--wrap=__sfp_lock_release
    -Wl,--wrap=pthread_create -Wl,--wrap=pte_osSemaphoreCancellablePend   # vita_stdio_guard.cpp
    -Wl,--wrap=__getreent -Wl,--wrap=pte_osTlsGetValue -Wl,--wrap=__emutls_get_address          # fast_tls.c
    -Wl,--wrap=sceKernelCreateThread                                                           # vita_oom.cpp
    -Wl,--wrap=getenv -Wl,--wrap=setenv -Wl,--wrap=unsetenv -Wl,--wrap=putenv                  # env_wrap.cpp
    -Wl,--wrap=malloc -Wl,--wrap=free -Wl,--wrap=realloc -Wl,--wrap=calloc                    # vita_rend_arena.cpp
    -Wl,--wrap=malloc_usable_size -Wl,--wrap=setvbuf -Wl,--wrap=_free_r -Wl,--wrap=_realloc_r
    -Wl,--wrap=memcpy -Wl,--wrap=memmove -Wl,--wrap=memset -Wl,--wrap=sceClibMemcpy            # smallcopy_wrap.cpp
    -Wl,--wrap=sceKernelAllocMemBlock -Wl,--wrap=sceKernelFreeMemBlock
    -Wl,--wrap=__aeabi_memcpy -Wl,--wrap=__aeabi_memcpy4 -Wl,--wrap=__aeabi_memcpy8            # smallcopy_aeabi.S
    -Wl,--wrap=__aeabi_memmove -Wl,--wrap=__aeabi_memmove4 -Wl,--wrap=__aeabi_memmove8
    -Wl,--wrap=__aeabi_memset -Wl,--wrap=__aeabi_memset4 -Wl,--wrap=__aeabi_memset8
    -Wl,--wrap=__aeabi_memclr -Wl,--wrap=__aeabi_memclr4 -Wl,--wrap=__aeabi_memclr8
    -Wl,--allow-multiple-definition -Wl,-Map=${CMAKE_BINARY_DIR}/mp5_vita.map
    -Wl,-T,${PORTD}/vita/seg0_pad.ld)   # room for vita-elf-create's SCE data after segment 0 (see the script)
  if(_mp5_pgo STREQUAL "GEN")
    target_link_options(mp5_vita PRIVATE "-Wl,-T,${PORTD}/vita/tools/pgo/gcov_info.ld")
  endif()
  if(MP5_ALLOW_UNDEFINED)
    target_link_options(mp5_vita PRIVATE -Wl,--unresolved-symbols=ignore-all)   # bring-up: files of other workers that do not compile yet
  endif()
  set(_audio mp5_musyx)
  if(TARGET mp5_audio)
    set(_audio mp5_audio)
  endif()
  target_link_libraries(mp5_vita PRIVATE
    -Wl,--start-group mp5_vita_glue mp5_discfmt mp5_vita_net mp5_runtime mp5_game ${_audio} mp5_thp mp5_sdk mp5_libco mp5_gxglue mp5_gxvert mp5_gxsdk mp5_vgxcore ${MP5_EXTRA_LIBS} -Wl,--end-group
    mp5_gxm_backend ${_vgl_libs}
    SceGxm_stub SceDisplay_stub SceCtrl_stub SceTouch_stub SceAudio_stub SceSysmem_stub SceKernelDmacMgr_stub
    SceShaccCg_stub_weak SceLiveArea_stub_weak SceSysmodule_stub SceCommonDialog_stub SceAppMgr_stub SceAppUtil_stub SceIofilemgr_stub
    SceProcessmgr_stub SceKernelThreadMgr_stub SceLibKernel_stub SceKernelModulemgr_stub ScePower_stub SceMotion_stub
    stdc++ m)
  if(_mp5_pgo STREQUAL "GEN")
    target_link_libraries(mp5_vita PRIVATE gcov)
  endif()

  if(MP5_PLAYER)
    # MP5_C_FLAGS (port/CMakeLists.txt) adds -g after directory COMPILE_OPTIONS; "SHELL:-g0" prevents CMake from deduplicating against add_compile_options(-g0) so -g0 wins at the end.
    foreach(_t mp5_game mp5_board mp5_audio mp5_musyx mp5_musyx_pc mp5_thp mp5_runtime mp5_sdk mp5_libco mp5_net mp5_gxglue mp5_gxvert mp5_gxsdk mp5_vgxcore mp5_gxm_backend mp5_discfmt mp5_vita_glue mp5_vita_net mp5_vita)
      if(TARGET ${_t})
        target_compile_options(${_t} PRIVATE "SHELL:-g0")
      endif()
    endforeach()
    foreach(_m ${MP5_LINK_MODULES})
      if(TARGET mp5mod_${_m})
        target_compile_options(mp5mod_${_m} PRIVATE "SHELL:-g0")
      endif()
    endforeach()
  endif()

  # The renderer is not decompiled code: its own locals are set before use (every host build and Melee HD's console build run it without the
  # flag), and the zero fills cost it a memset per draw, per cull test and per state block on the console.
  foreach(_t mp5_vgxcore mp5_gxglue mp5_gxm_backend mp5_gxvert mp5_gxsdk mp5_discfmt)
    if(TARGET ${_t})
      target_compile_options(${_t} PRIVATE -ftrivial-auto-var-init=uninitialized)
    endif()
  endforeach()

  # ---- code generation switches (see the options near MP5_PGO above) ----
  foreach(_t mp5_vgxcore mp5_gxglue mp5_gxvert mp5_gxsdk mp5_gxm_backend)
    if(NOT TARGET ${_t})
      continue()
    endif()
    if(MP5_RENDER_FASTMATH)   # (no -ffinite-math-only: vgx tests for NaN / infinity)
      target_compile_options(${_t} PRIVATE -funsafe-math-optimizations -fno-reciprocal-math)
    endif()
    if(MP5_RENDER_LTO)
      target_compile_options(${_t} PRIVATE -flto=auto -fno-fat-lto-objects)
    endif()
    target_compile_options(${_t} PRIVATE ${MP5_OPT_RENDER})
  endforeach()
  target_compile_options(mp5_vgxcore PRIVATE ${MP5_OPT_VGX})
  target_compile_options(mp5_gxm_backend PRIVATE ${MP5_OPT_GXM})
  set(_game_tgts mp5_game mp5_board mp5_runtime mp5_sdk mp5_vita_glue)
  foreach(_m ${MP5_LINK_MODULES})
    list(APPEND _game_tgts mp5mod_${_m})
  endforeach()
  foreach(_t ${_game_tgts})
    if(TARGET ${_t})
      target_compile_options(${_t} PRIVATE ${MP5_OPT_GAME})
    endif()
  endforeach()
  foreach(_t mp5_audio mp5_musyx mp5_musyx_pc)
    if(TARGET ${_t})
      target_compile_options(${_t} PRIVATE ${MP5_OPT_AUDIO})
    endif()
  endforeach()
  if(MP5_RENDER_LTO)
    target_link_options(mp5_vita PRIVATE -flto=auto)
  endif()
  if(MP5_HOTORDER)
    set(_ord ${CMAKE_BINARY_DIR}/hot_order.ld)
    execute_process(COMMAND python3 -I ${PORTD}/vita/tools/pgo/hot_order.py ${PORTD}/vita/hot_order.txt ${_ord} RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "MP5_HOTORDER: hot_order.py failed")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PORTD}/vita/hot_order.txt ${PORTD}/vita/tools/pgo/hot_order.py)
    target_link_options(mp5_vita PRIVATE -Wl,--section-ordering-file=${_ord})
    set_property(TARGET mp5_vita APPEND PROPERTY LINK_DEPENDS ${_ord})
  endif()
  if(_mp5_pgo STREQUAL "USE" AND MP5_PGO_SKIP)
    # -fno-profile-use alone would also switch off what -O3 has on (vectoriser, inliner ...): the list puts exactly that back (checked with -Q --help=optimizers)
    set(_noprof -fno-profile-use -fno-profile-partial-training -fdevirtualize-speculatively -fgcse-after-reload -finline-functions -fipa-cp -fipa-cp-clone
      -floop-interchange -floop-unroll-and-jam -foptimize-crc -fpeel-loops -fpredictive-commoning -fsplit-loops -ftree-loop-distribute-patterns
      -ftree-loop-distribution -ftree-loop-vectorize -ftree-slp-vectorize -funswitch-loops -fversion-loops-for-strides)
    set(_nskip 0)
    foreach(_t mp5_vgxcore mp5_gxglue mp5_gxvert mp5_gxsdk mp5_gxm_backend mp5_audio mp5_musyx mp5_musyx_pc mp5_thp ${_game_tgts})
      if(NOT TARGET ${_t})
        continue()
      endif()
      get_target_property(_ss ${_t} SOURCES)
      foreach(_s ${_ss})
        if(_s MATCHES "${MP5_PGO_SKIP}" AND _s MATCHES "\\.(c|cpp)$")
          set_property(SOURCE ${_s} TARGET_DIRECTORY ${_t} APPEND PROPERTY COMPILE_OPTIONS "${_noprof}")
          math(EXPR _nskip "${_nskip}+1")
        endif()
      endforeach()
    endforeach()
    message(STATUS "MP5 PGO: ${_nskip} sources compiled without the profile (MP5_PGO_SKIP)")
  endif()
  # Hot pure-math / render TUs audited free of uninitialised stack-variable reads:
  # exempt from -ftrivial-auto-var-init=zero (hsfdraw.c excluded: uninitialised GXColor fields).
  set(_noinit_tus
    ${CMAKE_BINARY_DIR}/mtx_gen/mtx.c
    ${CMAKE_BINARY_DIR}/mtx_gen/mtxvec.c
    ${MP5_ROOT}/src/game/EnvelopeExec.c
    ${MP5_ROOT}/src/game/sprput.c)
  set_property(SOURCE ${_noinit_tus} DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} APPEND PROPERTY COMPILE_OPTIONS "-ftrivial-auto-var-init=uninitialized")

  if(_mp5_pgo STREQUAL "USE")
    # -Wno-missing-profile and -w hide a profile that matches nothing: stop the build instead
    add_custom_target(mp5_pgo_check
      COMMAND python3 -I ${PORTD}/vita/tools/pgo/remap_gcda.py --check "${_mp5_pgo_use_dir}" "${CMAKE_BINARY_DIR}" VERBATIM)
    add_dependencies(mp5_vita mp5_pgo_check)
    add_dependencies(mp5_game mp5_pgo_check)
  endif()

  # no package may carry the Mario Party 5 port's title id, folder, disc id or servers: a failed check deletes the ELF, so nothing is packed
  # and no %zu / %jd / %td: the Vita's newlib printf does not know them and takes the wrong arguments after one
  add_custom_command(TARGET mp5_vita POST_BUILD COMMAND python3 -I ${PORTD}/vita/tools/release/check_ids.py $<TARGET_FILE:mp5_vita>
    COMMAND python3 -I ${PORTD}/vita/tools/release/check_printf_args.py VERBATIM)

  # ---- eboot + VPK (vitasdk toolchain functions) ----
  set(_la ${PORTD}/vita/livearea)
  vita_create_self(eboot.bin mp5_vita UNSAFE)
  set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")
  set(_vpk_extra_files)
  if(EXISTS "${PORTD}/vita/shaderpack/mp5_gxp.pack")
    mp5_vpk_stage(_st ${PORTD}/vita/shaderpack/mp5_gxp.pack shaders/mp5_gxp.pack)
    list(APPEND _vpk_extra_files FILE ${_st} shaders/mp5_gxp.pack)
    find_program(_mp5_python python3)
    if(_mp5_python)   # a pack left behind by a generator or switch change: the game would compile shaders while it is played
      execute_process(COMMAND ${_mp5_python} -I ${PORTD}/vita/shaderpack/packstamp.py check RESULT_VARIABLE _mp5_stamp_rc OUTPUT_VARIABLE _mp5_stamp_out ERROR_VARIABLE _mp5_stamp_out)
      if(NOT _mp5_stamp_rc EQUAL 0)
        message(WARNING "${_mp5_stamp_out}")
      endif()
    endif()
  endif()
  if(EXISTS "${PORTD}/vita/shaderpack/mp5_warm.txt")   # programs to patch per overlay before their first draw (MP5_GXM_WARM)
    mp5_vpk_stage(_st ${PORTD}/vita/shaderpack/mp5_warm.txt shaders/mp5_warm.txt)
    list(APPEND _vpk_extra_files FILE ${_st} shaders/mp5_warm.txt)
  endif()
  # player docs and licence texts travel with the VPK (the licenses folder must stay with every redistribution); a player build needs every one
  foreach(_f README.md INSTALL.md CONTROLS.md KNOWN-ISSUES.md SETTINGS.md MULTIPLAYER.md PRIVACY.md CHANGELOG.md CREDITS.md THIRD_PARTY_NOTICES.md licenses/README.md licenses/GPL-3.0.txt licenses/LGPL-3.0.txt licenses/LGPL-2.1.txt licenses/Apache-2.0.txt licenses/monocypher-LICENCE.md licenses/libco-ISC.txt licenses/musyx-CC0-1.0.txt licenses/xxHash-BSD-2-Clause.txt licenses/vgx-Unlicense.txt licenses/math-neon-MIT.txt licenses/taiHEN-MIT.txt licenses/newlib-COPYING.txt licenses/newlib-libgloss-COPYING.txt licenses/GCC-runtime-exception.txt licenses/DejaVu-Bitstream-Vera.txt licenses/Poppins-OFL.txt licenses/zstd-LICENSE.txt licenses/lzma-sdk-PUBLIC-DOMAIN.txt licenses/bzip2-LICENSE.txt)
    if(EXISTS ${MP5_ROOT}/${_f})
      mp5_vpk_stage(_st ${MP5_ROOT}/${_f} docs/${_f})
      list(APPEND _vpk_extra_files FILE ${_st} docs/${_f})
    elseif(MP5_PLAYER)
      message(FATAL_ERROR "MP5_PLAYER: ${_f} is missing: a release package needs it")
    else()
      message(STATUS "VPK without docs/${_f} (file missing)")
    endif()
  endforeach()
  foreach(_p sce_sys/icon0.png sce_sys/pic0.png sce_sys/livearea/contents/bg0.png sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/template.xml)
    mp5_vpk_stage(_st ${_la}/${_p} ${_p})
    list(APPEND _vpk_extra_files FILE ${_st} ${_p})
  endforeach()
  vita_create_vpk(${GAME_DIR}.vpk ${MP5_VITA_TITLE_ID} eboot.bin
    VERSION ${MP5_VITA_VERSION} NAME "${GAME_NAME}"
    ${_vpk_extra_files})
endfunction()
