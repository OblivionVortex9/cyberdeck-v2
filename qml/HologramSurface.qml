import QtQuick

Item {
    id: root
    objectName: "hologramSurface"
    readonly property string treatment: "hologram"
    property color accent: CyberTheme.cyan
    property color baseColor: CyberTheme.panel
    property real baseOpacity: 0.48
    property real cornerCut: 12
    // Optional projection shape: a full-width top and a narrower lower edge.
    // Zero retains the clipped-corner frame used by the other panels.
    property real trapezoidInset: 0
    readonly property real resolvedTrapezoidInset: Math.max(0, Math.min(
        isFinite(trapezoidInset) ? trapezoidInset : 0, width / 3))
    property real fontScale: 1.0
    property real textureStrength: 1.0
    enabled: false
    focus: false
    activeFocusOnTab: false
    clip: true
    Accessible.ignored: true

    Canvas {
        id: texture
        objectName: "hologramTexture"
        anchors.fill: parent
        property color tint: root.accent
        property color foundation: root.baseColor
        property real foundationOpacity: root.baseOpacity
        property real cutSize: root.cornerCut
        property real lowerInset: root.resolvedTrapezoidInset
        property real scaleFactor: root.fontScale
        property real strengthFactor: root.textureStrength
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onTintChanged: requestPaint()
        onFoundationChanged: requestPaint()
        onFoundationOpacityChanged: requestPaint()
        onCutSizeChanged: requestPaint()
        onLowerInsetChanged: requestPaint()
        onScaleFactorChanged: requestPaint()
        onStrengthFactorChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d");
            ctx.reset();
            var w = width, h = height;
            if (w <= 0 || h <= 0) return;
            var scale = Math.max(0.5, Math.min(3, isFinite(scaleFactor) ? scaleFactor : 1));
            var cut = Math.max(0, Math.min(isFinite(cutSize) ? cutSize : 0, w / 3, h / 3));
            var alpha = Math.max(0, Math.min(1, isFinite(foundationOpacity) ? foundationOpacity : 0.48));
            var strength = Math.max(0, Math.min(1, isFinite(strengthFactor) ? strengthFactor : 1));
            ctx.beginPath();
            if (lowerInset > 0) {
                ctx.moveTo(0.5, 0.5); ctx.lineTo(w - 0.5, 0.5);
                ctx.lineTo(w - lowerInset, h - 0.5);
                ctx.lineTo(lowerInset, h - 0.5); ctx.closePath();
            } else {
                ctx.moveTo(0.5, 0.5); ctx.lineTo(w - cut, 0.5);
                ctx.lineTo(w - 0.5, cut); ctx.lineTo(w - 0.5, h - 0.5);
                ctx.lineTo(cut, h - 0.5); ctx.lineTo(0.5, h - cut); ctx.closePath();
            }
            ctx.save();
            ctx.clip();
            // Keep the existing flat base opacity. Fine interference bands and
            // edge falloff create depth without an opaque replacement plate.
            ctx.fillStyle = Qt.rgba(foundation.r, foundation.g, foundation.b, alpha);
            ctx.fillRect(0, 0, w, h);
            var pitch = Math.max(4, Math.round(8 * scale));
            for (var y = 3; y < h; y += pitch) {
                ctx.fillStyle = Qt.rgba(0, 3 / 255, 10 / 255, 0.13 * strength);
                ctx.fillRect(0, y, w, Math.max(1, Math.round(3 * scale)));
                ctx.fillStyle = Qt.rgba(tint.r, tint.g, tint.b, 0.012 * strength);
                ctx.fillRect(0, y + Math.max(1, Math.round(3 * scale)), w, 1);
            }
            // A quiet projected sheen stays beneath all labels and controls.
            var sheen = ctx.createLinearGradient(0, 0, 0, h);
            sheen.addColorStop(0, Qt.rgba(tint.r, tint.g, tint.b, 0.035 * strength));
            sheen.addColorStop(0.22, Qt.rgba(tint.r, tint.g, tint.b, 0.008 * strength));
            sheen.addColorStop(0.65, "transparent");
            sheen.addColorStop(1, Qt.rgba(0, 3 / 255, 10 / 255, 0.035 * strength));
            ctx.fillStyle = sheen; ctx.fillRect(0, 0, w, h);
            var edges = ctx.createLinearGradient(0, 0, w, 0);
            edges.addColorStop(0, Qt.rgba(0, 3 / 255, 10 / 255, 0.16 * strength));
            edges.addColorStop(0.09, "transparent");
            edges.addColorStop(0.91, "transparent");
            edges.addColorStop(1, Qt.rgba(0, 3 / 255, 10 / 255, 0.16 * strength));
            ctx.fillStyle = edges; ctx.fillRect(0, 0, w, h);
            // Registration marks live in the margins, away from the readings.
            ctx.strokeStyle = Qt.rgba(tint.r, tint.g, tint.b, 0.09 * strength);
            ctx.lineWidth = 1;
            ctx.beginPath();
            for (var tick = 26 * scale; tick < h - 16 * scale; tick += 48 * scale) {
                ctx.moveTo(3, tick); ctx.lineTo(7, tick);
                ctx.moveTo(w - 7, tick); ctx.lineTo(w - 3, tick);
            }
            ctx.stroke();
            ctx.restore();
        }
    }
}
