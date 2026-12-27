// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design

// Crop frame; the crop is kept in photo pixels, so it survives window resize
Item {
    id: crop
    property rect spot
    property size photo
    property bool turnedOn: false
    // Width to height, 0 = free
    property real ratio: 0
    property rect cutout
    property real option: 0
    readonly property real scaleFactor: photo.width > 0 ? spot.width / photo.width : 1
    readonly property real least: Math.min(16, photo.width, photo.height)
    readonly property int grab: 14
    visible: turnedOn
    activeFocusOnTab: visible
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Crop frame, %1 × %2").arg(Math.round(cutout.width)).arg(Math.round(cutout.height))

    function begin(p) {
        const w0 = photo.width, h0 = photo.height
        ratio = p
        let w = w0, h = h0
        if (p > 0) { w = Math.min(w0, h0 * p); h = w / p }
        cutout = Qt.rect((w0 - w) / 2, (h0 - h) / 2, w, h)
        turnedOn = true
        forceActiveFocus()
    }
    function clamp(a, x, b) { return Math.max(a, Math.min(x, b)) }
    // What is under the pointer: sides l, p, h, d, or the whole frame
    function zone(x, y) {
        const r = decoration, c = grab
        if (x < r.x - c || x > r.x + r.width + c || y < r.y - c || y > r.y + r.height + c) return ""
        // Handles must not fill the whole inside of a small frame
        const cx = Math.min(c, r.width / 3), cy = Math.min(c, r.height / 3)
        const z = (x < r.x + cx ? "l" : x > r.x + r.width - cx ? "p" : "") + (y < r.y + cy ? "h" : y > r.y + r.height - cy ? "d" : "")
        return z || "everything"
    }
    function shifted(s, z, dx, dy) {
        const W = photo.width, H = photo.height
        let l = s.x, t = s.y, r = s.x + s.width, b = s.y + s.height
        if (z === "everything") return Qt.rect(clamp(0, l + dx, W - s.width), clamp(0, t + dy, H - s.height), s.width, s.height)
        const vl = z.includes("l"), vp = z.includes("p"), vh = z.includes("h"), vd = z.includes("d")
        if (!ratio) {
            if (vl) l = clamp(0, l + dx, r - least)
            if (vp) r = clamp(l + least, r + dx, W)
            if (vh) t = clamp(0, t + dy, b - least)
            if (vd) b = clamp(t + least, b + dy, H)
            return Qt.rect(l, t, r - l, b - t)
        }
        // Fixed ratio: the opposite corner or side stays, the other size is computed
        const sx = (l + r) / 2, sy = (t + b) / 2
        const roomX = vl ? r : vp ? W - l : 2 * Math.min(sx, W - sx), roomY = vh ? b : vd ? H - t : 2 * Math.min(sy, H - sy)
        const wantedX = s.width + (vl ? -dx : vp ? dx : 0), wantedY = s.height + (vh ? -dy : vd ? dy : 0)
        let w = (vl || vp) && (vh || vd) ? Math.max(wantedX, wantedY * ratio) : vl || vp ? wantedX : wantedY * ratio
        w = Math.min(Math.max(w, least * Math.max(1, ratio)), roomX, roomY * ratio)
        const h = w / ratio
        return Qt.rect(vl ? r - w : vp ? l : sx - w / 2, vh ? b - h : vd ? t : sy - h / 2, w, h)
    }
    Keys.onPressed: u => {
        const k = Math.max(1, Math.round(4 / scaleFactor)), dx = u.key === Qt.Key_Left ? -k : u.key === Qt.Key_Right ? k : 0, dy = u.key === Qt.Key_Up ? -k : u.key === Qt.Key_Down ? k : 0
        if (!dx && !dy) return
        cutout = shifted(cutout, u.modifiers & Qt.ShiftModifier ? "pd" : "everything", dx, dy)
        u.accepted = true
    }

    readonly property color darkening: Qt.alpha(Tokens.shadow, 0.6)
    Rectangle { x: crop.spot.x; y: crop.spot.y; width: crop.spot.width; height: decoration.y - y; color: crop.darkening }
    Rectangle { x: crop.spot.x; y: decoration.y + decoration.height; width: crop.spot.width; height: crop.spot.y + crop.spot.height - y; color: crop.darkening }
    Rectangle { x: crop.spot.x; y: decoration.y; width: decoration.x - x; height: decoration.height; color: crop.darkening }
    Rectangle { x: decoration.x + decoration.width; y: decoration.y; width: crop.spot.x + crop.spot.width - x; height: decoration.height; color: crop.darkening }
    Rectangle {
        id: decoration
        x: crop.spot.x + crop.cutout.x * crop.scaleFactor; y: crop.spot.y + crop.cutout.y * crop.scaleFactor
        width: crop.cutout.width * crop.scaleFactor; height: crop.cutout.height * crop.scaleFactor
        color: "transparent"
        border { width: 1; color: Tokens.fillText }
        Repeater { model: 2; Rectangle { required property int index; x: Math.round(decoration.width * (index + 1) / 3); width: 1; height: decoration.height; color: Qt.alpha(Tokens.fillText, 0.35) } }
        Repeater { model: 2; Rectangle { required property int index; y: Math.round(decoration.height * (index + 1) / 3); height: 1; width: decoration.width; color: Qt.alpha(Tokens.fillText, 0.35) } }
        Repeater {
            model: [[0, 0], [1, 0], [0, 1], [1, 1], [0.5, 0], [0.5, 1], [0, 0.5], [1, 0.5]]
            Rectangle {
                required property var modelData
                readonly property bool corner: modelData[0] !== 0.5 && modelData[1] !== 0.5
                visible: corner || (modelData[0] === 0.5 ? decoration.width : decoration.height) > 72
                width: corner ? 12 : modelData[0] === 0.5 ? 20 : 6; height: corner ? 12 : modelData[0] === 0.5 ? 6 : 20
                x: modelData[0] * decoration.width - width / 2; y: modelData[1] * decoration.height - height / 2
                radius: Math.min(width, height) / 2
                color: Tokens.fillText
                border { width: 1; color: Qt.alpha(Tokens.shadow, 0.5) }
            }
        }
    }
    MouseArea {
        id: mouse
        property string co
        property point od
        property rect before
        readonly property string pod: pressed ? co : containsMouse ? crop.zone(mouseX, mouseY) : ""
        anchors.fill: parent
        hoverEnabled: true; preventStealing: true
        cursorShape: pod === "lh" || pod === "pd" ? Qt.SizeFDiagCursor : pod === "ph" || pod === "ld" ? Qt.SizeBDiagCursor : pod === "l" || pod === "p" ? Qt.SizeHorCursor : pod === "h" || pod === "d" ? Qt.SizeVerCursor : pod === "everything" ? Qt.SizeAllCursor : Qt.ArrowCursor
        onPressed: u => { co = crop.zone(u.x, u.y); od = Qt.point(u.x, u.y); before = crop.cutout }
        onPositionChanged: u => { if (pressed && co) crop.cutout = crop.shifted(before, co, (u.x - od.x) / crop.scaleFactor, (u.y - od.y) / crop.scaleFactor) }
        onWheel: u => u.accepted = true
    }
}
