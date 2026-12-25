import QtQuick
import AnglandSettings

SettingsPage {
    title: "Notifications"

    SettingsGroup {
        footer: "If another notification service is running, it keeps them and Angland waits until it ends. The last 50 stay in memory for you to read again, and never go to the disk."

        SettingRow {
            title: "Show notifications"
            description: "At the top right, and Glance marks the workspace of the app"

            ToggleSwitch {
                checked: ConfigStore.notifications
                Accessible.name: "Show notifications"
                onToggled: ConfigStore.notifications = checked
            }
        }
    }
}
