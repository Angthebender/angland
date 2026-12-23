import QtQuick
import AnglandSettings

// A connected calendar. Its name opens what can be changed about it.
Column {
    id: row

    required property var entry
    property bool isOpen
    signal toggled

    width: parent ? parent.width : 0

    SettingRow {
        id: main

        readonly property bool isFirst: row.y === 0

        separated: !isFirst
        inset: 24
        title: row.entry.name
        description: row.entry.status
        warning: row.entry.problem

        // The color, before the name.
        Rectangle {
            parent: main
            x: 14
            y: 18 - height / 2 // beside the name
            width: 12
            height: 12
            radius: 6
            color: row.entry.color
            opacity: row.entry.is_enabled ? 1 : 0.4
            border.width: 1
            border.color: Theme.outline
        }

        Row {
            spacing: 12

            PushButton {
                anchors.verticalCenter: parent.verticalCenter
                text: row.isOpen ? "Done" : "Edit"
                Accessible.name: text + " " + row.entry.name
                onClicked: row.toggled()
            }

            ToggleSwitch {
                anchors.verticalCenter: parent.verticalCenter
                checked: row.entry.is_enabled
                Accessible.name: "Show " + row.entry.name
                onToggled: {
                    CalendarStore.set_enabled(row.entry.id, checked)
                    checked = Qt.binding(() => row.entry.is_enabled)
                }
            }
        }
    }

    Item {
        width: parent.width
        height: row.isOpen ? editor.height + 12 : 0
        opacity: row.isOpen ? 1 : 0
        visible: height > 0
        clip: height < editor.height + 12

        Behavior on height {
            NumberAnimation {
                duration: Theme.durationNormal
                easing.type: Easing.OutCubic
            }
        }
        Behavior on opacity {
            NumberAnimation {
                duration: Theme.durationNormal
            }
        }

        Item {
            id: editor

            x: 36
            y: 4
            width: parent.width - x - 12
            height: 28

            LineField {
                id: nameField

                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(110, parent.width - swatches.width - removeButton.width - 32)
                value: row.entry.name
                maximumLength: 60
                Accessible.name: "Name"
                onEdited: text => CalendarStore.set_name(row.entry.id, text)
                onEditingFinished: finish()
            }

            TintSwatches {
                id: swatches

                anchors.right: removeButton.left
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                compact: true
                name: "Color"
                colors: CalendarStore.colors.map((value, index) => ({
                    name: ["Blue", "Green", "Orange", "Purple", "Red", "Light Blue", "Yellow", "Brown"][index] ?? value,
                    value: value
                }))
                current: row.entry.color
                onPicked: color => CalendarStore.set_color(row.entry.id, color)
            }

            PushButton {
                id: removeButton

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: "Remove"
                isDestructive: true
                Accessible.name: "Remove " + row.entry.name
                onClicked: CalendarStore.remove(row.entry.id)
            }
        }
    }
}
