import QtQuick
import QtQuick.Layouts

Column {
    id: root
    property string deviceName: ""
    property string address: ""
    property string detail: ""
    property string status: ""
    property color statusTone: status === "Connected" ? CyberTheme.green : status === "Idle" ? CyberTheme.violet : CyberTheme.muted
    property real fontScale: 1.0
    spacing: 8
    Text {
        objectName: "deviceName"
        width: parent.width
        text: root.deviceName
        textFormat: Text.PlainText
        color: CyberTheme.cyan
        font.family: CyberTheme.fontFamily
        font.pixelSize: 14 * root.fontScale
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }
    Text {
        objectName: "deviceAddress"
        width: parent.width
        text: root.address
        textFormat: Text.PlainText
        color: CyberTheme.text
        font.family: CyberTheme.fontFamily
        font.pixelSize: 12 * root.fontScale
        wrapMode: Text.Wrap
    }
    GridLayout {
        width: parent.width
        columns: root.width < 310 || root.fontScale > 1.15 ? 1 : 2
        rowSpacing: 7
        columnSpacing: 8
        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: root.detail
            textFormat: Text.PlainText
            color: CyberTheme.muted
            font.family: CyberTheme.fontFamily
            font.pixelSize: 12 * root.fontScale
            wrapMode: Text.Wrap
        }
        StatusBadge {
            objectName: "deviceStatus"
            text: root.status
            tone: root.statusTone
            fontScale: root.fontScale
        }
    }
}
