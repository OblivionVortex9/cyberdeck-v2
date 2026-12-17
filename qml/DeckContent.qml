import QtQuick

Item {
    id: root
    objectName: "desktopMonitorContent"
    required property QtObject appModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    readonly property int panelColumns: dashboardGrid.columns
    readonly property bool fontResourceReady: CyberTheme.fontsReady
    readonly property string telemetryFontFamily: CyberTheme.fontFamily
    property string detailsKind: ""
    readonly property bool detailsOpen: detailsKind.length > 0
    property var detailsOpener: null
    width: 1440; height: 940

    function openDetails(kind, opener) {
        if (["hardware", "uplink", "workspace", "health"].indexOf(kind) < 0) return;
        detailsOpener = opener || null;
        detailsKind = kind;
        Qt.callLater(details.focusContent);
    }
    function closeDetails() {
        detailsKind = "";
        if (detailsOpener) detailsOpener.forceActiveFocus(Qt.OtherFocusReason);
        detailsOpener = null;
    }
    CircuitBackdrop { anchors.fill: parent }
    Flickable {
        id: dashboard
        objectName: "dashboardFlickable"
        enabled: !root.detailsOpen
        anchors.fill: parent
        anchors.margins: root.width < 600 ? 16 : 32
        clip: true; contentWidth: width
        contentHeight: dashboardGrid.implicitHeight
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        pixelAligned: true; focus: !root.detailsOpen; activeFocusOnTab: true
        Accessible.role: Accessible.Pane
        Accessible.name: qsTr("Desktop overview")
        Keys.onPressed: function(event) {
            var position = contentY, lineStep = 48 * root.fontScale;
            switch (event.key) {
            case Qt.Key_Up: position -= lineStep; break;
            case Qt.Key_Down: position += lineStep; break;
            case Qt.Key_PageUp: position -= Math.max(lineStep, height * 0.8); break;
            case Qt.Key_PageDown: position += Math.max(lineStep, height * 0.8); break;
            case Qt.Key_Home: position = 0; break;
            case Qt.Key_End: position = contentHeight - height; break;
            default: event.accepted = false; return;
            }
            contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height), position));
            event.accepted = true;
        }
        Item {
            id: dashboardGrid
            objectName: "dashboardGrid"
            width: dashboard.width
            readonly property int columns: width >= 1180 && root.fontScale <= 1.25 ? 3 : width >= 760 ? 2 : 1
            readonly property real gutter: columns === 3 ? 32 : 24
            readonly property real sideWidth: columns === 3 ? Math.min(420, Math.max(320, width * 0.225)) : columns === 2 ? (width - gutter) / 2 : width
            readonly property real middleWidth: columns === 3 ? width - 2 * sideWidth - 2 * gutter : width
            readonly property real sideTop: columns === 3 ? 0 : workspace.y + workspace.height + gutter
            readonly property real bottomY: Math.max(uplink.y + uplink.height, hardware.y + hardware.height) + gutter
            implicitHeight: Math.max(workspace.y + workspace.height, uplink.y + uplink.height,
                                     hardware.y + hardware.height, connection.y + connection.height)
            height: implicitHeight

            Item {
                id: workspace
                objectName: "workspacePanel"
                x: dashboardGrid.columns === 3 ? dashboardGrid.sideWidth + dashboardGrid.gutter : 0
                width: dashboardGrid.middleWidth
                height: welcome.implicitHeight + 40
                readonly property string headerShape: "inverted-trapezoid"
                readonly property real sideInset: Math.min(58 * root.fontScale, width * 0.10)
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Workspace greeting")
                HologramSurface {
                    id: welcomeSurface
                    anchors.fill: parent
                    accent: CyberTheme.cyan
                    baseOpacity: 0.48
                    trapezoidInset: workspace.sideInset
                    fontScale: root.fontScale
                }
                Canvas {
                    id: welcomeFrame
                    objectName: "workspaceTrapezoidFrame"
                    anchors.fill: parent
                    property real lowerInset: welcomeSurface.resolvedTrapezoidInset
                    property color frameColor: CyberTheme.cyan
                    enabled: false; focus: false; activeFocusOnTab: false
                    Accessible.ignored: true
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onLowerInsetChanged: requestPaint()
                    onFrameColorChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d");
                        ctx.reset();
                        if (width <= 0 || height <= 0) return;
                        ctx.beginPath();
                        ctx.moveTo(0.5, 0.5); ctx.lineTo(width - 0.5, 0.5);
                        ctx.lineTo(width - lowerInset, height - 0.5);
                        ctx.lineTo(lowerInset, height - 0.5); ctx.closePath();
                        // Match the panel rails without adding blur or animation.
                        ctx.strokeStyle = Qt.rgba(frameColor.r, frameColor.g, frameColor.b, 0.045);
                        ctx.lineWidth = 7; ctx.stroke();
                        ctx.strokeStyle = Qt.rgba(frameColor.r, frameColor.g, frameColor.b, 0.1);
                        ctx.lineWidth = 3; ctx.stroke();
                        ctx.strokeStyle = Qt.rgba(frameColor.r, frameColor.g, frameColor.b, 0.38);
                        ctx.lineWidth = 1; ctx.stroke();
                        ctx.strokeStyle = frameColor;
                        ctx.beginPath();
                        ctx.moveTo(0.5, 0.5); ctx.lineTo(Math.min(64, width / 4), 0.5);
                        ctx.moveTo(width - Math.min(64, width / 4), 0.5);
                        ctx.lineTo(width - 0.5, 0.5);
                        ctx.moveTo(lowerInset, height - 0.5);
                        ctx.lineTo(Math.min(width - lowerInset, lowerInset + 36), height - 0.5);
                        ctx.stroke();
                        ctx.strokeStyle = CyberTheme.magenta;
                        ctx.beginPath();
                        ctx.moveTo(width / 2 - 18, 0.5); ctx.lineTo(width / 2 + 18, 0.5);
                        ctx.stroke();
                    }
                }
                WorkspaceOverview {
                    id: welcome
                    objectName: "workspaceHeaderContent"
                    x: workspace.sideInset + 16; y: 20; z: 1
                    width: Math.max(0, parent.width - 2 * x); appModel: root.appModel
                    fontScale: root.fontScale; redactIdentity: root.redactIdentity
                    onViewAllRequested: function(opener) { root.openDetails("workspace", opener); }
                }
            }
            PanelCard {
                id: uplink
                objectName: "uplinkPanel"
                x: 0; y: dashboardGrid.sideTop
                width: dashboardGrid.sideWidth
                title: qsTr("UPLINK // NETWORK"); flat: true; fontScale: root.fontScale
                UplinkOverview {
                    id: networkOverview
                    width: parent.width; appModel: root.appModel
                    fontScale: root.fontScale; redactIdentity: root.redactIdentity
                    onViewAllRequested: function(opener) { root.openDetails("uplink", opener); }
                }
            }
            PanelCard {
                id: hardware
                objectName: "hardwarePanel"
                x: dashboardGrid.columns === 3 ? dashboardGrid.width - width : dashboardGrid.columns === 2 ? dashboardGrid.sideWidth + dashboardGrid.gutter : 0
                y: dashboardGrid.columns === 1 ? uplink.y + uplink.height + dashboardGrid.gutter : dashboardGrid.sideTop
                width: dashboardGrid.sideWidth
                title: qsTr("HARDWARE // SYSTEM"); flat: true; fontScale: root.fontScale
                HardwareOverview {
                    id: hardwareOverview
                    width: parent.width; appModel: root.appModel; fontScale: root.fontScale
                    onViewAllRequested: function(opener) { root.openDetails("hardware", opener); }
                }
            }
            PanelCard {
                id: connection
                objectName: "connectionHealthPanel"
                x: dashboardGrid.columns === 3 ? dashboardGrid.sideWidth + dashboardGrid.gutter : 0
                y: dashboardGrid.columns === 3 ? Math.max(workspace.height + dashboardGrid.gutter + 160,
                                                         dashboard.height - height)
                   : dashboardGrid.bottomY
                width: dashboardGrid.middleWidth
                title: qsTr("CONNECTION // HEALTH"); flat: true; accent: CyberTheme.cyan; fontScale: root.fontScale
                HealthOverview {
                    id: healthOverview
                    width: parent.width; networkModel: root.appModel.networkModel
                    fontScale: root.fontScale; redactIdentity: root.redactIdentity
                    onViewAllRequested: function(opener) { root.openDetails("health", opener); }
                }
            }
            Item {
                objectName: "desktopOpenSpace"
                x: workspace.x; y: workspace.height + dashboardGrid.gutter
                width: workspace.width
                height: dashboardGrid.columns === 3 ? Math.max(0, connection.y - y - dashboardGrid.gutter) : 0
                visible: dashboardGrid.columns === 3
            }
        }
    }
    Rectangle {
        anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
        anchors.margins: 8; width: 3; color: CyberTheme.line
        visible: dashboard.contentHeight > dashboard.height && !root.detailsOpen
        Rectangle {
            width: parent.width
            height: Math.min(parent.height, Math.max(24, parent.height * dashboard.height / dashboard.contentHeight))
            y: Math.max(0, Math.min(parent.height - height, dashboard.contentY / Math.max(1, dashboard.contentHeight - dashboard.height) * (parent.height - height)))
            color: CyberTheme.cyan
        }
    }
    Component { id: hardwareContent; HardwareDetails { width: parent.width; appModel: root.appModel; fontScale: root.fontScale } }
    Component { id: uplinkContent; UplinkDetails { width: parent.width; appModel: root.appModel; fontScale: root.fontScale; redactIdentity: root.redactIdentity } }
    Component { id: workspaceContent; WorkspaceSection { width: parent.width; workspaceModel: root.appModel.workspaceModel; fontScale: root.fontScale; redactIdentity: root.redactIdentity } }
    Component { id: healthContent; HealthSection { width: parent.width; networkModel: root.appModel.networkModel; fontScale: root.fontScale; redactIdentity: root.redactIdentity } }
    DetailsPane {
        id: details
        anchors.fill: parent; z: 100
        kind: root.detailsKind; fontScale: root.fontScale
        contentComponent: kind === "hardware" ? hardwareContent : kind === "uplink" ? uplinkContent : kind === "workspace" ? workspaceContent : healthContent
        onCloseRequested: root.closeDetails()
    }
}
