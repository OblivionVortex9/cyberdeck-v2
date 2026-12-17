import QtQuick

Rectangle {
    id: root
    property string text: ""
    property real fontScale: 1.0
    signal clicked()
    implicitWidth: caption.implicitWidth + 24
    implicitHeight: Math.max(30, caption.implicitHeight + 14)
    color: activeFocus || hover.hovered ? "#18323e" : "#0a1720"
    border.width: activeFocus ? 2 : 1
    border.color: CyberTheme.cyan
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: root.clicked()
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            root.clicked(); event.accepted = true;
        } else event.accepted = false;
    }
    HoverHandler { id: hover }
    TapHandler { onTapped: { root.forceActiveFocus(Qt.MouseFocusReason); root.clicked(); } }
    Text {
        id: caption
        anchors.centerIn: parent
        text: root.text
        textFormat: Text.PlainText
        color: CyberTheme.cyan
        font.family: CyberTheme.fontFamily
        font.pixelSize: 12 * root.fontScale
        font.weight: Font.DemiBold
    }
}
