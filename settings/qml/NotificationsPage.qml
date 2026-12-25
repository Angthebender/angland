import QtQuick
import AnglandSettings

SettingsPage {
    title: "Notifications"

    SettingsGroup {
        footer: "If another notification service is running, it keeps them and Angland waits until it ends. Nothing you are sent is stored."

        SettingRow {
            title: "Show notifications"
            description: "The pill opens for them, and Glance marks the workspace of the app"

            ToggleSwitch {
                checked: ConfigStore.notifications
                Accessible.name: "Show notifications"
                onToggled: ConfigStore.notifications = checked
            }
        }
    }
}
