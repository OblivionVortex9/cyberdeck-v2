import QtQuick
import QtQuick.Layouts

RowLayout {
    id: root
    property string label: ""
    property string valueText: ""
    property string statusText: ""
    property color statusTone: CyberTheme.muted
    property real fontScale: 1.0
    spacing: 8
    Text {
        Layout.fillWidth: true; Layout.minimumWidth: 36
        text: root.label; textFormat: Text.PlainText
        color: CyberTheme.cyan; font.family: CyberTheme.fontFamily
        font.pixelSize: 13 * root.fontScale
        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
    }
    Text {
        objectName: "metricValue"
        Layout.preferredWidth: (root.statusText.length > 0 ? 72 : 164) * root.fontScale
        text: root.valueText; textFormat: Text.PlainText
        color: CyberTheme.text; font.family: CyberTheme.fontFamily
        font.pixelSize: 13 * root.fontScale; horizontalAlignment: Text.AlignRight
    }
    Text {
        visible: root.statusText.length > 0
        Layout.preferredWidth: visible ? 84 * root.fontScale : 0
        text: root.statusText; textFormat: Text.PlainText
        color: root.statusTone; font.family: CyberTheme.fontFamily
        font.pixelSize: 12 * root.fontScale; font.weight: Font.DemiBold
        horizontalAlignment: Text.AlignRight; font.capitalization: Font.AllUppercase
    }
}
