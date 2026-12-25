import QtQuick
import AnglandSettings

SettingsPage {
    title: "Glance"

    SettingsGroup {
        footer: "Or drag the pill itself: left for Glance, right for the time."

        SettingRow {
            title: "Pill shows"
            description: ConfigStore.rests_on_glance ? "What you put in the pill below" : "The clock"

            Segmented {
                name: "Pill shows"
                options: [{label: "Time", value: false}, {label: "Glance", value: true}]
                current: ConfigStore.rests_on_glance
                onPicked: value => ConfigStore.rests_on_glance = value
            }
        }
    }

    CustomItemsEditor {}

    SettingsGroup {
        SettingRow {
            title: "Update every"

            NumberField {
                name: "Seconds between updates"
                from: ConfigStore.custom_interval_min
                to: ConfigStore.custom_interval_max
                value: ConfigStore.custom_interval
                suffix: "s"
                onCommitted: value => ConfigStore.custom_interval = value
            }
        }

        SettingRow {
            title: "Memory in"
            description: "A share of all there is, or how much is used"

            Segmented {
                name: "Memory in"
                options: [{label: "%", value: false}, {label: "GB", value: true}]
                current: ConfigStore.memory_in_bytes
                onPicked: value => ConfigStore.memory_in_bytes = value
            }
        }

        SettingRow {
            title: "Space between items"

            NumberField {
                name: "Space between items"
                from: ConfigStore.custom_gap_min
                to: ConfigStore.custom_gap_max
                value: ConfigStore.custom_gap
                suffix: "px"
                onCommitted: value => ConfigStore.custom_gap = value
            }
        }

        SettingRow {
            visible: ConfigStore.workspace_support !== 0
            title: "Workspaces shown"
            description: "At most, around the active one"

            NumberField {
                name: "Workspaces shown"
                from: ConfigStore.custom_workspaces_min
                to: ConfigStore.custom_workspaces_max
                value: ConfigStore.custom_workspaces
                onCommitted: value => ConfigStore.custom_workspaces = value
            }
        }
    }
}
