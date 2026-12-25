import QtQuick

// Rounded card that holds rows, with an optional title over it and an optional note under it.
Column {
    id: group

    property string title
    property string footer
    default property alias rows: rowColumn.data

    width: parent ? parent.width : 0
    spacing: 8

    TextLabel {
        x: 12
        visible: text.length > 0
        text: group.title
        font.weight: Font.DemiBold
    }

    Rectangle {
        width: parent.width
        height: rowColumn.height
        radius: Theme.radiusCard
        color: Theme.card
        border.width: 1
        border.color: Theme.outline

        Column {
            id: rowColumn
            width: parent.width
        }
    }

    TextLabel {
        x: 12
        width: parent.width - 24
        visible: text.length > 0
        text: group.footer
        color: Theme.secondary
        font.pixelSize: Theme.textSmall
        lineHeight: 1.15
        wrapMode: Text.WordWrap
    }
}
