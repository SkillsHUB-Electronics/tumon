# FFmpeg as DLLs (an LGPL requirement we meet by dynamic linking) with the C runtime inside them, so no Visual C++
# redistributable is needed. Release only.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE static)
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_BUILD_TYPE release)
