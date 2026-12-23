import QtQuick
import QtQuick.Controls.Basic

// One choice out of a few. `current` may match no option; then nothing is selected.
Control {
    id: control

    // [{label, value}]
    property var options: []
    property var current
    property string name
    signal picked(var value)

    readonly property int currentIndex: options.findIndex(option => option.value === current)
    readonly property real segmentWidth: {
        let widest = 0
        for (let i = 0; i < segments.count; i++)
            widest = Math.max(widest, segments.itemAt(i)?.labelWidth ?? 0)
        return Math.ceil(widest) + 28
    }

    function step(by) {
        const next = currentIndex < 0 ? 0 : Math.max(0, Math.min(options.length - 1, currentIndex + by))
        if (next !== currentIndex)
            picked(options[next].value)
    }

    implicitWidth: segmentWidth * options.length + 4
    implicitHeight: 28
    padding: 2
    opacity: enabled ? 1 : 0.4
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.PageTabList
    Accessible.name: name
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)

    background: Rectangle {
        radius: 8
        color: Theme.fill

        FocusRing {
            shown: control.visualFocus
            parentRadius: parent.radius
        }
    }

    contentItem: Item {
        Rectangle {
            visible: control.currentIndex >= 0
            x: control.currentIndex * control.segmentWidth
            width: control.segmentWidth
            height: parent.height
            radius: Theme.radiusControl
            color: Theme.raised
            border.width: Theme.isDark ? 0 : 1
            border.color: Theme.outline

            Behavior on x {
                // Without this the thumb would slide in from the left after having been hidden.
                enabled: control.currentIndex >= 0
                NumberAnimation {
                    duration: Theme.durationNormal
                    easing.type: Easing.OutCubic
                }
            }
        }

        Repeater {
            id: segments

            model: control.options

            Item {
                id: segment

                required property int index
                required property var modelData
                readonly property real labelWidth: label.implicitWidth
                readonly property bool isCurrent: index === control.currentIndex

                x: index * control.segmentWidth
                width: control.segmentWidth
                height: parent.height
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.label
                Accessible.selected: isCurrent
                Accessible.onPressAction: control.picked(modelData.value)

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusControl
                    visible: !segment.isCurrent && mouse.containsMouse
                    color: mouse.pressed ? Theme.fillHover : Theme.fill
                }

                // Hairline between two segments that are both at rest.
                Rectangle {
                    visible: segment.index > 0 && !segment.isCurrent && segment.index - 1 !== control.currentIndex
                    anchors.verticalCenter: parent.verticalCenter
                    width: 1
                    height: 14
                    color: Theme.separator
                }

                TextLabel {
                    id: label
                    anchors.centerIn: parent
                    text: segment.modelData.label
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onPressed: control.forceActiveFocus(Qt.MouseFocusReason)
                    onClicked: {
                        if (!segment.isCurrent)
                            control.picked(segment.modelData.value)
                    }
                }
            }
        }
    }
}
