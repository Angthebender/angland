find_package(Qt6 6.7 REQUIRED COMPONENTS Quick QuickControls2)

qt_standard_project_setup(REQUIRES 6.7)

qt_add_executable(angland_settings main.cpp
        keyboard.cpp
        ${PROJECT_SOURCE_DIR}/third_party/wayland/keyboard-shortcuts-inhibit-unstable-v1-protocol.c
)

set(ANGLAND_SETTINGS_QML
        qml/Main.qml
        qml/AboutPage.qml
        qml/AdvancedPage.qml
        qml/AppearancePage.qml
        qml/CalendarRow.qml
        qml/CalendarsPage.qml
        qml/ClockPage.qml
        qml/CustomItemsEditor.qml
        qml/CustomPage.qml
        qml/DeviceIcon.qml
        qml/DeviceRow.qml
        qml/DevicesPage.qml
        qml/FocusRing.qml
        qml/Glyph.qml
        qml/HexField.qml
        qml/IslandPreview.qml
        qml/KeyField.qml
        qml/KeybindsPage.qml
        qml/LineField.qml
        qml/NumberField.qml
        qml/NotificationsPage.qml
        qml/PercentSlider.qml
        qml/PluginsPage.qml
        qml/PositionPage.qml
        qml/PushButton.qml
        qml/Segmented.qml
        qml/SettingRow.qml
        qml/SettingsGroup.qml
        qml/SettingsPage.qml
        qml/Sidebar.qml
        qml/StatusBanner.qml
        qml/TextLabel.qml
        qml/Theme.qml
        qml/TintSwatches.qml
        qml/ToggleSwitch.qml
        qml/WeatherPage.qml
        qml/WindowThumbnails.qml
)

foreach(file IN LISTS ANGLAND_SETTINGS_QML)
    get_filename_component(name ${file} NAME)
    set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS ${name})
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(angland_settings
        URI AnglandSettings
        VERSION 1.0
        QML_FILES ${ANGLAND_SETTINGS_QML}
        SOURCES calendar_store.hpp calendar_store.cpp config_store.hpp config_store.cpp device_store.hpp device_store.cpp shortcut_store.hpp shortcut_store.cpp
                weather_store.hpp weather_store.cpp
        RESOURCES angland-settings.png
)

target_include_directories(angland_settings PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${WAYLAND_CLIENT_INCLUDE_DIRS})
target_include_directories(angland_settings SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/wayland)
target_compile_definitions(angland_settings PRIVATE
        ANGLAND_RESOURCE_DIR="${ANGLAND_INSTALL_RESOURCE_DIR}"
        ANGLAND_VERSION="${PROJECT_VERSION}"
)
target_link_libraries(angland_settings PRIVATE Qt6::Quick Qt6::QuickControls2 angland_config angland_platform angland_wminfo_detect
        angland_plugins angland_shortcuts angland_calendar angland_weather angland_device_kinds PkgConfig::XKBCOMMON ${WAYLAND_CLIENT_LIBRARIES})

set_target_properties(angland_settings PROPERTIES OUTPUT_NAME angland-settings)
install(TARGETS angland_settings RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES angland-settings.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES angland-settings.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps)
