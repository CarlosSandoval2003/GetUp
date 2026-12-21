# Qt 6 SDK with Quick/QML (the obs-deps Qt6 has none; see docs/adr/0001).
# Default is the aqtinstall location documented in README; override with
# -DGETUP_QT_ROOT=... or CMakeUserPresets.json.
set(GETUP_QT_ROOT "$ENV{LOCALAPPDATA}/Qt/6.10.3/msvc2022_64" CACHE PATH "Qt SDK root (>= 6.8, MSVC x64)")
if(NOT EXISTS "${GETUP_QT_ROOT}/lib/cmake/Qt6/Qt6Config.cmake")
  message(FATAL_ERROR "Qt SDK not found at ${GETUP_QT_ROOT}. Install per README or set GETUP_QT_ROOT.")
endif()
list(PREPEND CMAKE_PREFIX_PATH "${GETUP_QT_ROOT}")
find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2 ShaderTools)
qt_standard_project_setup(REQUIRES 6.8)
