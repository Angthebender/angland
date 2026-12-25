import QtQuick
import AnglandSettings

// A device with its icon; "Change" opens all icons under it.
Column {
    id: row

    property string key
    property string name
    property string automaticIcon
    readonly property string chosenIcon: ConfigStore.device_icons[key] ?? ""
    readonly property string icon: chosenIcon || automaticIcon
    property bool isOpen

    function labelOf(name) {
        return DeviceStore.icons.find(entry => entry.icon === name)?.label ?? ""
    }

    width: parent ? parent.width : 0

    Item {
        width: parent.width
        height: head.height

        SettingRow {
            id: head

            title: row.name
            description: row.labelOf(row.icon) + (row.chosenIcon ? ", chosen by you" : "")
            inset: 34
            separated: row.y > 0

            PushButton {
                width: 72
                text: row.isOpen ? "Done" : "Change"
                Accessible.name: (row.isOpen ? "Close the icons for " : "Change the icon of ") + row.name
                onClicked: row.isOpen = !row.isOpen
            }
        }

        DeviceIcon {
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            name: row.icon
        }
    }

    Item {
        width: parent.width
        height: row.isOpen ? choices.height + 12 : 0
        visible: height > 0
        clip: true

        Behavior on height {
            NumberAnimation {
                duration: Theme.durationNormal
                easing.type: Easing.OutCubic
            }
        }

        Flow {
            id: choices

            x: 12
            width: parent.width - 24
            spacing: 5 // all of them fit into one line of a full column

            Repeater {
                model: DeviceStore.icons

                Rectangle {
                    id: choice

                    required property var modelData
                    readonly property bool isCurrent: modelData.icon === row.icon

                    function pick() {
                        ConfigStore.set_device_icon(row.key, modelData.icon === row.automaticIcon ? "" : modelData.icon)
                    }

                    width: 36
                    height: 36
                    radius: 8
                    color: isCurrent ? Theme.accent
                        : (mouse.pressed ? Theme.fillPressed : (mouse.containsMouse ? Theme.fillHover : Theme.fill))
                    activeFocusOnTab: true
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: isCurrent
                    Accessible.onPressAction: pick()
                    Keys.onSpacePressed: pick()
                    Keys.onReturnPressed: pick()

                    DeviceIcon {
                        anchors.centerIn: parent
                        name: choice.modelData.icon
                        color: choice.isCurrent ? Theme.accentText : Theme.text
                    }

                    FocusRing {
                        shown: choice.activeFocus
                        parentRadius: choice.radius
                    }

                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: choice.pick()
                    }
                }
            }
        }
    }
}
