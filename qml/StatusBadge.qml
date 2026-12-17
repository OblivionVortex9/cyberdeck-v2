import QtQuick

Rectangle {
    id: root
    property string text: ""
    property color tone: CyberTheme.cyan
    property real fontScale: 1.0
    implicitWidth: Math.min(220 * fontScale, caption.implicitWidth + 16)
    implicitHeight: caption.implicitHeight + 6
    color: Qt.rgba(tone.r, tone.g, tone.b, 0.055)
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    Rectangle { x: 0; width: 1; height: parent.height; color: root.tone }
    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Qt.rgba(root.tone.r, root.tone.g, root.tone.b, 0.5) }
    Rectangle { width: 5; height: 1; color: root.tone }
    Rectangle { anchors.right: parent.right; anchors.bottom: parent.bottom; width: 5; height: 1; color: root.tone }
    Text {
        id: caption
        objectName: "badgeText"
        x: 8; y: 3
        width: root.width - 16
        text: root.text
        textFormat: Text.PlainText
        color: root.tone
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }
}
