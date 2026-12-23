import QtQuick
import QtQuick.Layouts

// Label on the left, control on the right. `warning` adds a line under both.
Item {
    id: row

    property string title
    property string description
    property string warning
    default property alias control: slot.data

    width: parent ? parent.width : 0
    implicitHeight: layout.implicitHeight + warningSlot.height

    Rectangle {
        // The first row of a card has nothing to be separated from.
        visible: row.y > 0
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

        readonly property bool isShown: row.warning.length > 0

        y: layout.implicitHeight
        width: parent.width
        height: isShown ? warningText.implicitHeight + 10 : 0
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
            x: 12
            width: 14
            height: 14
            name: "warning"
            color: Theme.warning
        }

        TextLabel {
            id: warningText

            // Keeps the last message while the line closes.
            property string shownText
            readonly property string wanted: row.warning
            onWantedChanged: {
                if (wanted.length > 0)
                    shownText = wanted
            }
            Component.onCompleted: shownText = wanted

            x: 32
            width: parent.width - 44
            text: shownText
            color: Theme.secondary
            font.pixelSize: Theme.textSmall
            wrapMode: Text.WordWrap
        }
    }
}
