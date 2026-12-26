// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design
import PhotosApp.Core

Rectangle {
    id: overview
    property var chosen: []
    property int cursor: -1
    property int anchor: -1
    property bool byKeyboard: false
    // The same as URLs: indexes point to other photos after a folder change
    property var chosenAddresses: []
    property url cursorAddress
    property url revealed
    onChosenChanged: chosenAddresses = chosen.map(i => Photos.photoAddress(i))
    onCursorChanged: cursorAddress = Photos.photoAddress(cursor)
    signal openButton(int index)
    signal openAnother()
    signal menu(real x, real y)
    color: "transparent"
    clip: true

    readonly property int space: Tokens.space1
    readonly property int column_count: Math.max(2, Math.floor((list.width - 2 * Tokens.space4 + space) / (152 + space)))
    readonly property int side: Math.floor((list.width - 2 * Tokens.space4 + space) / column_count) - space
    onColumn_countChanged: Photos.grid.column_count = column_count

    function pickOne(i) { chosen = i < 0 ? [] : [i]; cursor = i; anchor = i }
    function span(a, b) { const v = []; for (let i = Math.min(a, b); i <= Math.max(a, b); ++i) v.push(i); return v }
    function click(i, m) {
        byKeyboard = false
        if (m & Qt.ControlModifier) { chosen = chosen.includes(i) ? chosen.filter(x => x !== i) : chosen.concat([i]); cursor = i; anchor = i }
        else if (m & Qt.ShiftModifier && anchor >= 0) { chosen = span(anchor, i); cursor = i }
        else pickOne(i)
    }
    function everything() { chosen = span(0, Photos.count - 1) }
    function go(i, m) {
        if (Photos.count === 0) return
        byKeyboard = true
        i = Math.max(0, Math.min(i, Photos.count - 1))
        if (m & Qt.ShiftModifier && anchor >= 0) { chosen = span(anchor, i); cursor = i } else pickOne(i)
        list.positionViewAtIndex(Photos.grid.photoRow(i), ListView.Contain)
    }
    function key_cap(u) {
        const k = u.key, m = u.modifiers
        if (k === Qt.Key_Left) go(cursor - 1, m)
        else if (k === Qt.Key_Right) go(cursor + 1, m)
        else if (k === Qt.Key_Up) go(cursor < 0 ? 0 : Photos.grid.vertical(cursor, -1), m)
        else if (k === Qt.Key_Down) go(cursor < 0 ? 0 : Photos.grid.vertical(cursor, 1), m)
        else if (k === Qt.Key_Home) go(0, m)
        else if (k === Qt.Key_End) go(Photos.count - 1, m)
        else if ((k === Qt.Key_Return || k === Qt.Key_Enter) && cursor >= 0) openButton(cursor)
        else return false
        return true
    }
    Component.onCompleted: { revealed = Photos.photoAddress(Photos.index); Photos.grid.column_count = column_count; if (Photos.index >= 0) { pickOne(Photos.index); Qt.callLater(toCursor) } }
    function toCursor() { if (cursor >= 0) list.positionViewAtIndex(Photos.grid.photoRow(cursor), ListView.Center) }
    Connections {
        target: Photos
        // Keeps the same photos selected after a folder change, never selects another
        function onIndexChanged() {
            const previousOnes = overview.chosenAddresses, v = Photos.indexes(previousOnes), k = Photos.indexes([overview.cursorAddress])
            const ted = Photos.photoAddress(Photos.index), otherFailure = ted.toString() !== overview.revealed.toString()
            overview.revealed = ted
            if (v.length > 0) { overview.cursor = k.length ? k[0] : v[0]; overview.anchor = overview.cursor; overview.chosen = v; overview.cursorAddress = Photos.photoAddress(overview.cursor) }
            else overview.pickOne(previousOnes.length === 0 && otherFailure ? Photos.index : -1)
        }
        function onFolderChanged() { list.place = 0; overview.pickOne(-1) }
    }
    Connections {
        target: Photos.grid
        // A folder change must not jump to the start
        function onModelAboutToBeReset() { list.place = list.contentY - list.originY; list.first = Photos.grid.firstPhoto(list.indexAt(list.width / 2, list.contentY + Tokens.sizeBar)); list.hadColumns = Photos.grid.column_count }
        function onModelReset() { Qt.callLater(list.undo) }
    }
    ListView {
        id: list
        property real place: 0
        property int first: -1
        property int hadColumns: 0
        function undo() {
            forceLayout()
            if (place <= 0) positionViewAtBeginning()
            else if (hadColumns !== Photos.grid.column_count && first >= 0) positionViewAtIndex(Photos.grid.photoRow(first), ListView.Beginning)
            else contentY = originY + Math.max(0, Math.min(place, contentHeight - height))
        }
        anchors.fill: parent
        model: Photos.grid
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 600
        reuseItems: true
        bottomMargin: Tokens.space4
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Pictures in this folder")
        header: Column {
            width: list.width
            visible: Photos.subfolders.length > 0; height: visible ? implicitHeight : 0
            Bar { width: parent.width; text: qsTr("Folders") }
            Flow {
                width: parent.width; padding: Tokens.space2; spacing: Tokens.space1
                Repeater {
                    model: Photos.subfolders
                    PushButton {
                        id: folder
                        required property string modelData
                        width: Math.min(240, name.implicitWidth + 52); height: Tokens.sizeControl
                        hintLabel: modelData
                        onTapped: Photos.openFolder(Photos.folder + "/" + modelData)
                        Character { x: Tokens.space2; anchors.verticalCenter: parent.verticalCenter; name: "folder" }
                        TextLabel { id: name; x: 36; width: folder.width - 48; anchors.verticalCenter: parent.verticalCenter; text: folder.modelData; elide: Text.ElideRight }
                    }
                }
            }
        }
        delegate: Item {
            id: line
            required property string headline
            required property var photos
            width: list.width
            height: headline ? Tokens.sizeBar + Tokens.space2 : overview.side + overview.space
            Bar { visible: line.headline !== ""; width: parent.width; text: line.headline }
            Row {
                x: Tokens.space4; spacing: overview.space
                Repeater {
                    model: line.photos
                    Tile {
                        id: tile
                        required property var modelData
                        photo: modelData
                        width: overview.side; height: overview.side
                        chosenItem: overview.chosen.includes(modelData.number)
                        cursor: overview.byKeyboard && overview.cursor === modelData.number
                        addresses: chosenItem ? overview.chosen.map(i => Photos.photoAddress(i)) : [modelData.address]
                        onClick: u => overview.click(modelData.number, u.modifiers)
                        onOpenButton: overview.openButton(modelData.number)
                        onRightClick: (x, y) => { if (!chosenItem) overview.pickOne(modelData.number); const p = mapToItem(overview, x, y); overview.menu(p.x, p.y) }
                    }
                }
            }
        }
    }
    Offset { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } place: list.contentY - list.originY; total: list.contentHeight; window: list.height; onTo: p => list.contentY = list.originY + p }
    Column {
        visible: Photos.count === 0 && !Photos.readingFolder
        x: Tokens.space5; y: Tokens.space5 + (list.headerItem ? list.headerItem.height : 0)
        width: parent.width - 2 * x; spacing: Tokens.space3
        TextLabel { width: parent.width; wrapMode: Text.Wrap; text: Photos.folderError || qsTr("There are no pictures in this folder.") }
        TextButton { hintLabel: qsTr("Open another folder…"); onTapped: overview.openAnother() }
    }
}
