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

# App-local runtime root produced by scripts/stage-runtime.ps1.
set(GETUP_STAGE_DIR "${CMAKE_BINARY_DIR}/stage" CACHE PATH "Staged runtime root")
