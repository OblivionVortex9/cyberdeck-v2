import QtQuick

Column {
    id: root
    objectName: "sensorSection"
    property var sensorModel
    property real fontScale: 1.0
    property bool detailsVisible: false
    spacing: 12
    Text {
        width: parent.width
        text: qsTr("THERMALS // FANS")
        textFormat: Text.PlainText
        color: CyberTheme.green
        font.family: CyberTheme.fontFamily
        font.pixelSize: 10 * root.fontScale
        font.weight: Font.DemiBold
        font.letterSpacing: 1.5
        wrapMode: Text.Wrap
    }
    Text {
        objectName: "sensorSummary"
        width: parent.width
        text: root.sensorModel ? root.sensorModel.summary : qsTr("Waiting for Linux sensors")
        textFormat: Text.PlainText
        color: root.sensorModel && root.sensorModel.stale ? "#ffd18c" : CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 12 * root.fontScale
        wrapMode: Text.Wrap
    }
    Text {
        width: parent.width
        text: qsTr("* Estimated guidance; show explanations for ranges and sources.")
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
    Rectangle {
        id: toggle
        objectName: "sensorDetailsToggle"
        width: Math.min(root.width, toggleCaption.implicitWidth + 24)
        height: toggleCaption.implicitHeight + 18
        radius: 0
        color: activeFocus ? "#2b0922" : CyberTheme.background
        border.color: activeFocus ? CyberTheme.magenta : CyberTheme.cyan
        border.width: activeFocus ? 2 : 1
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: toggleCaption.text
        Accessible.description: qsTr("Show or hide temperature status ranges and sensor sources.")
        function activate() { root.detailsVisible = !root.detailsVisible; }
        Accessible.onPressAction: activate()
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                activate(); event.accepted = true;
            } else event.accepted = false;
        }
        TapHandler {
            acceptedButtons: Qt.LeftButton
            onTapped: {
                toggle.forceActiveFocus(Qt.MouseFocusReason);
                toggle.activate();
            }
        }
        Text {
            id: toggleCaption
            x: 12; y: 9
            width: parent.width - 24
            text: root.detailsVisible ? qsTr("Hide status explanations") : qsTr("Show status explanations")
            textFormat: Text.PlainText
            color: toggle.activeFocus ? CyberTheme.text : CyberTheme.cyan
            font.family: CyberTheme.fontFamily
            font.pixelSize: 11 * root.fontScale
            wrapMode: Text.Wrap
        }
    }
    Repeater {
        model: root.sensorModel
        delegate: Column {
            id: row
            required property string itemKey
            required property string displayName
            required property string valueText
            required property bool available
            required property string detail
            required property string statusText
            required property string statusTone
            objectName: "sensor_" + itemKey
            width: root.width
            spacing: 7
            MetricRow {
                width: parent.width
                label: row.displayName
                valueText: row.valueText
                badgeText: row.statusText
                badgeTone: row.statusTone
                reserveStatusSpace: true
                fontScale: root.fontScale
            }
            Text {
                objectName: "sensorDetail_" + row.itemKey
                visible: root.detailsVisible
                width: parent.width
                text: row.detail
                textFormat: Text.PlainText
                color: CyberTheme.muted
                font.family: CyberTheme.fontFamily
                font.pixelSize: 11 * root.fontScale
                wrapMode: Text.Wrap
            }
        }
    }
    Text {
        objectName: "sensorLastUpdated"
        width: parent.width
        text: root.sensorModel ? root.sensorModel.lastUpdatedText : qsTr("Waiting for first sensor check")
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
}
