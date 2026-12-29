# Driver that builds the Vita target from the CURRENT port/CMakeLists.txt without editing it (until P3-A includes cmake/vita.cmake natively):
#   export VITASDK=/usr/local/vitasdk
#   cmake -S port/vita -B build/vita -G Ninja -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake [-DMP5_SKIP_SOURCES=<regex>] [-DMP5_LINK_MODULES=...]
#   ninja -C build/vita mp4.vpk
# It reads port/CMakeLists.txt, applies the contract of cmake/vita.cmake as text substitutions (no -m32, vita.cmake early, no host executable, mp5_vita_finish())
# and include()s the result. When the real CMakeLists.txt has the `if(MP5_VITA)` hooks the substitutions simply do not match.
cmake_minimum_required(VERSION 3.20)
project(mp5_port C CXX ASM)
get_filename_component(MP5_PORT_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
file(READ ${MP5_PORT_DIR}/CMakeLists.txt _t)
string(REGEX REPLACE "cmake_minimum_required\\([^\n]*\n" "" _t "${_t}")
string(REGEX REPLACE "project\\(mp5_port[^\n]*\n" "" _t "${_t}")
string(REPLACE "\${CMAKE_CURRENT_SOURCE_DIR}" "${MP5_PORT_DIR}" _t "${_t}")
string(REPLACE "\${CMAKE_CURRENT_LIST_DIR}" "${MP5_PORT_DIR}" _t "${_t}")
# host flags (-m32) off, vita.cmake in
string(REGEX REPLACE "set\\(MP5_HOST_FLAGS [^\n]*\n" "set(MP5_HOST_FLAGS)\ninclude(\${PORTD}/cmake/vita.cmake)\n" _t "${_t}")
# the host executable and everything after it (section 6) -> mp5_vita_finish()
string(FIND "${_t}" "# ---- 6. executable" _p)
if(_p LESS 0)
  message(FATAL_ERROR "port/CMakeLists.txt has no '# ---- 6. executable' marker: update port/vita/CMakeLists.txt")
endif()
string(SUBSTRING "${_t}" 0 ${_p} _t)
# modules: Vita binutils (the host `ld -m elf_i386` cannot link ARM objects)
set(_mods ${MP5_PORT_DIR}/cmake/modules.cmake)
file(READ ${_mods} _m)
string(REPLACE "find_program(MP5_LD ld REQUIRED)" "set(MP5_LD \${MP5_VITA_LD})" _m "${_m}")
string(REPLACE "find_program(MP5_OBJCOPY objcopy REQUIRED)" "set(MP5_OBJCOPY \${MP5_VITA_OBJCOPY})" _m "${_m}")
string(REPLACE "-m elf_i386" "-m \${MP5_VITA_LD_EMULATION}" _m "${_m}")
string(REPLACE "\${PORTD}/cmake/modules.cmake" "\"${CMAKE_BINARY_DIR}/modules_vita.cmake\"" _t "${_t}")
file(WRITE ${CMAKE_BINARY_DIR}/modules_vita.cmake "${_m}")
string(APPEND _t "\nmp5_vita_finish()\n")
file(WRITE ${CMAKE_BINARY_DIR}/mp5_port_vita.cmake "${_t}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${MP5_PORT_DIR}/CMakeLists.txt ${_mods})
include(${CMAKE_BINARY_DIR}/mp5_port_vita.cmake)
