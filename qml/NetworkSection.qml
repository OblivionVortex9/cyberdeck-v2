import QtQuick

Column {
    id: root
    required property QtObject networkModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    spacing: 14
    Text {
        width: parent.width
        text: root.redactIdentity ? qsTr("Local adapter inventory") : root.networkModel.summary
        textFormat: Text.PlainText
        color: root.networkModel.stale ? "#ffd18c" : CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 12 * root.fontScale
        wrapMode: Text.Wrap
    }
    Repeater {
        id: devices
        model: root.networkModel.interfaces
        delegate: Column {
            id: interfaceRow
            required property string itemKey
            required property string displayName
            required property string addresses
            required property string detail
            required property string statusText
            required property string statusTone
            objectName: "networkDevice_" + itemKey
            width: root.width
            DeviceRow {
                width: parent.width
                deviceName: interfaceRow.displayName
                address: root.redactIdentity ? qsTr("Address hidden") : interfaceRow.addresses
                detail: interfaceRow.detail
                status: interfaceRow.statusText
                statusTone: interfaceRow.statusTone
                fontScale: root.fontScale
            }
        }
    }
    Text {
        visible: devices.count === 0
        width: parent.width
        text: qsTr("No current non-loopback interfaces reported.")
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
    Text {
        width: parent.width
        text: root.networkModel.lastUpdatedText
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
}
