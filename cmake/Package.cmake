# What a user gets (PLAN.md 13.1): the staged runtime without tests and symbols, plus Qt and the C++ runtime next to the program.
#   cmake --install out/windows-x64-release --config RelWithDebInfo --prefix <dir>      the folder
#   cpack --config out/windows-x64-release/CPackConfig.cmake -C RelWithDebInfo          artifacts/GetUp-<version>-windows-x64.zip and .exe
# scripts/verify-package.py checks the result against dependencies/runtime-manifest.json.
install(
  DIRECTORY "${GETUP_STAGE_DIR}/"
  DESTINATION .
  PATTERN "*.pdb" EXCLUDE
  PATTERN "*_tests.exe" EXCLUDE
  PATTERN "getup_engine_probe.exe" EXCLUDE
  REGEX "/stage/cache$" EXCLUDE # written by the tests
)

# No system files of this PC, no debugging plugins, and only the Basic style, the one that main.cpp sets.
set(_qt_deploy "${CMAKE_BINARY_DIR}/qt-deploy")
install(
  CODE
    "
file(REMOVE_RECURSE \"${_qt_deploy}\")
execute_process(
  COMMAND \"${GETUP_QT_ROOT}/bin/windeployqt.exe\" --release --qtpaths \"${GETUP_QT_ROOT}/bin/qtpaths.exe\" --qmldir \"${CMAKE_SOURCE_DIR}/src/ui/qml\" --dir \"${_qt_deploy}\"
          --no-translations --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw --no-compiler-runtime
          --skip-plugin-types qmltooling,generic,networkinformation,tls,iconengines --exclude-plugins qsvg,qgif
          \"${GETUP_STAGE_DIR}/bin/64bit/GetUp.exe\"
  OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
"
)
install(
  DIRECTORY "${_qt_deploy}/"
  DESTINATION bin/64bit
  PATTERN "icuuc.dll" EXCLUDE
  REGEX "/qt-deploy/.*(Fusion|Imagine|Material|Universal|FluentWinUI3|WindowsStyle|NativeStyle|/Controls/Windows|Particles|LocalStorage|VectorImage|XmlListModel|/tooling)" EXCLUDE
)

set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION bin/64bit)
include(InstallRequiredSystemLibraries)

set(CPACK_PACKAGE_VENDOR "GetUp")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Streaming and recording studio")
set(CPACK_PACKAGE_FILE_NAME "GetUp-${PROJECT_VERSION}-windows-x64")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_SOURCE_DIR}/artifacts")
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_GENERATOR ZIP)
# The installer, only with the pinned NSIS (dependencies/lock.json). The template is GetUp's own, see it for the reason.
find_program(GETUP_MAKENSIS makensis PATHS "${CMAKE_SOURCE_DIR}/dependencies/downloads/nsis-3.13/nsis-3.13" NO_DEFAULT_PATH)
if(GETUP_MAKENSIS)
  list(APPEND CPACK_GENERATOR NSIS)
  set(CPACK_NSIS_EXECUTABLE "${GETUP_MAKENSIS}")
  set(CPACK_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake/installer")
  set(CPACK_PACKAGE_INSTALL_DIRECTORY GetUp)
  set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY GetUp)
  file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/assets/brand/04-Windows/GetUp.ico" CPACK_NSIS_MUI_ICON)
  file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/cmake/installer/side.bmp" CPACK_NSIS_MUI_WELCOMEFINISHPAGE_BITMAP)
  set(CPACK_VERBATIM_VARIABLES ON) # those two have backslashes
endif()
include(CPack)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND) # serial: it opens the program
  add_test(NAME package_complete COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_SOURCE_DIR}/scripts/verify-package.py" "${CMAKE_BINARY_DIR}" --cmake ${CMAKE_COMMAND} --config $<CONFIG>)
  set_tests_properties(package_complete PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
endif()
