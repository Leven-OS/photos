// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design

Item {
    id: tile
    required property var photo
    property bool chosenItem: false
    property bool cursor: false
    property var addresses: [photo.address]
    readonly property string hintLabel: photo.label
    signal click(var u)
    signal openButton()
    signal rightClick(real x, real y)
    Accessible.role: Accessible.ListItem
    Accessible.name: photo.label
    Accessible.selected: chosenItem
    Accessible.onPressAction: openButton()
    Rectangle {
        anchors.fill: parent
        visible: picture.status !== Image.Ready
        color: Tokens.bar
        Character { visible: picture.status === Image.Error; anchors { centerIn: parent; verticalCenterOffset: -10 } name: "picture"; extent: 24; tint: Tokens.text2 }
        TextLabel { visible: picture.status === Image.Error; anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Tokens.space2 } styleName: "male"; text: tile.photo.label; elide: Text.ElideMiddle; horizontalAlignment: Text.AlignHCenter }
    }
    Image {
        id: picture
        readonly property int side: Math.round(tile.width * 1.5 * Screen.devicePixelRatio)
        anchors.fill: parent
        source: tile.photo.preview; asynchronous: true; fillMode: Image.PreserveAspectCrop; clip: true; mipmap: true
        sourceSize: Qt.size(side, side)
    }
    Rectangle { anchors.fill: parent; visible: mouse.containsMouse && !tile.chosenItem; color: Tokens.hover }
    Rectangle {
        anchors.fill: parent
        visible: tile.chosenItem || tile.cursor
        color: tile.chosenItem ? Qt.alpha(Tokens.accent, 0.18) : "transparent"
        border { width: Tokens.focusWidth + (tile.chosenItem ? 1 : 0); color: tile.chosenItem ? Tokens.text : Tokens.text }
    }
    Item { id: ghost; Drag.active: mouse.drag.active; Drag.dragType: Drag.Automatic; Drag.supportedActions: Qt.CopyAction; Drag.mimeData: ({ "text/uri-list": tile.addresses.map(a => a.toString()).join("\r\n") }) }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        drag.target: ghost
        readonly property bool tooltipPending: containsMouse && !pressed
        onTooltipPendingChanged: { const w = Window.window; if (w && w.tooltip) w.tooltip(tooltipPending ? tile : null) }
        onClicked: u => u.button === Qt.RightButton ? tile.rightClick(u.x, u.y) : tile.click(u)
        onDoubleClicked: u => { if (u.button === Qt.LeftButton) tile.openButton() }
    }
}
