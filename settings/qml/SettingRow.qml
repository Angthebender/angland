import QtQuick
import QtQuick.Layouts

// Label on the left, control on the right. `warning` adds a line under both, with a button if `warningAction` names one.
// `note` is a quieter line in the same place.
Item {
    id: row

    property string title
    property string description
    property string warning
    property string warningAction
    property string note
    // Room before the labels, for something of the row's own.
    property real inset: 0
    property bool separated: y > 0 // the first row of a card has nothing to be separated from
    signal warningActionTriggered
    default property alias control: slot.data

    width: parent ? parent.width : 0
    implicitHeight: layout.implicitHeight + warningSlot.height

    Rectangle {
        visible: row.separated
        x: 12
        width: parent.width - 24
        height: 1
        color: Theme.separator
    }

    RowLayout {
        id: layout

        x: 12
        width: parent.width - 24
        spacing: 16

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: 28
            Layout.leftMargin: row.inset
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            spacing: 2

            Item {
                Layout.fillHeight: true
            }

            TextLabel {
                Layout.fillWidth: true
                text: row.title
                elide: Text.ElideRight
            }

            TextLabel {
                Layout.fillWidth: true
                visible: text.length > 0
                text: row.description
                color: Theme.secondary
                font.pixelSize: Theme.textSmall
                lineHeight: 1.15
                wrapMode: Text.WordWrap
            }

            Item {
                Layout.fillHeight: true
            }
        }

        Item {
            id: slot
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: childrenRect.width
            implicitHeight: childrenRect.height
        }
    }

    Item {
        id: warningSlot

        readonly property bool isShown: row.warning.length > 0 || row.note.length > 0

        y: layout.implicitHeight
        width: parent.width
        height: isShown ? Math.max(warningText.implicitHeight, actionButton.visible ? actionButton.height : 0) + 10 : 0
        opacity: isShown ? 1 : 0
        clip: true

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

        Glyph {
            x: 12 + row.inset
            y: warningText.y + (warningText.lineCount > 1 ? 0 : (warningText.height - height) / 2)
            width: 14
            height: 14
            visible: row.warning.length > 0
            name: "warning"
            color: Theme.warning
        }

        TextLabel {
            id: warningText

            // Keeps the last message while the line closes.
            property string shownText
            readonly property string wanted: row.warning || row.note
            onWantedChanged: {
                if (wanted.length > 0)
                    shownText = wanted
            }
            Component.onCompleted: shownText = wanted

            x: (row.warning.length > 0 ? 32 : 12) + row.inset
            y: actionButton.visible ? Math.max(0, (actionButton.height - height) / 2) : 0
            width: parent.width - x - 12 - (actionButton.visible ? actionButton.width + 12 : 0)
            text: shownText
            color: Theme.secondary
            font.pixelSize: Theme.textSmall
            wrapMode: Text.WordWrap
        }

        PushButton {
            id: actionButton

            anchors.right: parent.right
            anchors.rightMargin: 12
            visible: row.warningAction.length > 0
            text: row.warningAction
            onClicked: row.warningActionTriggered()
        }
    }
}
