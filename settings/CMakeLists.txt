find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2)

qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(angland_settings main.cpp)

set(ANGLAND_SETTINGS_QML
        qml/Main.qml
        qml/Theme.qml
        qml/IslandPage.qml
        qml/GeneralPage.qml
        qml/SettingsPage.qml
        qml/SettingsSection.qml
        qml/SettingRow.qml
        qml/Segmented.qml
        qml/ToggleSwitch.qml
        qml/FieldInput.qml
        qml/NumberField.qml
        qml/CustomItemsEditor.qml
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
        SOURCES config_store.hpp config_store.cpp
        RESOURCES fonts/Lora-Regular.ttf
)

target_include_directories(angland_settings PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(angland_settings PRIVATE ANGLAND_RESOURCE_DIR="${ANGLAND_INSTALL_RESOURCE_DIR}")
target_link_libraries(angland_settings PRIVATE Qt6::Quick Qt6::QuickControls2 angland_config angland_platform angland_wminfo_detect)

set_target_properties(angland_settings PROPERTIES OUTPUT_NAME angland-settings)
install(TARGETS angland_settings RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES angland-settings.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES angland-settings.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps)
