import QtQuick
import AnglandSettings

SettingsPage {
    id: page

    title: "Plugins"

    // The list is built anew at every change, which would take the focus from the switch that caused it.
    property var plugins: ConfigStore.plugins
    readonly property var places: [
        {key: "pill", label: "Beside the time"},
        {key: "glance", label: "In Glance"},
        {key: "tools", label: "With the tools"}
    ]

    function state(id, place) {
        const plugin = ConfigStore.plugins.find(p => p.id === id)
        return plugin ? plugin[place] : false
    }

    Repeater {
        model: page.plugins.length
        delegate: SettingsGroup {
            id: group
            required property int index
            readonly property var plugin: page.plugins[index]

            title: plugin.name
            footer: plugin.description

            Repeater {
                model: page.places
                delegate: SettingRow {
                    required property var modelData
                    title: modelData.label

                    ToggleSwitch {
                        checked: page.state(group.plugin.id, modelData.key)
                        Accessible.name: group.plugin.name + ", " + modelData.label
                        onToggled: ConfigStore.set_plugin(group.plugin.id, modelData.key, checked)
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: "Your own"
        footer: "A plugin is a small program and can do what you can. Switch on only what you trust; nothing runs before that."

        SettingRow {
            title: "Plugin folder"
            description: "Put a folder with a plugin.json in it. How to write one: docs/PLUGINS.md"

            PushButton {
                text: "Open"
                onClicked: ConfigStore.open_plugin_folder()
            }
        }
    }
}
