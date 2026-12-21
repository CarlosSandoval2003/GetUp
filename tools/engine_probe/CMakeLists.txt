add_executable(getup_engine_probe main.cpp)
target_link_libraries(getup_engine_probe PRIVATE getup::libobs getup_warnings)
target_compile_definitions(getup_engine_probe PRIVATE GETUP_OBS_EXPECTED_VERSION="${GETUP_OBS_EXPECTED_VERSION}")

# obs.dll must sit next to the exe, so the probe lives in the staged runtime root.
add_custom_command(
  TARGET getup_engine_probe
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${GETUP_STAGE_DIR}/bin/64bit"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:getup_engine_probe> "${GETUP_STAGE_DIR}/bin/64bit/"
)

add_test(NAME engine_probe_startup COMMAND "${GETUP_STAGE_DIR}/bin/64bit/getup_engine_probe.exe"
         WORKING_DIRECTORY "${GETUP_STAGE_DIR}/bin/64bit")
