add_executable(getup_engine_probe main.cpp CaptureMatrix.cpp AudioProbe.cpp StreamProbe.cpp)
target_link_libraries(getup_engine_probe PRIVATE getup_obs getup_warnings psapi dbghelp)

# obs.dll must sit next to the exe, so the probe lives in the staged runtime root.
add_custom_command(
  TARGET getup_engine_probe
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${GETUP_STAGE_DIR}/bin/64bit"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:getup_engine_probe> "${GETUP_STAGE_DIR}/bin/64bit/"
)

set(_probe "${GETUP_STAGE_DIR}/bin/64bit/getup_engine_probe.exe")
add_test(NAME engine_probe_capabilities COMMAND "${_probe}" --capabilities --out "${CMAKE_BINARY_DIR}/capabilities.json")
set_tests_properties(engine_probe_capabilities PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)

# Real-media gate (G01): record the fixture, then verify content with the pinned ffmpeg.
# Needs -DGETUP_FFMPEG_DIR=<dir with ffmpeg.exe/ffprobe.exe> and Python with numpy; skipped from the build otherwise.
set(GETUP_FFMPEG_DIR "" CACHE PATH "Directory containing the pinned ffmpeg.exe and ffprobe.exe (dependencies/lock.json)")
find_package(Python3 COMPONENTS Interpreter QUIET)
if(GETUP_FFMPEG_DIR AND Python3_FOUND)
  set(_fixture "${CMAKE_BINARY_DIR}/fixture-ctest.mkv")
  add_test(NAME fixture_clean COMMAND ${CMAKE_COMMAND} -E rm -f "${_fixture}")
  add_test(NAME fixture_record COMMAND "${_probe}" --record-fixture "${_fixture}" --duration-seconds 5)
  add_test(NAME fixture_verify COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-fixture.py" "${GETUP_FFMPEG_DIR}" "${_fixture}" --duration 5)
  set_tests_properties(fixture_clean PROPERTIES FIXTURES_SETUP fixture_file)
  set_tests_properties(fixture_record PROPERTIES FIXTURES_REQUIRED fixture_file FIXTURES_SETUP fixture_recorded SKIP_RETURN_CODE 77 TIMEOUT 60)
  set_tests_properties(fixture_verify PROPERTIES FIXTURES_REQUIRED fixture_recorded TIMEOUT 120)
  # P02-05: record a Studio session with scene cuts, source add/delete while recording, then verify frames + audio.
  set(_switch "${CMAKE_BINARY_DIR}/switch-ctest.mkv")
  add_test(NAME switch_clean COMMAND ${CMAKE_COMMAND} -E rm -f "${_switch}")
  add_test(NAME switch_record COMMAND "${_probe}" --record-fixture "${_switch}" --switch)
  add_test(NAME switch_verify COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-switch.py" "${GETUP_FFMPEG_DIR}" "${_switch}")
  set_tests_properties(switch_clean PROPERTIES FIXTURES_SETUP switch_file)
  set_tests_properties(switch_record PROPERTIES FIXTURES_REQUIRED switch_file FIXTURES_SETUP switch_recorded SKIP_RETURN_CODE 77 TIMEOUT 60)
  set_tests_properties(switch_verify PROPERTIES FIXTURES_REQUIRED switch_recorded TIMEOUT 120)
  # E2: the mixer path (strip -> track 1 -> Recorder): fader and mute change what is recorded.
  set(_audio "${CMAKE_BINARY_DIR}/audio-ctest.mkv")
  add_test(NAME audio_mixer_record COMMAND "${_probe}" --record-audio "${_audio}" --audio-mode tone --report "${CMAKE_BINARY_DIR}/audio-ctest.json")
  add_test(NAME audio_mixer_verify COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-audio.py" "${GETUP_FFMPEG_DIR}" "${_audio}" --mode tone)
  set_tests_properties(audio_mixer_record PROPERTIES FIXTURES_SETUP audio_recorded SKIP_RETURN_CODE 77 TIMEOUT 90)
  set_tests_properties(audio_mixer_verify PROPERTIES FIXTURES_REQUIRED audio_recorded TIMEOUT 120)
  # E3: real RTMP to a loopback ffmpeg listener (scripts/verify-stream.py); no outside network is touched.
  foreach(_sc basic reconnect delay)
    add_test(NAME stream_${_sc} COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-stream.py" "${GETUP_FFMPEG_DIR}" "${_probe}" --scenario ${_sc})
    set_tests_properties(stream_${_sc} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180 RUN_SERIAL TRUE)
  endforeach()
  add_test(NAME stream_app COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-stream.py" "${GETUP_FFMPEG_DIR}" "${_probe}" --scenario app --app "${GETUP_STAGE_DIR}/bin/64bit/GetUp.exe")
  set_tests_properties(stream_app PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 RUN_SERIAL TRUE ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${GETUP_QT_ROOT}/bin")
endif()
