import QtQuick
import QtQuick.Layouts

Column {
    id: root
    required property QtObject appModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    signal viewAllRequested(var opener)
    spacing: 17
    Column {
        width: parent.width; spacing: 9
        Text { text: qsTr("LOCAL"); color: CyberTheme.violet; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; font.weight: Font.DemiBold }
        RowLayout {
            width: parent.width; spacing: 10
            Text {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: root.redactIdentity ? qsTr("This device") : root.appModel.workspaceModel.deviceAvailable ? root.appModel.workspaceModel.deviceName : qsTr("This device")
                textFormat: Text.PlainText; elide: Text.ElideRight
                color: CyberTheme.cyan; font.family: CyberTheme.fontFamily
                font.pixelSize: 15 * root.fontScale; font.weight: Font.DemiBold
            }
            Text { text: qsTr("LOCAL"); color: CyberTheme.cyan; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale }
        }
        Text {
            width: parent.width
            text: root.redactIdentity ? qsTr("Address hidden") : root.appModel.networkModel.primaryAddressText
            textFormat: Text.PlainText; elide: Text.ElideRight
            color: CyberTheme.text; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale
        }
    }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    Column {
        width: parent.width; spacing: 14
        Text { text: qsTr("VPN"); color: CyberTheme.violet; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; font.weight: Font.DemiBold }
        Text {
            width: parent.width; text: root.appModel.networkModel.vpn.summary
            textFormat: Text.PlainText; color: CyberTheme.muted
            font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap
        }
        Repeater {
            model: root.appModel.vpnPreviewModel
            delegate: Column {
                id: device
                required property string itemKey
                required property string displayName
                required property string addresses
                required property string provider
                required property string entryKind
                required property string statusText
                required property string statusTone
                objectName: "previewVpn_" + itemKey
                width: parent.width; spacing: 5
                RowLayout {
                    width: parent.width; spacing: 8
                    Text {
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: root.redactIdentity ? (device.entryKind === "self" ? qsTr("This VPN device") : qsTr("VPN device")) : device.displayName
                        textFormat: Text.PlainText; elide: Text.ElideRight
                        color: CyberTheme.cyan; font.family: CyberTheme.fontFamily
                        font.pixelSize: 14 * root.fontScale; font.weight: Font.DemiBold
                    }
                    Text {
                        text: device.statusText; textFormat: Text.PlainText
                        color: device.statusTone; font.family: CyberTheme.fontFamily
                        font.pixelSize: 12 * root.fontScale; font.capitalization: Font.AllUppercase
                    }
                }
                Text {
                    width: parent.width
                    text: (root.redactIdentity ? qsTr("Address hidden") : device.addresses.split(" · ")[0]) + " · " + device.provider
                    textFormat: Text.PlainText; elide: Text.ElideRight
                    color: CyberTheme.text; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale
                }
            }
        }
    }
    ActionButton {
        id: viewAllButton
        objectName: "uplinkViewAllButton"
        text: root.appModel.vpnPreviewModel.totalCount > root.appModel.vpnPreviewModel.count
            ? qsTr("VIEW ALL (+%1)").arg(root.appModel.vpnPreviewModel.totalCount - root.appModel.vpnPreviewModel.count) : qsTr("VIEW ALL")
        fontScale: root.fontScale
        onClicked: root.viewAllRequested(viewAllButton)
    }
}
