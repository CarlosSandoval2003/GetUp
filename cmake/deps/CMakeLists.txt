# Two parts of obs-deps 2026-10-23 have known flaws (ADR-0005). This builds their corrected versions, with the options of obs-deps.
# They are installed over the ones of the bundle, in its own folder: with another folder OBS reads the old headers and links the new library,
# which breaks memory without a word. So it goes after OBS is configured, which unpacks the bundle, and before OBS is built.
# To be taken away when the bundle of OBS brings them.
#   cmake -S cmake/deps -B out/deps -G "Visual Studio 18 2026" -A x64 -T v143,version=14.44
#   cmake --build out/deps --config Release
cmake_minimum_required(VERSION 3.28)
project(GetUpDeps NONE)
include(ExternalProject)
set(downloads "${CMAKE_CURRENT_SOURCE_DIR}/../../dependencies/downloads")
get_filename_component(install "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/obs-studio/.deps/obs-deps-2026-10-23-x64" ABSOLUTE)
if(NOT EXISTS "${install}/bin/srt.dll")
  message(FATAL_ERROR "Configure OBS first: ${install} is not there.")
endif()

ExternalProject_Add(
  mbedtls # inside obs-outputs, for RTMPS, and inside srt.dll
  URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
  URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
  DOWNLOAD_DIR "${downloads}/mbedtls-3.6.8"
  CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=${install} -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DUSE_STATIC_MBEDTLS_LIBRARY=ON -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DGEN_FILES=OFF
)
ExternalProject_Add(
  srt
  DEPENDS mbedtls
  URL https://github.com/Haivision/srt/archive/refs/tags/v1.5.7.tar.gz
  URL_HASH SHA256=017cd1e437ef2073a4dd10ddf7b55e86bc3d6ebac0393d13bd22f6a57055d32b
  DOWNLOAD_DIR "${downloads}/srt-1.5.7"
  DOWNLOAD_NAME srt-1.5.7.tar.gz
  CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=${install} -DCMAKE_PREFIX_PATH=${install} -DENABLE_SHARED=ON -DENABLE_STATIC=OFF -DENABLE_APPS=OFF -DUSE_ENCLIB=mbedtls
)
