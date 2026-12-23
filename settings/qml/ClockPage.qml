import QtQuick
import AnglandSettings

SettingsPage {
    title: "Clock"

    IslandPreview {}

    SettingsGroup {
        SettingRow {
            title: "24-hour time"

            ToggleSwitch {
                checked: ConfigStore.twenty_four_h
                Accessible.name: "24-hour time"
                onToggled: ConfigStore.twenty_four_h = checked
            }
        }
    }
}
