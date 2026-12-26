cmake_minimum_required(VERSION 3.28)
project(GetUp VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Warnings are applied per target by linking getup_warnings; never set globally.
add_library(getup_warnings INTERFACE)
if(MSVC)
  target_compile_options(getup_warnings INTERFACE /W4 /permissive- /utf-8 /Zc:__cplusplus)
else()
  target_compile_options(getup_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
include(cmake/ObsRuntime.cmake)
include(cmake/QtRuntime.cmake)

add_subdirectory(src/domain)
add_subdirectory(src/engine/obs)
add_subdirectory(src/storage)
add_subdirectory(src/ui)
add_subdirectory(src/app)
add_subdirectory(tests/unit)
add_subdirectory(tests/engine)
add_subdirectory(tests/storage)
add_subdirectory(tools/engine_probe)
include(cmake/Package.cmake) # last: it packs what the others build
# Other targets (getup_domain, getup_obs, GetUp, tests) are added by the first
# vertical slice that uses them (PLAN.md section 1.1), not up front.
