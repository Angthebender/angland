import QtQuick
import QtQuick.Controls.Basic

// Automatic, light or dark, each shown as a small window like in System Settings on a Mac.
Control {
    id: control

    property string current
    signal picked(string value)

    readonly property var options: [
        {label: "Automatic", value: "automatic"},
        {label: "Light", value: "light"},
        {label: "Dark", value: "dark"}
    ]
    readonly property int currentIndex: options.findIndex(option => option.value === current)

    function step(by) {
        const next = Math.max(0, Math.min(options.length - 1, currentIndex + by))
        if (next !== currentIndex)
            picked(options[next].value)
    }

    padding: 0
    opacity: enabled ? 1 : 0.4
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.Grouping
    Accessible.name: "Appearance"
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)

    contentItem: Row {
        spacing: 12

        Repeater {
            model: control.options

            Item {
                id: option

                required property int index
                required property var modelData
                readonly property bool isCurrent: index === control.currentIndex

                width: 76
                height: 72
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: isCurrent
                Accessible.onPressAction: control.picked(modelData.value)

                // Selection, with a gap to the picture.
                Rectangle {
                    x: -3
                    y: -3
                    width: 82
                    height: 56
                    radius: 10
                    color: "transparent"
                    border.width: 2
                    border.color: option.isCurrent ? Theme.accent : Theme.fillPressed
                    visible: option.isCurrent || mouse.containsMouse

                    FocusRing {
                        shown: option.isCurrent && control.visualFocus
                        parentRadius: parent.radius
                    }
                }

                MiniWindow {
                    isDark: option.modelData.value === "dark"
                }

                // Automatic: the right half is the dark one.
                Item {
                    visible: option.modelData.value === "automatic"
                    x: 38
                    width: 38
                    height: 50
                    clip: true

                    MiniWindow {
                        x: -38
                        isDark: true
                    }
                }

                TextLabel {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    text: option.modelData.label
                    font.pixelSize: Theme.textSmall
                    font.weight: option.isCurrent ? Font.DemiBold : Font.Medium
                    color: option.isCurrent ? Theme.text : Theme.secondary
                }

                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onPressed: control.forceActiveFocus(Qt.MouseFocusReason)
                    onClicked: {
                        if (!option.isCurrent)
                            control.picked(option.modelData.value)
                    }
                }
            }
        }
    }

    component MiniWindow: Rectangle {
        id: mini

        property bool isDark

        width: 76
        height: 50
        radius: 7
        color: isDark ? "#000000" : "#F3F3F5"
        border.width: 1
        border.color: isDark ? "#3A3A3C" : "#C9C9CE"

        Rectangle {
            x: 1
            y: 1
            width: 22
            height: parent.height - 2
            topLeftRadius: 6
            bottomLeftRadius: 6
            color: mini.isDark ? "#1C1C1E" : "#E2E2E6"
        }

        Column {
            x: 5
            y: 8
            spacing: 4

            Repeater {
                model: 3

                Rectangle {
                    required property int index
                    width: 14
                    height: 4
                    radius: 2
                    color: index === 0 ? "#0A84FF" : (mini.isDark ? "#48484A" : "#C3C3C8")
                }
            }
        }

        Rectangle {
            x: 28
            y: 8
            width: 42
            height: 34
            radius: 4
            color: mini.isDark ? "#1C1C1E" : "#FFFFFF"

            Column {
                x: 5
                y: 7
                spacing: 5

                Repeater {
                    model: [26, 32, 20]

                    Rectangle {
                        required property int modelData
                        width: modelData
                        height: 3
                        radius: 1.5
                        color: mini.isDark ? "#48484A" : "#D1D1D6"
                    }
                }
            }
        }
    }
}
