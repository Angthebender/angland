import QtQuick
import AnglandSettings

SettingsPage {
    title: "Custom Page"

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
