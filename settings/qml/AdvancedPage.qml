import QtQuick
import AnglandSettings

SettingsPage {
    id: page

    property bool isEditable: true

    title: "Advanced"

    SettingsGroup {
        enabled: page.isEditable

        SettingRow {
            title: "Limit frame rate"
            description: ConfigStore.fps > 0 ? "Saves power; motion looks less smooth" : "Follows the display"

            ToggleSwitch {
                checked: ConfigStore.fps > 0
                Accessible.name: "Limit frame rate"
                onToggled: ConfigStore.fps = checked ? 60 : 0
            }
        }

        SettingRow {
            visible: ConfigStore.fps > 0
            title: "Frames per second"

            NumberField {
                name: "Frames per second"
                from: 10
                to: 500
                stepSize: 10
                value: ConfigStore.fps
                suffix: "fps"
                onCommitted: value => ConfigStore.fps = value
            }
        }
    }

    SettingsGroup {
        SettingRow {
            id: fileRow

            property bool hasFailed

            title: "Settings file"
            description: ConfigStore.short_path
            warning: hasFailed ? "No app could open the file" : ""

            PushButton {
                text: "Open"
                Accessible.name: "Open settings file"
                onClicked: fileRow.hasFailed = !ConfigStore.open_file()
            }
        }
    }
}
