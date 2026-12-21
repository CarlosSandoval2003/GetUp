add_executable(engine_tests engine_tests.cpp)
target_link_libraries(engine_tests PRIVATE getup_obs getup_warnings)

# obs.dll must sit next to the exe, so the test lives in the staged runtime root.
add_custom_command(
  TARGET engine_tests
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${GETUP_STAGE_DIR}/bin/64bit"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:engine_tests> "${GETUP_STAGE_DIR}/bin/64bit/"
)

add_test(NAME engine_failure_paths COMMAND "${GETUP_STAGE_DIR}/bin/64bit/engine_tests.exe" WORKING_DIRECTORY "${GETUP_STAGE_DIR}/bin/64bit")
set_tests_properties(engine_failure_paths PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

add_executable(studio_tests studio_tests.cpp)
target_link_libraries(studio_tests PRIVATE getup_obs getup_warnings ws2_32)
add_custom_command(
  TARGET studio_tests
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:studio_tests> "${GETUP_STAGE_DIR}/bin/64bit/"
)
add_test(NAME studio_scenes_preview COMMAND "${GETUP_STAGE_DIR}/bin/64bit/studio_tests.exe" WORKING_DIRECTORY "${GETUP_STAGE_DIR}/bin/64bit")
set_tests_properties(studio_scenes_preview PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
