import QtQuick
import AnglandSettings

SettingsPage {
    id: page

    readonly property bool isAutomatic: ConfigStore.zone === ConfigStore.zone_auto

    title: "Position"

    IslandPreview {
        showWindow: true
    }

    SettingsGroup {
        SettingRow {
            title: "Gap above the pill"

            NumberField {
                name: "Gap above the pill"
                from: ConfigStore.anchor_top_min
                to: ConfigStore.anchor_top_max
                value: ConfigStore.anchor_top
                suffix: "px"
                onCommitted: value => ConfigStore.anchor_top = value
            }
        }

        SettingRow {
            title: "Reserved space"
            description: page.isAutomatic ? "Same gap below the pill" : "Windows start below it"

            Segmented {
                name: "Reserved space"
                options: [{label: "Automatic", value: true}, {label: "Custom", value: false}]
                current: page.isAutomatic
                // A custom height starts at the lower edge of the pill.
                onPicked: value => ConfigStore.zone = value ? ConfigStore.zone_auto : ConfigStore.anchor_top + 38
            }
        }

        SettingRow {
            visible: !page.isAutomatic
            title: "Height"
            description: "From the top of the screen. Hyprland adds its window gap."

            NumberField {
                name: "Reserved height"
                from: 0
                to: 400
                value: Math.max(0, ConfigStore.zone)
                suffix: "px"
                onCommitted: value => ConfigStore.zone = value
            }
        }
    }

    SettingsGroup {
        SettingRow {
            title: "Show on all monitors"
            description: ConfigStore.all_monitors ? "" : "Only on the monitor that has the focus when Angland starts"

            ToggleSwitch {
                checked: ConfigStore.all_monitors
                Accessible.name: "Show on all monitors"
                onToggled: ConfigStore.all_monitors = checked
            }
        }

        SettingRow {
            visible: ConfigStore.all_monitors
            title: "Same on every monitor"
            description: ConfigStore.mirror_monitors ? "" : "The island is where you work; the others show the time"

            ToggleSwitch {
                checked: ConfigStore.mirror_monitors
                Accessible.name: "Same on every monitor"
                onToggled: ConfigStore.mirror_monitors = checked
            }
        }
    }
}
