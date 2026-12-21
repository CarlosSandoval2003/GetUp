set_source_files_properties(qml/GetUp/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE QT_RESOURCE_ALIAS Theme.qml)
set_source_files_properties(qml/GetUp/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)

qt_add_library(getup_ui STATIC)
qt_add_qml_module(
  getup_ui
  URI GetUp
  VERSION 1.0
  QML_FILES qml/GetUp/Main.qml qml/GetUp/Theme.qml
)
target_link_libraries(getup_ui PRIVATE Qt6::Quick)
