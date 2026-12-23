# Cross-compile MI64 Recomp for 64-bit Windows from Linux: clang targeting MinGW-w64,
# with the MinGW-w64 headers and libraries from Ubuntu's mingw-w64 packages and lld.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(MI64_MINGW ON CACHE BOOL "MinGW-w64 Windows build" FORCE)
set(TRIPLE x86_64-w64-mingw32)
set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET ${TRIPLE})
set(CMAKE_CXX_COMPILER_TARGET ${TRIPLE})
set(CMAKE_RC_COMPILER ${TRIPLE}-windres)
set(CMAKE_AR /usr/bin/llvm-ar)
set(CMAKE_RANLIB /usr/bin/llvm-ranlib)
set(CMAKE_FIND_ROOT_PATH /usr/${TRIPLE})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fuse-ld=lld -static -pthread")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-fuse-ld=lld -static -pthread")
# Code written for MSVC includes Windows headers with mixed case (Windows.h); the
# MinGW-w64 headers are lower case and Linux file names are case-sensitive, so a
# small directory of forwarding headers (tools/mingw-case-shim) fills the gap.
set(MI64_CASE_SHIM "${CMAKE_CURRENT_LIST_DIR}/mingw-case-shim")
# -femulated-tls: GCC builds MinGW's libstdc++ with emulated thread-locals (std::call_once
# uses them), so clang must use the same model to link against it.
set(CMAKE_C_FLAGS_INIT "-idirafter ${MI64_CASE_SHIM} -femulated-tls")
set(CMAKE_CXX_FLAGS_INIT "-idirafter ${MI64_CASE_SHIM} -femulated-tls")
