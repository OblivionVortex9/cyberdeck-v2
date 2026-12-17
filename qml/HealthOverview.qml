import QtQuick
import QtQuick.Layouts

Column {
    id: root
    required property QtObject networkModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    signal viewAllRequested(var opener)
    readonly property bool table: width >= 650 * fontScale
    spacing: 13
    Row {
        width: parent.width; spacing: 12
        visible: root.table
        Repeater {
            model: [qsTr("TARGET"), qsTr("LATENCY"), qsTr("LOSS (5m)"), qsTr("OUTAGES (1h)"), qsTr("LAST OK")]
            delegate: Text {
                required property int index
                required property string modelData
                width: (root.width - 48) * [0.30, 0.16, 0.12, 0.12, 0.30][index]
                text: modelData; textFormat: Text.PlainText
                color: CyberTheme.cyan; font.family: CyberTheme.fontFamily
                font.pixelSize: 11 * root.fontScale
            }
        }
    }
    Repeater {
        model: root.networkModel.health
        delegate: GridLayout {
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
            objectName: "health_" + itemKey
            width: parent.width
            columns: root.table ? 5 : 2
            columnSpacing: 12; rowSpacing: 8
            Column {
                Layout.preferredWidth: root.table ? (root.width - 48) * 0.30 : (root.width - 12) / 2
                Layout.fillWidth: true; Layout.minimumWidth: 0
                spacing: 4
                Text { width: parent.width; text: reading.displayName + " · " + (root.redactIdentity ? qsTr("Target hidden") : reading.target); textFormat: Text.PlainText; color: CyberTheme.text; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; elide: Text.ElideRight }
                Text { objectName: "healthStatus"; width: parent.width; text: reading.statusText; textFormat: Text.PlainText; color: reading.statusTone; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
            }
            Text {
                objectName: "latencyValue"
                Layout.preferredWidth: root.table ? (root.width - 48) * 0.16 : (root.width - 12) / 2
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: (root.table ? "" : qsTr("Latency  ")) + reading.latencyText
                textFormat: Text.PlainText; color: reading.latencyTone
                font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap
            }
            Text {
                objectName: "lossValue"
                Layout.preferredWidth: root.table ? (root.width - 48) * 0.12 : (root.width - 12) / 2
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: (root.table ? "" : qsTr("Loss  ")) + reading.lossText
                textFormat: Text.PlainText; color: reading.lossTone
                font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap
            }
            Text {
                Layout.preferredWidth: root.table ? (root.width - 48) * 0.12 : (root.width - 12) / 2
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: (root.table ? "" : qsTr("Outages  ")) + reading.disconnectsText
                textFormat: Text.PlainText; color: CyberTheme.text
                font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap
            }
            Text {
                Layout.preferredWidth: root.table ? (root.width - 48) * 0.30 : root.width
                Layout.columnSpan: root.table ? 1 : 2
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: (root.table ? "" : qsTr("Last OK  ")) + reading.lastSuccessText
                textFormat: Text.PlainText; color: CyberTheme.muted
                font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap
            }
        }
    }
    ActionButton {
        id: viewAllButton
        objectName: "healthViewAllButton"
        text: qsTr("CHECK DETAILS"); fontScale: root.fontScale
        onClicked: root.viewAllRequested(viewAllButton)
    }
}
