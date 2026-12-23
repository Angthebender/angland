import QtQuick
import QtQuick.Controls.Basic

// Number with a stepper: type it, press Up and Down, or click the arrows.
SpinBox {
    id: control

    property string suffix
    property string name
    signal committed(int value)

    implicitWidth: 104
    implicitHeight: Theme.controlHeight
    padding: 0
    // Keeps the number inside the field, clear of the arrows.
    rightPadding: 24
    editable: true
    opacity: enabled ? 1 : 0.4
    font.family: Theme.family
    font.pixelSize: Theme.textBody
    Accessible.name: name
    textFromValue: value => String(value)
    valueFromText: text => parseInt(text, 10) || 0
    onValueModified: committed(value)

    background: Rectangle {
        width: control.width - 24
        height: control.height
        radius: Theme.radiusControl
        color: Theme.field
        border.width: 1
        border.color: Theme.fieldOutline

        TextLabel {
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: control.suffix
            color: Theme.secondary

            readonly property real space: text.length > 0 ? width + 4 : 0
            onSpaceChanged: input.suffixSpace = space
            Component.onCompleted: input.suffixSpace = space
        }

        FocusRing {
            shown: input.activeFocus
        }
    }

    contentItem: TextInput {
        id: input

        property real suffixSpace

        leftPadding: 8
        rightPadding: 8 + suffixSpace
        text: control.displayText
        font: control.font
        color: Theme.text
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        horizontalAlignment: TextInput.AlignRight
        verticalAlignment: TextInput.AlignVCenter
        validator: control.validator
        inputMethodHints: Qt.ImhDigitsOnly
        selectByMouse: true
        clip: true
        onActiveFocusChanged: {
            if (activeFocus)
                selectAll()
            else
                deselect()
        }
    }

    up.indicator: StepperHalf {
        isUp: true
        isPressed: control.up.pressed
        isHovered: control.up.hovered
        enabled: control.value < control.to
    }

    down.indicator: StepperHalf {
        isUp: false
        isPressed: control.down.pressed
        isHovered: control.down.hovered
        enabled: control.value > control.from
    }

    component StepperHalf: Item {
        property bool isUp
        property bool isPressed
        property bool isHovered

        x: control.width - width
        y: isUp ? 0 : control.height / 2
        width: 18
        height: control.height / 2

        Rectangle {
            anchors.fill: parent
            topLeftRadius: parent.isUp ? Theme.radiusControl : 0
            topRightRadius: topLeftRadius
            bottomLeftRadius: parent.isUp ? 0 : Theme.radiusControl
            bottomRightRadius: bottomLeftRadius
            color: parent.isPressed ? Theme.fillPressed : (parent.isHovered ? Theme.fillHover : Theme.fill)
        }

        Glyph {
            anchors.centerIn: parent
            width: 10
            height: 10
            name: parent.isUp ? "up" : "down"
            strokeWidth: 2.6
            opacity: parent.enabled ? 1 : 0.35
        }
    }
}
