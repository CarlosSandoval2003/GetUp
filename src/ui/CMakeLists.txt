set_source_files_properties(qml/GetUp/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE QT_RESOURCE_ALIAS Theme.qml)
set_source_files_properties(qml/GetUp/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)
set_source_files_properties(qml/GetUp/GButton.qml PROPERTIES QT_RESOURCE_ALIAS GButton.qml)
set_source_files_properties(qml/GetUp/GField.qml PROPERTIES QT_RESOURCE_ALIAS GField.qml)
set_source_files_properties(qml/GetUp/GCombo.qml PROPERTIES QT_RESOURCE_ALIAS GCombo.qml)
set_source_files_properties(qml/GetUp/Inspector.qml PROPERTIES QT_RESOURCE_ALIAS Inspector.qml)
set_source_files_properties(qml/GetUp/PropertyEditor.qml PROPERTIES QT_RESOURCE_ALIAS PropertyEditor.qml)
set_source_files_properties(qml/GetUp/OutputPanel.qml PROPERTIES QT_RESOURCE_ALIAS OutputPanel.qml)
set_source_files_properties(qml/GetUp/ClipsPanel.qml PROPERTIES QT_RESOURCE_ALIAS ClipsPanel.qml)
set_source_files_properties(qml/GetUp/ConvertPanel.qml PROPERTIES QT_RESOURCE_ALIAS ConvertPanel.qml)
set_source_files_properties(qml/GetUp/AudioMeter.qml PROPERTIES QT_RESOURCE_ALIAS AudioMeter.qml)
set_source_files_properties(qml/GetUp/AudioStrip.qml PROPERTIES QT_RESOURCE_ALIAS AudioStrip.qml)
set_source_files_properties(qml/GetUp/AudioMixer.qml PROPERTIES QT_RESOURCE_ALIAS AudioMixer.qml)
set_source_files_properties(qml/GetUp/AudioPanel.qml PROPERTIES QT_RESOURCE_ALIAS AudioPanel.qml)
set_source_files_properties(qml/GetUp/StreamPanel.qml PROPERTIES QT_RESOURCE_ALIAS StreamPanel.qml)
set_source_files_properties(qml/GetUp/LibraryPanel.qml PROPERTIES QT_RESOURCE_ALIAS LibraryPanel.qml)
set_source_files_properties(qml/GetUp/VideoPanel.qml PROPERTIES QT_RESOURCE_ALIAS VideoPanel.qml)
set_source_files_properties(qml/GetUp/PicturePair.qml PROPERTIES QT_RESOURCE_ALIAS PicturePair.qml)
set_source_files_properties(qml/GetUp/GIcon.qml PROPERTIES QT_RESOURCE_ALIAS GIcon.qml)
set_source_files_properties(qml/GetUp/GCheck.qml PROPERTIES QT_RESOURCE_ALIAS GCheck.qml)
set_source_files_properties(qml/GetUp/GGlass.qml PROPERTIES QT_RESOURCE_ALIAS GGlass.qml)
set_source_files_properties(qml/GetUp/GSheet.qml PROPERTIES QT_RESOURCE_ALIAS GSheet.qml)
set_source_files_properties(qml/GetUp/GPanel.qml PROPERTIES QT_RESOURCE_ALIAS GPanel.qml)
set_source_files_properties(qml/GetUp/GFace.qml PROPERTIES QT_RESOURCE_ALIAS GFace.qml)
set_source_files_properties(qml/GetUp/GGroup.qml PROPERTIES QT_RESOURCE_ALIAS GGroup.qml)
set_source_files_properties(qml/GetUp/GSegments.qml PROPERTIES QT_RESOURCE_ALIAS GSegments.qml)
set_source_files_properties(qml/GetUp/AppearancePanel.qml PROPERTIES QT_RESOURCE_ALIAS AppearancePanel.qml)
set_source_files_properties(qml/GetUp/ShortcutsPanel.qml PROPERTIES QT_RESOURCE_ALIAS ShortcutsPanel.qml)
set_source_files_properties(qml/GetUp/FilterList.qml PROPERTIES QT_RESOURCE_ALIAS FilterList.qml)
set_source_files_properties(qml/GetUp/PaneHandle.qml PROPERTIES QT_RESOURCE_ALIAS PaneHandle.qml)
set_source_files_properties(qml/GetUp/CloseDialog.qml PROPERTIES QT_RESOURCE_ALIAS CloseDialog.qml)
set_source_files_properties(qml/GetUp/GDialog.qml PROPERTIES QT_RESOURCE_ALIAS GDialog.qml)
set_source_files_properties(qml/GetUp/GoLiveDialog.qml PROPERTIES QT_RESOURCE_ALIAS GoLiveDialog.qml)
set_source_files_properties(qml/GetUp/SettingsWindow.qml PROPERTIES QT_RESOURCE_ALIAS SettingsWindow.qml)
set_source_files_properties(qml/GetUp/SettingsPage.qml PROPERTIES QT_RESOURCE_ALIAS SettingsPage.qml)
set_source_files_properties(qml/GetUp/DevicesPanel.qml PROPERTIES QT_RESOURCE_ALIAS DevicesPanel.qml)
set_source_files_properties(qml/GetUp/AccessibilityPanel.qml PROPERTIES QT_RESOURCE_ALIAS AccessibilityPanel.qml)
set_source_files_properties(qml/GetUp/AdvancedPanel.qml PROPERTIES QT_RESOURCE_ALIAS AdvancedPanel.qml)
set_source_files_properties(qml/GetUp/GMenu.qml PROPERTIES QT_RESOURCE_ALIAS GMenu.qml)
set_source_files_properties(qml/GetUp/GMenuItem.qml PROPERTIES QT_RESOURCE_ALIAS GMenuItem.qml)
set_source_files_properties(qml/GetUp/StatsStrip.qml PROPERTIES QT_RESOURCE_ALIAS StatsStrip.qml)
set_source_files_properties(qml/GetUp/BrandLogo.qml PROPERTIES QT_RESOURCE_ALIAS BrandLogo.qml)
set_source_files_properties(qml/GetUp/SetupWindow.qml PROPERTIES QT_RESOURCE_ALIAS SetupWindow.qml)

qt_add_library(getup_ui STATIC)
qt_add_qml_module(
  getup_ui
  URI GetUp
  VERSION 1.0
  SOURCES PreviewHost.h PreviewHost.cpp
  QML_FILES qml/GetUp/Main.qml qml/GetUp/Theme.qml qml/GetUp/GButton.qml qml/GetUp/GField.qml qml/GetUp/GCombo.qml
            qml/GetUp/Inspector.qml qml/GetUp/PropertyEditor.qml qml/GetUp/OutputPanel.qml qml/GetUp/ClipsPanel.qml qml/GetUp/ConvertPanel.qml
            qml/GetUp/AudioMeter.qml qml/GetUp/AudioStrip.qml qml/GetUp/AudioMixer.qml qml/GetUp/AudioPanel.qml qml/GetUp/StreamPanel.qml qml/GetUp/LibraryPanel.qml qml/GetUp/VideoPanel.qml
            qml/GetUp/GIcon.qml qml/GetUp/GCheck.qml qml/GetUp/GGlass.qml qml/GetUp/GSheet.qml qml/GetUp/GPanel.qml qml/GetUp/GFace.qml qml/GetUp/GGroup.qml qml/GetUp/GSegments.qml qml/GetUp/GAlert.qml qml/GetUp/AppearancePanel.qml qml/GetUp/ShortcutsPanel.qml qml/GetUp/FilterList.qml
            qml/GetUp/PaneHandle.qml qml/GetUp/GDialog.qml qml/GetUp/CloseDialog.qml qml/GetUp/GoLiveDialog.qml qml/GetUp/SettingsWindow.qml qml/GetUp/SettingsPage.qml qml/GetUp/DevicesPanel.qml
            qml/GetUp/AccessibilityPanel.qml qml/GetUp/AdvancedPanel.qml qml/GetUp/GMenu.qml qml/GetUp/GMenuItem.qml qml/GetUp/StatsStrip.qml qml/GetUp/PicturePair.qml
            qml/GetUp/BrandLogo.qml qml/GetUp/SetupWindow.qml
  RESOURCES images/logo-word.png images/logo-star.png images/logo-glint.png # made by scripts/brand-images.py
)
qt_add_shaders(getup_ui getup_shaders PREFIX /qt/qml/GetUp FILES shaders/glass.frag shaders/face.vert shaders/face.frag)
target_link_libraries(getup_ui PUBLIC Qt6::Quick PRIVATE Qt6::QuickControls2)
target_include_directories(getup_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
