qt_add_executable(GetUp main.cpp)
target_link_libraries(GetUp PRIVATE Qt6::Quick getup_ui getup_uiplugin getup_warnings)

# Smoke test: software scene graph + offscreen platform so it runs without a display or GPU.
add_test(NAME app_shell_smoke COMMAND GetUp --smoke)
set_tests_properties(
  app_shell_smoke
  PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${GETUP_QT_ROOT}/bin"
)
