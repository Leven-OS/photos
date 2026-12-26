// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design
import PhotosApp.Core

ToolbarRow {
    id: toolRow
    property bool isEditing: false
    signal overview()
    signal parentFolder()
    signal offset(int how_many)
    signal edit()
    signal openButton()
    signal wholeScreen()
    signal following(Item u)
    readonly property bool photo: !Photos.overview
    Row {
        id: toLeft
        anchors.verticalCenter: parent.verticalCenter
        IconButton { visible: toolRow.photo; character: "grid"; hintLabel: qsTr("Back to the overview"); onTapped: toolRow.overview() }
        IconButton { visible: toolRow.photo; character: "toLeft"; hintLabel: qsTr("Previous picture"); enabled: Photos.index > 0; onTapped: toolRow.offset(-1) }
        IconButton { visible: toolRow.photo; character: "toRight"; hintLabel: qsTr("Next picture"); enabled: Photos.index < Photos.count - 1; onTapped: toolRow.offset(1) }
        IconButton { visible: !toolRow.photo; character: "up"; hintLabel: qsTr("Up one folder"); enabled: Photos.folder !== "/"; onTapped: toolRow.parentFolder() }
    }
    TextLabel {
        readonly property int spot: 2 * Math.min(toolRow.width / 2 - toLeft.width, toolRow.width / 2 - toRight.width) - 2 * Tokens.space5
        anchors.centerIn: parent
        width: Math.min(implicitWidth, spot)
        styleName: "emphasis"; elide: Text.ElideMiddle
        text: toolRow.photo ? Photos.label : Photos.folderTitle
    }
    Row {
        id: toRight
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        IconButton { visible: toolRow.photo; character: "edit"; hintLabel: Photos.hasImage && !Photos.editable ? qsTr("Moving pictures and drawings can't be edited") : qsTr("Edit"); enabled: Photos.editable; chosen: toolRow.isEditing; onTapped: toolRow.edit() }
        IconButton { visible: toolRow.photo; character: "info"; hintLabel: qsTr("Details"); chosen: Photos.infoSidebar && !toolRow.isEditing; enabled: !toolRow.isEditing; onTapped: Photos.infoSidebar = !Photos.infoSidebar }
        IconButton { visible: toolRow.photo; character: "wholeScreen"; hintLabel: qsTr("Full screen"); onTapped: toolRow.wholeScreen() }
        IconButton { visible: !toolRow.photo; character: "folder"; hintLabel: qsTr("Open a picture"); onTapped: toolRow.openButton() }
        IconButton { id: dots; character: "following"; hintLabel: qsTr("More"); onTapped: toolRow.following(dots) }
    }
}
