import QtQuick
import AnglandSettings

SettingsPage {
    title: "Devices"

    SettingsGroup {
        SettingRow {
            title: "Show when a device connects"
            description: "The pill opens for a moment with its icon, its name and its battery"

            ToggleSwitch {
                checked: ConfigStore.device_alerts
                Accessible.name: "Show when a device connects"
                onToggled: ConfigStore.device_alerts = checked
            }
        }
    }

    SettingsGroup {
        footer: "A battery is shown only if the device reports one to this computer."

        SettingRow {
            visible: DeviceStore.devices.length === 0
            title: "No devices yet"
            description: ConfigStore.device_alerts ? "Connect one while Angland runs and it appears here."
                : "Turn this on and connect one."
        }

        Repeater {
            model: DeviceStore.devices

            DeviceRow {
                required property var modelData

                key: modelData.key
                name: modelData.name
                automaticIcon: modelData.icon
            }
        }
    }
}
