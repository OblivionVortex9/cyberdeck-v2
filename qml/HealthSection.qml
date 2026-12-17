import QtQuick
import QtQuick.Layouts

Column {
    id: root
    required property QtObject networkModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    spacing: 20
    Repeater {
        model: root.networkModel.health
        delegate: Column {
            id: reading
            required property string itemKey
            required property string displayName
            required property string target
            required property string statusText
            required property string statusTone
            required property string latencyText
            required property string latencyTone
            required property string lossText
            required property string lossTone
            required property string disconnectsText
            required property string lastSuccessText
            required property string detail
            objectName: "health_" + itemKey
            width: root.width
            spacing: 10
            RowLayout {
                width: parent.width
                spacing: 12
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: reading.displayName + " · " + (root.redactIdentity ? qsTr("Target hidden") : reading.target)
                    textFormat: Text.PlainText; color: CyberTheme.cyan
                    font.family: CyberTheme.fontFamily
                    font.pixelSize: 12 * root.fontScale; font.weight: Font.DemiBold; wrapMode: Text.Wrap
                }
                StatusBadge {
                    objectName: "healthStatus"
                    text: reading.statusText; tone: reading.statusTone; fontScale: root.fontScale
                }
            }
            GridLayout {
                width: parent.width
                columns: width >= 760 ? 4 : 2
                columnSpacing: 16
                rowSpacing: 16
                Column {
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 1
                    spacing: 5
                    Text { width: parent.width; text: qsTr("Latency"); textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
                    Text { objectName: "latencyValue"; width: parent.width; text: reading.latencyText; textFormat: Text.PlainText; color: reading.latencyTone; font.family: CyberTheme.fontFamily; font.pixelSize: 15 * root.fontScale; wrapMode: Text.Wrap }
                }
                Column {
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 1
                    spacing: 5
                    Text { width: parent.width; text: qsTr("Packet loss (5m)"); textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
                    Text { objectName: "lossValue"; width: parent.width; text: reading.lossText; textFormat: Text.PlainText; color: reading.lossTone; font.family: CyberTheme.fontFamily; font.pixelSize: 15 * root.fontScale; wrapMode: Text.Wrap }
                }
                MetricRow { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 1; label: qsTr("Disconnects (1h)"); valueText: reading.disconnectsText; stacked: true; fontScale: root.fontScale }
                MetricRow { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 1; label: qsTr("Last successful check"); valueText: reading.lastSuccessText; stacked: true; fontScale: root.fontScale }
            }
            Text {
                width: parent.width; text: reading.detail; textFormat: Text.PlainText
                color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 11 * root.fontScale; wrapMode: Text.Wrap
            }
        }
    }
    Text {
        width: parent.width
        text: qsTr("ICMP probes only. Blocked replies can make a reachable service appear unreachable. Packet/outage history starts with this app session. Interface entries describe local adapters, not remote VPN peer reachability.")
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
}
