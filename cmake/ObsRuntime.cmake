# Imported target for the pinned, locally built libobs (PLAN.md 1.2).
# Source of truth for the pin: dependencies/lock.json. No paths are hard-coded
# in source; override the cache variables from CMakeUserPresets.json if needed.
set(GETUP_OBS_EXPECTED_VERSION "33.0.3" CACHE STRING "libobs version the probe must report")
set(GETUP_OBS_DIR "${CMAKE_SOURCE_DIR}/third_party/obs-studio" CACHE PATH "OBS source (submodule)")
set(GETUP_OBS_BUILD_DIR "${GETUP_OBS_DIR}/build_x64" CACHE PATH "OBS build tree from the upstream windows-x64 preset")
set(GETUP_OBS_CONFIG "RelWithDebInfo" CACHE STRING "OBS configuration that was built")

set(_obs_implib "${GETUP_OBS_BUILD_DIR}/libobs/${GETUP_OBS_CONFIG}/obs.lib")
set(_obs_dll "${GETUP_OBS_BUILD_DIR}/rundir/${GETUP_OBS_CONFIG}/bin/64bit/obs.dll")
set(_obs_cfg_dir "${GETUP_OBS_BUILD_DIR}/config")
foreach(_f IN ITEMS "${_obs_implib}" "${_obs_dll}" "${_obs_cfg_dir}/obsconfig.h")
  if(NOT EXISTS "${_f}")
    message(FATAL_ERROR "Missing ${_f}. Build OBS first: cmake --preset windows-x64 && cmake --build --preset windows-x64 (in ${GETUP_OBS_DIR}).")
  endif()
endforeach()

add_library(getup_libobs SHARED IMPORTED GLOBAL)
set_target_properties(
  getup_libobs
  PROPERTIES
    IMPORTED_IMPLIB "${_obs_implib}"
    IMPORTED_LOCATION "${_obs_dll}"
    INTERFACE_INCLUDE_DIRECTORIES "${GETUP_OBS_DIR}/libobs;${_obs_cfg_dir};${GETUP_OBS_DIR}/deps/w32-pthreads"
)
add_library(getup::libobs ALIAS getup_libobs)

# FFmpeg from the same obs-deps bundle libobs was built with: the DLLs are already in the staged runtime.
file(GLOB _obs_deps "${GETUP_OBS_DIR}/.deps/obs-deps-[0-9]*-x64")
list(LENGTH _obs_deps _n)
if(NOT _n EQUAL 1 OR NOT EXISTS "${_obs_deps}/lib/avformat.lib")
  message(FATAL_ERROR "Expected exactly one obs-deps x64 bundle with FFmpeg in ${GETUP_OBS_DIR}/.deps, found: '${_obs_deps}'.")
endif()
add_library(getup_ffmpeg INTERFACE)
target_include_directories(getup_ffmpeg SYSTEM INTERFACE "${_obs_deps}/include")
target_link_libraries(getup_ffmpeg INTERFACE "${_obs_deps}/lib/avformat.lib" "${_obs_deps}/lib/avcodec.lib" "${_obs_deps}/lib/avutil.lib" "${_obs_deps}/lib/swscale.lib")

# App-local runtime root produced by scripts/stage-runtime.ps1.
set(GETUP_STAGE_DIR "${CMAKE_BINARY_DIR}/stage" CACHE PATH "Staged runtime root")
