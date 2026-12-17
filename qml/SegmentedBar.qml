import QtQuick

Item {
    id: root
    objectName: "usageTrack"
    property var value
    property color accent: CyberTheme.usageGreen
    property real fontScale: 1.0
    readonly property bool available: typeof value === "number" && isFinite(value) && value >= 0 && value <= 100
    readonly property int cellCount: 16
    readonly property int filledCells: CyberTheme.filledUsageCells(value)
    readonly property color glowColor: Qt.colorEqual(accent, CyberTheme.usageGreen) ? CyberTheme.green : accent
    implicitWidth: 240 * fontScale
    implicitHeight: 18 * fontScale
    clip: true

    function draw(canvas, filled) {
        var ctx = canvas.getContext("2d"); ctx.reset();
        var step = width / cellCount;
        var cellHeight = Math.min(8 * fontScale, height);
        var top = (height - cellHeight) / 2;
        var gap = Math.min(3 * fontScale, step / 4);
        var slant = Math.min(3 * fontScale, (step - gap) / 3);
        // Larger v1-style filled/hollow cells without requiring a particular
        // Linux font fallback. Bounded strokes supply a soft static glow;
        // no animated blur or per-reading Canvas repaint is needed.
        for (var cell = 0; cell < cellCount; ++cell) {
            var x = cell * step;
            ctx.beginPath();
            ctx.moveTo(x + slant, top);
            ctx.lineTo(x + step - gap, top);
            ctx.lineTo(x + step - gap - slant, top + cellHeight);
            ctx.lineTo(x, top + cellHeight);
            ctx.closePath();
            ctx.lineJoin = "round";
            ctx.strokeStyle = Qt.rgba(glowColor.r, glowColor.g, glowColor.b, 0.075);
            ctx.lineWidth = 8 * fontScale; ctx.stroke();
            ctx.strokeStyle = Qt.rgba(glowColor.r, glowColor.g, glowColor.b, 0.15);
            ctx.lineWidth = 5 * fontScale; ctx.stroke();
            ctx.strokeStyle = Qt.rgba(glowColor.r, glowColor.g, glowColor.b, 0.28);
            ctx.lineWidth = 2.5 * fontScale; ctx.stroke();
            ctx.strokeStyle = accent; ctx.fillStyle = accent;
            ctx.lineWidth = 0.9 * fontScale;
            if (filled) ctx.fill(); else ctx.stroke();
        }
    }
    Canvas {
        id: background
        anchors.fill: parent
        property color tint: root.accent
        property real scaleFactor: root.fontScale
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onTintChanged: requestPaint()
        onScaleFactorChanged: requestPaint()
        onPaint: root.draw(background, false)
    }
    Item {
        objectName: "usageFill"
        width: root.width * root.filledCells / root.cellCount
        height: parent.height
        visible: root.available
        clip: true
        Canvas {
            id: foreground
            width: root.width; height: root.height
            property color tint: root.accent
            property real scaleFactor: root.fontScale
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onTintChanged: requestPaint()
            onScaleFactorChanged: requestPaint()
            onPaint: root.draw(foreground, true)
        }
    }
}
