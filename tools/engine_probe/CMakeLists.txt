add_executable(getup_engine_probe main.cpp CaptureMatrix.cpp AudioProbe.cpp StreamProbe.cpp DualCanvas.cpp)
target_link_libraries(getup_engine_probe PRIVATE getup_obs getup_warnings psapi dbghelp crypt32)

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
  # E6: fade + swipe transitions, type change while on air: frames show real blends, audio keeps flowing.
  set(_fade "${CMAKE_BINARY_DIR}/fade-ctest.mkv")
  add_test(NAME fade_clean COMMAND ${CMAKE_COMMAND} -E rm -f "${_fade}")
  add_test(NAME fade_record COMMAND "${_probe}" --record-fixture "${_fade}" --fade)
  add_test(NAME fade_verify COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-fade.py" "${GETUP_FFMPEG_DIR}" "${_fade}")
  set_tests_properties(fade_clean PROPERTIES FIXTURES_SETUP fade_file)
  set_tests_properties(fade_record PROPERTIES FIXTURES_REQUIRED fade_file FIXTURES_SETUP fade_recorded SKIP_RETURN_CODE 77 TIMEOUT 60 RUN_SERIAL TRUE) # its sound has gaps when it shares the computer with other recordings
  set_tests_properties(fade_verify PROPERTIES FIXTURES_REQUIRED fade_recorded TIMEOUT 120)
  # E6: video and audio filters change what is recorded, and switching them off restores it.
  set(_filt "${CMAKE_BINARY_DIR}/filters-ctest.mkv")
  add_test(NAME filters_clean COMMAND ${CMAKE_COMMAND} -E rm -f "${_filt}")
  add_test(NAME filters_record COMMAND "${_probe}" --record-fixture "${_filt}" --filters)
  add_test(NAME filters_verify COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-filters.py" "${GETUP_FFMPEG_DIR}" "${_filt}")
  set_tests_properties(filters_clean PROPERTIES FIXTURES_SETUP filters_file)
  set_tests_properties(filters_record PROPERTIES FIXTURES_REQUIRED filters_file FIXTURES_SETUP filters_recorded SKIP_RETURN_CODE 77 TIMEOUT 60)
  set_tests_properties(filters_verify PROPERTIES FIXTURES_REQUIRED filters_recorded TIMEOUT 120)
  # E7: replay buffer keeps only the last 5 s, saves twice without stopping, files play in ffprobe.
  set(_rb "${CMAKE_BINARY_DIR}/replay-ctest")
  add_test(NAME replay_clean COMMAND ${CMAKE_COMMAND} -E remove_directory "${_rb}")
  add_test(NAME replay_record COMMAND "${_probe}" --record-fixture "${_rb}" --replay)
  add_test(NAME replay_verify COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-replay.py" "${GETUP_FFMPEG_DIR}" "${_rb}")
  set_tests_properties(replay_clean PROPERTIES FIXTURES_SETUP replay_dir)
  set_tests_properties(replay_record PROPERTIES FIXTURES_REQUIRED replay_dir FIXTURES_SETUP replay_recorded SKIP_RETURN_CODE 77 TIMEOUT 90)
  set_tests_properties(replay_verify PROPERTIES FIXTURES_REQUIRED replay_recorded TIMEOUT 120)
  # E8: multitrack recording and extra containers. Each strip goes to its own track; the file holds both, 20 dB apart.
  foreach(_c mkv fmp4 ts)
    set(_stem "${CMAKE_BINARY_DIR}/tracks-ctest-${_c}")
    set(_frag "")
    if(_c STREQUAL "fmp4")
      set(_frag "--fragmented")
    endif()
    add_test(NAME tracks_clean_${_c} COMMAND ${CMAKE_COMMAND} -E rm -f "${_stem}.mkv" "${_stem}.mp4" "${_stem}.ts")
    add_test(NAME tracks_record_${_c} COMMAND "${_probe}" --record-fixture "${_stem}" --tracks ${_c})
    add_test(NAME tracks_verify_${_c} COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-tracks.py" "${GETUP_FFMPEG_DIR}" "${CMAKE_BINARY_DIR}" "tracks-ctest-${_c}" ${_frag})
    set_tests_properties(tracks_clean_${_c} PROPERTIES FIXTURES_SETUP tracks_file_${_c})
    set_tests_properties(tracks_record_${_c} PROPERTIES FIXTURES_REQUIRED tracks_file_${_c} FIXTURES_SETUP tracks_recorded_${_c} SKIP_RETURN_CODE 77 TIMEOUT 60)
    set_tests_properties(tracks_verify_${_c} PROPERTIES FIXTURES_REQUIRED tracks_recorded_${_c} TIMEOUT 120)
  endforeach()
  # P08-02: a horizontal and a vertical canvas recorded at once from the same sources.
  set(_dual "${CMAKE_BINARY_DIR}/dual-ctest")
  add_test(NAME dual_clean COMMAND ${CMAKE_COMMAND} -E remove_directory "${_dual}")
  add_test(NAME dual_folder COMMAND ${CMAKE_COMMAND} -E make_directory "${_dual}")
  add_test(NAME dual_record COMMAND "${_probe}" --dual-canvas "${_dual}")
  add_test(NAME dual_verify COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-dual.py" "${GETUP_FFMPEG_DIR}" "${_dual}")
  set_tests_properties(dual_clean PROPERTIES FIXTURES_SETUP dual_empty)
  set_tests_properties(dual_folder PROPERTIES FIXTURES_REQUIRED dual_empty FIXTURES_SETUP dual_dir)
  set_tests_properties(dual_record PROPERTIES FIXTURES_REQUIRED dual_dir FIXTURES_SETUP dual_recorded SKIP_RETURN_CODE 77 TIMEOUT 90 RUN_SERIAL TRUE) # two encodings
  set_tests_properties(dual_verify PROPERTIES FIXTURES_REQUIRED dual_recorded TIMEOUT 120)
  # P03-05: the two-track MKV above copied to MP4 by the app's remux queue; tracks, damaged input, cancel, kill and rerun.
  add_test(NAME remux_mp4 COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-remux.py" "${GETUP_FFMPEG_DIR}" "${_probe}" "${CMAKE_BINARY_DIR}/tracks-ctest-mkv.mkv")
  set_tests_properties(remux_mp4 PROPERTIES FIXTURES_REQUIRED tracks_recorded_mkv TIMEOUT 120)
  # E8: the virtual camera output fills its shared-memory queue with the on-air frame (the DirectShow filter itself is not needed).
  add_test(NAME vcam_queue COMMAND "${_probe}" --vcam)
  set_tests_properties(vcam_queue PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60 RUN_SERIAL TRUE)
  add_test(NAME vcam_consumer COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-vcam.py" "${GETUP_FFMPEG_DIR}" "${_probe}")
  set_tests_properties(vcam_consumer PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120 RUN_SERIAL TRUE)
  # E2: the mixer path (strip -> track 1 -> Recorder): fader and mute change what is recorded.
  set(_audio "${CMAKE_BINARY_DIR}/audio-ctest.mkv")
  add_test(NAME audio_mixer_record COMMAND "${_probe}" --record-audio "${_audio}" --audio-mode tone --report "${CMAKE_BINARY_DIR}/audio-ctest.json")
  add_test(NAME audio_mixer_verify COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-audio.py" "${GETUP_FFMPEG_DIR}" "${_audio}" --mode tone)
  set_tests_properties(audio_mixer_record PROPERTIES FIXTURES_SETUP audio_recorded SKIP_RETURN_CODE 77 TIMEOUT 90)
  set_tests_properties(audio_mixer_verify PROPERTIES FIXTURES_REQUIRED audio_recorded TIMEOUT 120)
  # E3: real RTMP to a loopback ffmpeg listener (scripts/verify-stream.py); no outside network is touched.
  foreach(_sc basic reconnect delay multi srt)
    add_test(NAME stream_${_sc} COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-stream.py" "${GETUP_FFMPEG_DIR}" "${_probe}" --scenario ${_sc})
    set_tests_properties(stream_${_sc} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180 RUN_SERIAL TRUE)
  endforeach()
  # P04-03, P04-04: a real RTMP(S) server on loopback, the pinned MediaMTX (dependencies/lock.json). Without the download there is no test.
  find_program(GETUP_MEDIAMTX mediamtx PATHS "${CMAKE_SOURCE_DIR}/dependencies/downloads/mediamtx-1.23.0/bin" NO_DEFAULT_PATH)
  if(GETUP_MEDIAMTX)
    foreach(_sc server faults)
      add_test(NAME stream_${_sc} COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-stream.py" "${GETUP_FFMPEG_DIR}" "${_probe}" --scenario ${_sc} --mediamtx "${GETUP_MEDIAMTX}")
      set_tests_properties(stream_${_sc} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180 RUN_SERIAL TRUE)
    endforeach()
  endif()
  foreach(_sc app destinations together formats)
    add_test(NAME stream_${_sc} COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-stream.py" "${GETUP_FFMPEG_DIR}" "${_probe}" --scenario ${_sc} --app "${GETUP_STAGE_DIR}/bin/64bit/GetUp.exe")
  endforeach()
  set_tests_properties(stream_app stream_destinations stream_together stream_formats PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 RUN_SERIAL TRUE ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${GETUP_QT_ROOT}/bin;QT_FORCE_STDERR_LOGGING=set:1") # the key must not be in the Qt log either
endif()
