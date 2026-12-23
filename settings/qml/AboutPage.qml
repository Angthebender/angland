import QtQuick
import AnglandSettings

SettingsPage {
    id: page

    readonly property string repository: "https://github.com/Angthebender/angland"

    title: "About"

    Column {
        width: parent.width
        spacing: 4

        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 88
            height: 88
            source: "angland-settings.png"
            sourceSize: Qt.size(352, 352)
            mipmap: true
        }

        TextLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Angland"
            font.pixelSize: Theme.textTitle
            font.weight: Font.DemiBold
        }

        TextLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Made by Norden Sherpa"
        }

        TextLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Version " + ConfigStore.version
            color: Theme.secondary
        }

        Item {
            width: 1
            height: 8
        }

        TextLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, 420)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            lineHeight: 1.25
            color: Theme.secondary
            text: "An Apple-like island for the Linux desktop, inspired by the Dynamic Island on the iPhone. "
                + "One small pill that opens when you need it and steps aside when you don’t.\n\n"
                + "I wanted to find out what Claude can do. This is what it got me."
        }
    }

    SettingsGroup {
        SettingRow {
            title: "GitHub"
            description: "Source code, news and help"

            PushButton {
                text: "Open"
                Accessible.name: "Open Angland on GitHub"
                onClicked: Qt.openUrlExternally(page.repository)
            }
        }

        SettingRow {
            title: "Built with Claude"
            description: "Claude Code by Anthropic"

            PushButton {
                text: "Open"
                Accessible.name: "Open the Claude Code website"
                onClicked: Qt.openUrlExternally("https://claude.com/claude-code")
            }
        }

        SettingRow {
            title: "Acknowledgements"
            description: "Open-source software in Angland"

            PushButton {
                text: "View"
                Accessible.name: "View the acknowledgements"
                onClicked: Qt.openUrlExternally(page.repository + "/blob/main/ACKNOWLEDGEMENTS.md")
            }
        }
    }
}
