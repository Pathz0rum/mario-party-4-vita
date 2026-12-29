# GX for the MP5 port: the retail (decompiled) Dolphin GX SDK writes its command stream, vgx parses it.
# Copied from Melee HD's sdk-gx / vgx (see LICENSE-melee-hd-GPLv3, vgx/LICENSE-vgx, THIRD_PARTY_NOTICES.md).
# MP5_GX_BACKEND: null (host: no GPU, counts only) | gl (x86-64/32 EGL + GLES2, picture checks) | gxm (Vita, direct sceGxm: port/gxm) | vitagl (Vita, vgx_backend_gl on vitaGL; set up by port/vita)
set(MP5_GX_BACKEND "null" CACHE STRING "vgx back end: null | gl | gxm | vitagl")
option(MP5_VGX_FETWO "Compile VGX two-core FE clone B" OFF)

set(GXR "${CMAKE_CURRENT_LIST_DIR}")
set(SDK "${GXR}/../sdk/dolphin")
set(VGX "${GXR}/vgx")
set(SGX "${GXR}/sdk-gx")

if(MP5_VITA)
  set(_gx_opt -O3 -fno-math-errno -fno-trapping-math -fno-unwind-tables -fno-asynchronous-unwind-tables -munaligned-access -ffunction-sections -fdata-sections)
  set(_gx_defs NDEBUG)
else()
  set(_gx_opt ${_mp5_hopt})   # port/CMakeLists.txt, MP5_HOST_OPT
  set(_gx_defs)
endif()

file(GLOB SDK_GX_SRCS "${SDK}/src/dolphin/gx/*.c")
list(FILTER SDK_GX_SRCS EXCLUDE REGEX "/(GXFifo|GXSave|GXVert|GXVerify|GXVerifRAS|GXVerifXF)\\.c$")
add_library(mp5_gxsdk STATIC ${SDK_GX_SRCS} ${SGX}/port/gx_fifo_gc.c)
target_include_directories(mp5_gxsdk PUBLIC ${SGX}/include "${SDK}/include")
target_include_directories(mp5_gxsdk PRIVATE "${SDK}/src/dolphin/gx" "${SDK}/src")
target_include_directories(mp5_gxsdk SYSTEM PUBLIC "${VGX}/include")
target_compile_definitions(mp5_gxsdk PUBLIC PORT_GX=1 PRIVATE ${_gx_defs})
target_compile_options(mp5_gxsdk PRIVATE -w ${_gx_opt} -fno-strict-aliasing -fms-extensions "-include;${SGX}/port/gx_prelude.h")

file(GLOB VGX_SRCS "${VGX}/vgx/src/*.cpp")
if(NOT MP5_VGX_FETWO)
  list(FILTER VGX_SRCS EXCLUDE REGEX "/vgx_twocore_b.*\\.cpp$")
endif()
if(MP5_GX_BACKEND STREQUAL "null" OR MP5_GX_BACKEND STREQUAL "gxm")
  list(FILTER VGX_SRCS EXCLUDE REGEX "/vgx_backend_gl\\.cpp$")
  set(VGX_HOST_SRC "")
else()
  list(FILTER VGX_SRCS EXCLUDE REGEX "/vgx_backend_null\\.cpp$")
  set(VGX_HOST_SRC "${VGX}/vgx/host/vgx_host_egl.cpp")
endif()
if(MP5_GX_BACKEND STREQUAL "gxm")
  list(FILTER VGX_SRCS EXCLUDE REGEX "/vgx_backend_null\\.cpp$")   # the GXM back end (port/gxm) replaces both vgx_backend_null and vgx_backend_gl
endif()
add_library(mp5_vgxcore STATIC ${VGX_SRCS} ${VGX_HOST_SRC})
target_include_directories(mp5_vgxcore PUBLIC "${VGX}/vgx/src" "${VGX}/vgx/third_party")
target_include_directories(mp5_vgxcore SYSTEM PRIVATE "${VGX}/include")
target_compile_definitions(mp5_vgxcore PRIVATE ${_gx_defs})
target_compile_options(mp5_vgxcore PRIVATE -w ${_gx_opt} -fno-exceptions -fno-rtti -fno-pie)
if(MP5_VITA)
  set_source_files_properties(
    ${VGX}/vgx/src/vgx_draw.cpp
    ${VGX}/vgx/src/vgx_dlcache.cpp
    ${VGX}/vgx/src/vgx_texcache.cpp
    ${VGX}/vgx/src/vgx_state.cpp
    ${VGX}/vgx/src/vgx_shadergen.cpp
    PROPERTIES COMPILE_OPTIONS "-fno-threadsafe-statics")
endif()

add_library(mp5_gxglue STATIC ${SGX}/port/gx_glue.cpp)
target_include_directories(mp5_gxglue PUBLIC ${SGX}/include)
target_include_directories(mp5_gxglue SYSTEM PRIVATE "${VGX}/include")
target_link_libraries(mp5_gxglue PUBLIC mp5_vgxcore mp5_gxsdk)
target_compile_options(mp5_gxglue PRIVATE -w ${_gx_opt} -fno-pie)
if(MP5_VGX_FETWO)
  target_compile_definitions(mp5_gxglue PRIVATE MELEE_FETWO=1 ${_gx_defs})
else()
  target_compile_definitions(mp5_gxglue PRIVATE ${_gx_defs})
endif()

# out-of-line GXPosition*/GXColor*/... for the game (its TARGET_PC GXVert.h declares them extern, aurora style)
add_library(mp5_gxvert STATIC ${CMAKE_CURRENT_LIST_DIR}/mp5_gx_vert.c)
target_link_libraries(mp5_gxvert PUBLIC mp5_gxsdk)
target_compile_options(mp5_gxvert PRIVATE -w ${_gx_opt} "-include;${SGX}/port/gx_prelude.h")

# direct-GXM back end (port/gxm): mp5_gxm_backend is the real thing for gxm and a stub of the mp5_gxm_* interface otherwise
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../gxm gxm_build)
if(MP5_GX_BACKEND STREQUAL "gxm")
  target_link_libraries(mp5_vgxcore PUBLIC mp5_gxm_backend)
endif()
