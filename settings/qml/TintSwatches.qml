import QtQuick
import QtQuick.Controls.Basic

// Row of dark colors that keep white text readable.
Control {
    id: control

    property string current
    signal picked(string color)

    readonly property var colors: [
        {name: "Black", value: "#000000"},
        {name: "Graphite", value: "#3A3A3C"},
        {name: "Navy", value: "#10264F"},
        {name: "Forest", value: "#123B28"},
        {name: "Plum", value: "#43184F"},
        {name: "Wine", value: "#54101F"},
        {name: "Cocoa", value: "#432A18"}
    ]
    readonly property int currentIndex: colors.findIndex(color => color.value === current)

    function step(by) {
        const next = Math.max(0, Math.min(colors.length - 1, currentIndex + by))
        if (next !== currentIndex)
            picked(colors[next].value)
    }

    opacity: enabled ? 1 : 0.4
    implicitWidth: contentItem.implicitWidth
    implicitHeight: 28
    padding: 0
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.Grouping
    Accessible.name: "Tint"
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)

    background: Item {
        FocusRing {
            shown: control.visualFocus
            parentRadius: 14
        }
    }

    contentItem: Row {
        spacing: 4
        Repeater {
            model: control.colors

            Item {
                id: swatch

                required property int index
                required property var modelData
                readonly property bool isCurrent: index === control.currentIndex

                width: 28
                height: 28
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.name
                Accessible.checked: isCurrent
                Accessible.onPressAction: control.picked(modelData.value)

                Rectangle {
                    anchors.centerIn: parent
                    width: 28
                    height: 28
                    radius: 14
                    color: "transparent"
                    border.width: 2
                    border.color: swatch.isCurrent ? Theme.accent : Theme.fillPressed
                    visible: swatch.isCurrent || mouse.containsMouse
                }

                Rectangle {
                    anchors.centerIn: parent
                    width: mouse.pressed ? 18 : 20
                    height: width
                    radius: width / 2
                    color: swatch.modelData.value
                    border.width: 1
                    border.color: Theme.isDark ? "#4DFFFFFF" : "#26000000"

                    Behavior on width {
                        NumberAnimation {
                            duration: Theme.durationFast
                        }
                    }
                }

                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onPressed: control.forceActiveFocus(Qt.MouseFocusReason)
                    onClicked: control.picked(swatch.modelData.value)
                }
            }
        }
    }
}
