import QtQuick
import QtQuick.Layouts

Item {
    id: root
    property string label: ""
    property string valueText: ""
    property color valueTone: CyberTheme.text
    property string badgeText: ""
    property color badgeTone: CyberTheme.green
    property real fontScale: 1.0
    property bool stacked: false
    property bool reserveStatusSpace: false
    readonly property bool vertical: stacked || width < 340 || fontScale > 1.15
    implicitHeight: layout.implicitHeight
    GridLayout {
        id: layout
        width: parent.width
        columns: root.vertical ? 1 : 2
        columnSpacing: 12
        rowSpacing: 5
        Text {
            objectName: "metricLabel"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: root.vertical ? root.width : root.width * 0.46
            Layout.alignment: Qt.AlignVCenter
            text: root.label
            textFormat: Text.PlainText
            color: CyberTheme.cyan
            font.family: CyberTheme.fontFamily
            font.pixelSize: 13 * root.fontScale
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: root.vertical ? root.width : root.width * 0.54
            spacing: 8
            Text {
                objectName: "metricValue"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.valueText
                textFormat: Text.PlainText
                color: root.valueTone
                font.family: CyberTheme.fontFamily
                font.pixelSize: 15 * root.fontScale
                font.weight: Font.DemiBold
                horizontalAlignment: root.vertical ? Text.AlignLeft : Text.AlignRight
                wrapMode: Text.Wrap
            }
            Item {
                implicitWidth: root.reserveStatusSpace ? 96 * root.fontScale : badge.implicitWidth
                implicitHeight: root.badgeText.length > 0 ? badge.implicitHeight : 0
                visible: root.reserveStatusSpace || root.badgeText.length > 0
                StatusBadge {
                    id: badge
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.badgeText
                    tone: root.badgeTone
                    fontScale: root.fontScale
                    visible: text.length > 0
                }
            }
        }
    }
}
