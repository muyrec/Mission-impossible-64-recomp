# Self-test for the on-device recompiler: recompiles every game function from your ROM and runs the
# small self-contained ones with fixed inputs, printing a checksum per function. Build it for two
# CPUs (e.g. x86-64 and arm64) and compare the outputs to check the arm64 code generation.
cmake_minimum_required(VERSION 3.20)
project(livetest LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../lib/N64ModernRuntime/N64Recomp ${CMAKE_BINARY_DIR}/N64Recomp EXCLUDE_FROM_ALL)
add_executable(livetest livetest.cpp)
target_include_directories(livetest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/main ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/N64ModernRuntime/N64Recomp/include)
target_link_libraries(livetest PRIVATE N64Recomp LiveRecomp)
if (ANDROID)
  target_link_options(livetest PRIVATE -static)
endif()
# Reference: the same test over the build-time C output (RecompiledFuncs/ from tools/generate.sh).
if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../RecompiledFuncs/funcs_0.c)
  file(GLOB REF_FUNCS ${CMAKE_CURRENT_SOURCE_DIR}/../../RecompiledFuncs/funcs_*.c)
  add_executable(statictest livetest.cpp ${REF_FUNCS})
  target_compile_definitions(statictest PRIVATE STATIC_FUNCS)
  target_include_directories(statictest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/main ${CMAKE_CURRENT_SOURCE_DIR}/../../RecompiledFuncs
    ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/N64ModernRuntime/N64Recomp/include ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/N64ModernRuntime/librecomp/include)
  set_source_files_properties(${REF_FUNCS} PROPERTIES COMPILE_OPTIONS "-fno-strict-aliasing;-w;-Wno-error=implicit-function-declaration")
  if (ANDROID)
    target_link_options(statictest PRIVATE -static)
  endif()
endif()
