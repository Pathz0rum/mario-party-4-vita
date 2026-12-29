# sdk-gx: the decompiled GameCube Dolphin GX SDK (sdk/dolphin) driving the vgx renderer, as a library + synthetic test.
#   cmake -S sdk-gx -B build-gx -G Ninja && ninja -C build-gx && build-gx/gx_synth_test out.png
cmake_minimum_required(VERSION 3.20)
project(gxglue C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# SDKGX_BACKEND: gl = GLES2 back end on EGL (x86-64 desktop / Mesa llvmpipe); null = vgx_backend_null.cpp, no GL or window (armhf/qemu cost counting).
# SDKGX_TESTS: build gx_synth_test / gx_cache_test / gx_bench (gl back end, x86-64 only, no pixels with null).
set(SDKGX_BACKEND "gl" CACHE STRING "vgx back end: gl | null")
option(SDKGX_TESTS "build the synthetic tests and the benchmark" ON)

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(SDK "${ROOT}/sdk/dolphin")
set(VGX "${ROOT}/vgx")

# ---- 1. the real Dolphin GX SDK (everything but GXFifo.c, which gx_fifo_gc.c replaces, and the DEBUG-only units) ---------------
file(GLOB SDK_GX_SRCS "${SDK}/src/dolphin/gx/*.c")
list(FILTER SDK_GX_SRCS EXCLUDE REGEX "/(GXFifo|GXSave|GXVert|GXVerify|GXVerifRAS|GXVerifXF)\\.c$")
add_library(gxsdk STATIC ${SDK_GX_SRCS} port/gx_fifo_gc.c)
target_include_directories(gxsdk PUBLIC include "${SDK}/include")
target_include_directories(gxsdk PRIVATE "${SDK}/src/dolphin/gx" "${SDK}/src")
target_include_directories(gxsdk SYSTEM PUBLIC "${VGX}/include")   # port/gx_fifo.h (the write-gather replacement)
target_compile_definitions(gxsdk PUBLIC PORT_GX=1)
option(SDKGX_CENSUS "host only: the GX register shadow's census (MELEE_GX_SHADOW_CENSUS=1 prints who writes repeats; port/gx_fifo_gc.c)" OFF)
if(SDKGX_CENSUS)
  target_compile_definitions(gxsdk PRIVATE PORT_GX_CENSUS=1)
endif()
target_compile_options(gxsdk PRIVATE -w -O2 -fno-strict-aliasing -fms-extensions "-include;${CMAKE_CURRENT_SOURCE_DIR}/port/gx_prelude.h")

# ---- 2. the generic vgx core (front end + GLES2 back end + EGL host); Galaxy-only vgx_galaxy.cpp etc. are not part of vgx/vgx -------
file(GLOB VGX_SRCS "${VGX}/vgx/src/*.cpp")
if(SDKGX_BACKEND STREQUAL "null")
  list(FILTER VGX_SRCS EXCLUDE REGEX "/vgx_backend_gl\\.cpp$")
  set(VGX_HOST_SRC "")                       # vgx_backend_null.cpp defines host::CreateContext
elseif(SDKGX_BACKEND STREQUAL "gl")
  list(FILTER VGX_SRCS EXCLUDE REGEX "/vgx_backend_null\\.cpp$")
  set(VGX_HOST_SRC "${VGX}/vgx/host/vgx_host_egl.cpp")
else()
  message(FATAL_ERROR "SDKGX_BACKEND must be gl or null")
endif()
add_library(vgxcore STATIC ${VGX_SRCS} ${VGX_HOST_SRC})
target_include_directories(vgxcore PUBLIC "${VGX}/vgx/src" "${VGX}/vgx/third_party")
target_include_directories(vgxcore SYSTEM PRIVATE "${VGX}/include")
target_compile_options(vgxcore PRIVATE -w -O2 -fno-exceptions -fno-rtti -fno-pie)

# ---- 3. the glue ---------------------------------------------------------------------------------------------------------------
add_library(gxglue STATIC port/gx_glue.cpp)
target_include_directories(gxglue PUBLIC include)
target_include_directories(gxglue SYSTEM PRIVATE "${VGX}/include")   # port/vita_lwcond.h, port/vita_fastclock.h
target_link_libraries(gxglue PUBLIC vgxcore gxsdk)
target_compile_options(gxglue PRIVATE -w -O2 -fno-pie)
target_compile_definitions(gxglue PRIVATE MELEE_FETWO=1)   # pulls vgx's second front-end instance (vgx_twocore_b*.cpp) out of the archive: GXV_FE_TWOCORE

# ---- 4. host OS shim (test only: the game's own OS layer replaces it) + the synthetic test --------------------------------------
add_library(gxosshim STATIC port/os_shim.c)
target_link_libraries(gxosshim PUBLIC gxsdk)
target_compile_options(gxosshim PRIVATE -w -O2)

if(SDKGX_TESTS)
foreach(t gx_synth_test gx_bench gx_cache_test)
  add_executable(${t} test/${t}.c)
  target_link_libraries(${t} PRIVATE -Wl,--start-group gxglue gxosshim gxsdk vgxcore -Wl,--end-group EGL GLESv2 pthread m dl stdc++)
  target_compile_options(${t} PRIVATE -O2 -w -fno-pie)
  target_link_options(${t} PRIVATE -no-pie)
endforeach()
endif()
