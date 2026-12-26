# WIN32: no console window; closing that window would end GetUp in the middle of a recording.
qt_add_executable(GetUp WIN32 main.cpp StudioController.cpp StudioPersistence.cpp StudioPreviewEdit.cpp StudioHotkeys.cpp StudioReport.cpp GlobalHotkeys.cpp GlobalHotkeys.h Projector.cpp Projector.h StudioController.h GetUp.rc)
target_compile_definitions(GetUp PRIVATE GETUP_VERSION="${PROJECT_VERSION}")
target_link_libraries(GetUp PRIVATE Qt6::Quick Qt6::QuickControls2 getup_ui getup_uiplugin getup_obs getup_storage getup_warnings dwmapi)

# obs.dll must sit next to the exe, so the app runs from the staged runtime root (like the probe and tests).
add_custom_command(
  TARGET GetUp
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${GETUP_STAGE_DIR}/bin/64bit"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:GetUp> "${GETUP_STAGE_DIR}/bin/64bit/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/camera-off.png" "${GETUP_STAGE_DIR}/core/win-dshow/data/placeholder.png" # OBS's has its logo
  COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${CMAKE_SOURCE_DIR}/licenses" "${GETUP_STAGE_DIR}/licenses"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/LICENSE" "${GETUP_STAGE_DIR}/licenses/LICENSE.txt"
)
set(_app_env "PATH=path_list_prepend:${GETUP_QT_ROOT}/bin" "QT_FORCE_STDERR_LOGGING=set:1") # without a console Qt would log to the debugger only

# Smoke test: software scene graph + offscreen platform so it runs without a display or GPU. No engine.
add_test(NAME app_shell_smoke COMMAND "${GETUP_STAGE_DIR}/bin/64bit/GetUp.exe" --smoke WORKING_DIRECTORY "${GETUP_STAGE_DIR}/bin/64bit")
set_tests_properties(
  app_shell_smoke
  PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    ENVIRONMENT_MODIFICATION "${_app_env}"
)

# Serial: these tests press real keys and need the focus. Do not run a second ctest next to them either.
# Real window + real engine + native preview (needs a desktop session and a D3D11 GPU; SKIP otherwise).
add_test(NAME app_preview_selftest COMMAND "${GETUP_STAGE_DIR}/bin/64bit/GetUp.exe" --selftest WORKING_DIRECTORY "${GETUP_STAGE_DIR}/bin/64bit")
set_tests_properties(app_preview_selftest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 240 RUN_SERIAL TRUE ENVIRONMENT_MODIFICATION "${_app_env}")

# E4: edits survive a crash and a normal restart (scripts/verify-persist.py runs three real launches on a private data folder).
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
  add_test(NAME theme_contrast COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-theme.py")
  add_test(NAME persist_restart COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-persist.py" "${GETUP_STAGE_DIR}/bin/64bit/GetUp.exe" ${GETUP_FFMPEG_DIR})
  set_tests_properties(persist_restart PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 420 RUN_SERIAL TRUE ENVIRONMENT_MODIFICATION "${_app_env}")
  if(GETUP_FFMPEG_DIR) # P03-08: record, replay, close, restart, restore, Windows logoff; the files are read back
    add_test(NAME session_restart COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-session.py" "${GETUP_FFMPEG_DIR}" "${GETUP_STAGE_DIR}/bin/64bit/GetUp.exe")
    set_tests_properties(session_restart PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180 RUN_SERIAL TRUE ENVIRONMENT_MODIFICATION "${_app_env}")
  endif()
endif()
