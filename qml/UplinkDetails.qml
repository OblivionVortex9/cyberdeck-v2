import QtQuick

Column {
    id: root
    required property QtObject appModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    spacing: 22
    Text { width: parent.width; text: qsTr("VPN CONNECTIONS & DEVICES"); color: CyberTheme.cyan; font.family: CyberTheme.fontFamily; font.pixelSize: 15 * root.fontScale; font.weight: Font.DemiBold; wrapMode: Text.Wrap }
    Text { width: parent.width; text: root.appModel.networkModel.vpn.summary; textFormat: Text.PlainText; color: CyberTheme.text; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap }
    Text { width: parent.width; text: root.appModel.networkModel.vpn.detail; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap }
    Repeater {
        model: root.appModel.networkModel.vpn
        delegate: Column {
            id: vpn
            required property string itemKey
            required property string displayName
            required property string addresses
            required property string provider
            required property string entryKind
            required property string statusText
            required property string statusTone
            required property string detail
            objectName: "vpnDevice_" + itemKey
            width: parent.width; spacing: 8
            DeviceRow {
                width: parent.width
                deviceName: root.redactIdentity ? qsTr("VPN device") : vpn.displayName
                address: root.redactIdentity ? qsTr("Address hidden") : vpn.addresses
                detail: vpn.provider + " · " + vpn.entryKind
                status: vpn.statusText; statusTone: vpn.statusTone; fontScale: root.fontScale
            }
            Text { width: parent.width; text: vpn.detail; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap }
        }
    }
    Text { width: parent.width; text: root.appModel.networkModel.vpn.lastUpdatedText; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    Text { width: parent.width; text: qsTr("LOCAL ADAPTERS"); color: CyberTheme.violet; font.family: CyberTheme.fontFamily; font.pixelSize: 15 * root.fontScale; font.weight: Font.DemiBold }
    NetworkSection { width: parent.width; networkModel: root.appModel.networkModel; fontScale: root.fontScale; redactIdentity: root.redactIdentity }
}
