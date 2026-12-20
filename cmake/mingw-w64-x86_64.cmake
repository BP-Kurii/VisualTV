# Cross-build for Windows (x86_64) on Linux with MinGW-w64 (posix threads) and Qt 6 for Windows (MinGW).
#   cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake
# Qt for Windows: VISUALTV_WIN_QT (default ~/.local/share/lgcast-wintc/qt/6.4.2/mingw_64, via aqtinstall);
# its build tools (moc, rcc …) come from the Linux Qt of the same version (QT_HOST_PATH, default /usr).
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
if(NOT VISUALTV_WIN_QT)
  set(VISUALTV_WIN_QT "$ENV{HOME}/.local/share/lgcast-wintc/qt/6.4.2/mingw_64")
endif()
set(QT_HOST_PATH "/usr" CACHE PATH "Linux Qt (same version) providing moc/rcc/uic")
set(QT_HOST_PATH_CMAKE_DIR "/usr/lib/x86_64-linux-gnu/cmake" CACHE PATH "CMake packages of the host Qt")
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32 "${VISUALTV_WIN_QT}")
list(APPEND CMAKE_PREFIX_PATH "${VISUALTV_WIN_QT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
