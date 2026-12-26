// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Dialogs
import Design
import Design.Core
import PhotosApp.Core

AppWindow {
    id: window
    title: qsTr("Photos")
    defaults: Qt.size(1080, 720)
    minimumWidth: 640; minimumHeight: 420
    visible: true

    readonly property bool photo: !Photos.overview
    property bool wholeScreen: false
    property bool slideshow: false
    property bool isEditing: false
    property bool closeAfterSave: false
    property string trashMessage
    property int before: Window.Windowed
    onVisibilityChanged: Photos.pauseMotion(window.visibility === Window.Minimized)
    onSlideshowChanged: Photos.keepAwake(slideshow)
    onClosing: u => {
        if (Photos.saving) { u.accepted = false; closeAfterSave = true; return }
        if (Photos.changed) { u.accepted = false; safely(() => window.close()); return }
        Photos.keepAwake(false)
        Photos.saveOptions()
    }

    // Unsaved edits are never lost silently
    function safely(action) {
        if (!Photos.changed) { viewer.crop.turnedOn = false; isEditing = false; action(); return }
        unsavedPrompt.then = action
        unsavedPrompt.reveal()
    }
    function offset(how_many) { if (photo && !Photos.saving) safely(() => Photos.offset(how_many)) }
    function toOverview() { if (!Photos.saving) safely(() => { window.leaveFullscreen(); Photos.revealOverview() }) }
    function open_up(address) { if (!Photos.saving) safely(() => { message.closeUp(); Photos.open_up(address) }) }
    function toggleEdits() {
        if (isEditing) { closeEdits(); return }
        if (!Photos.editable) return
        leaveFullscreen()
        isEditing = true
    }
    function closeEdits() { safely(() => {}) }
    function turn(quarter_turns) { if (photo && Photos.editable && !Photos.saving && !viewer.crop.turnedOn) { leaveFullscreen(); isEditing = true; Photos.turn(quarter_turns) } }
    function goFullscreen() {
        if (wholeScreen || !photo || isEditing) return
        before = visibility
        wholeScreen = true
        visibility = Window.FullScreen
        controls.wake()
    }
    function leaveFullscreen() { slideshow = false; if (wholeScreen) { wholeScreen = false; visibility = before } }
    function beginSlideshow() {
        if (Photos.count === 0) return
        safely(() => { if (!window.photo) Photos.reveal(Math.max(0, overview.item ? overview.item.cursor : 0)); window.goFullscreen(); window.slideshow = true })
    }
    function toTrash() {
        if (Photos.saving) return
        if (photo) { if (Photos.index >= 0) safely(() => Photos.toTrash([Photos.index])) }
        else if (overview.item && overview.item.chosen.length > 0) Photos.toTrash(overview.item.chosen)
    }
    function saveAs() { if (!photo || !Photos.editable) return; const n = Photos.suggestedName(); saveDialog.nameFilters = saveDialog.kinds(n.toString()); saveDialog.selectedFile = n; saveDialog.open() }
    function save() { if (photo && Photos.changed) overwritePrompt.reveal() }
    function restoreFromTrash() { if (message.text === trashMessage) message.closeUp(); Photos.restoreFromTrash() }
    function copy() { if (photo) Photos.copy(); else if (overview.item) Photos.copyFiles(overview.item.chosen) }

    function sendMenu(co, unavailable) { return Sharing.targets.map((z, i) => ({ text: qsTr("Send to %1").arg(z.name), separated: i === 0, is_off: unavailable, action: () => Sharing.send(z.id, co().map(f => Photos.photoAddress(f))) })) }
    function photoMenu() {
        return [
            { text: qsTr("Open…"), hotkey: "Ctrl+O", action: () => selection.open() },
            { text: qsTr("Slideshow"), hotkey: "F5", action: () => window.beginSlideshow() },
            { text: qsTr("Whole picture"), hotkey: "Ctrl+0", separated: true, is_off: !Photos.hasImage, action: () => viewer.canvas.wholePhoto() },
            { text: qsTr("Actual size"), hotkey: "Ctrl+1", is_off: !Photos.hasImage, action: () => window.realScale() },
            { text: qsTr("Strip of thumbnails"), isChecked: Photos.pas, action: () => Photos.pas = !Photos.pas },
            { text: qsTr("Copy"), hotkey: "Ctrl+C", separated: true, is_off: !Photos.hasImage, action: () => Photos.copy() },
            { text: qsTr("Set as wallpaper"), is_off: !Photos.hasImage, action: () => Photos.asWallpaper() },
            { text: qsTr("Save as…"), hotkey: "Ctrl+Shift+S", is_off: !Photos.editable, action: () => window.saveAs() },
            ...sendMenu(() => [Photos.index], !Photos.hasImage || Photos.changed),
            { text: qsTr("Move to trash"), hotkey: "Delete", separated: true, is_off: Photos.saving, action: () => window.toTrash() }
        ]
    }
    function overviewMenu(singleSelection) {
        const n = singleSelection ? [{ text: qsTr("Show"), hotkey: "Enter", action: () => Photos.reveal(overview.item.cursor) }] : [{ text: qsTr("Open…"), hotkey: "Ctrl+O", action: () => selection.open() }, { text: qsTr("Open another folder…"), action: () => folderSelection.open() }]
        const nothing = !overview.item || overview.item.chosen.length === 0
        return n.concat([
            { text: qsTr("Slideshow"), hotkey: "F5", is_off: Photos.count === 0, action: () => window.beginSlideshow() },
            { text: qsTr("Copy"), hotkey: "Ctrl+C", separated: true, is_off: nothing, action: () => window.copy() },
            ...sendMenu(() => overview.item.chosen, nothing),
            { text: qsTr("Move to trash"), hotkey: "Delete", separated: true, is_off: nothing, action: () => window.toTrash() }
        ])
    }
    function realScale() { const p = viewer.canvas; p.setScaleFactor(p.width / 2, p.height / 2, 1) }
    function revealMenu(element, x, y, entries) { window.tooltip(null); menu.entries = entries; menu.reveal(element, x, y, "") }
    readonly property bool is_vacant: !menu.visible && !unsavedPrompt.visible && !overwritePrompt.visible

    Connections {
        target: Photos
        function onJobError(text) { window.closeAfterSave = false; message.error(text) }
        function onSaved(label) {
            if (window.closeAfterSave) { window.close(); return }
            window.isEditing = false
            message.notify(qsTr("Saved as %1").arg(label))
        }
        function onStashed(count, label) {
            window.trashMessage = count === 1 ? qsTr("%1 is in the trash.").arg(label) : qsTr("%n picture(s) moved to the trash.", "", count)
            message.notify(window.trashMessage, qsTr("Undo"), () => Photos.restoreFromTrash())
        }
        function onCopied() { message.notify(qsTr("Copied")) }
        function onWallpaperReady(address) {
            const former = Settings.wallpaper.toString(), tint = Settings.tint
            Settings.apply("wallpaper", address)
            message.notify(qsTr("The wallpaper is set."), qsTr("Undo"), () => { Settings.apply("wallpaper", former); Settings.apply("tint", tint) })
        }
    }

    Shortcut { sequences: ["Ctrl+O"]; enabled: window.is_vacant; onActivated: selection.open() }
    Shortcut { sequences: ["Ctrl+W", "Ctrl+Q"]; onActivated: window.close() }
    Shortcut { sequences: ["Ctrl+S"]; enabled: window.is_vacant; onActivated: window.save() }
    Shortcut { sequences: ["Ctrl+Shift+S"]; enabled: window.is_vacant; onActivated: window.saveAs() }
    Shortcut { sequences: ["Ctrl+Z"]; enabled: window.is_vacant && !viewer.crop.turnedOn; onActivated: window.isEditing ? Photos.back() : window.restoreFromTrash() }
    Shortcut { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; enabled: window.is_vacant && !viewer.crop.turnedOn; onActivated: Photos.again() }
    Shortcut { sequences: ["Ctrl+C"]; enabled: window.is_vacant; onActivated: window.copy() }
    Shortcut { sequences: ["Ctrl+A"]; enabled: window.is_vacant && Photos.overview; onActivated: overview.item.everything() }
    Shortcut { sequences: ["Ctrl++", "Ctrl+=", "Ctrl+Num++"]; enabled: window.photo; onActivated: viewer.zoom_in(1.25) }
    Shortcut { sequences: ["Ctrl+-", "Ctrl+Num+-"]; enabled: window.photo; onActivated: viewer.zoom_in(0.8) }
    Shortcut { sequences: ["Ctrl+0", "Ctrl+Num+0"]; enabled: window.photo; onActivated: viewer.canvas.wholePhoto() }
    Shortcut { sequences: ["Ctrl+1", "Ctrl+Num+1"]; enabled: window.photo; onActivated: window.realScale() }
    Shortcut { sequences: ["F5"]; enabled: window.is_vacant; onActivated: window.beginSlideshow() }
    Shortcut { sequences: ["F9"]; enabled: window.photo && !window.isEditing; onActivated: Photos.infoSidebar = !Photos.infoSidebar }
    Shortcut { sequences: ["F11"]; enabled: window.is_vacant; onActivated: window.wholeScreen ? window.leaveFullscreen() : window.goFullscreen() }
    Shortcut { sequences: ["Alt+Left"]; enabled: window.is_vacant && window.photo; onActivated: window.toOverview() }
    Shortcut { sequences: ["Alt+Up"]; enabled: window.is_vacant && Photos.overview; onActivated: Photos.parentFolder() }
    Shortcut { sequences: ["Menu", "Shift+F10"]; enabled: window.is_vacant; onActivated: window.revealMenu(center, center.width / 2, center.height / 3, window.photo ? window.photoMenu() : window.overviewMenu(true)) }
    Shortcut {
        sequences: ["Escape"]
        enabled: menu.visible || (window.is_vacant && (viewer.crop.turnedOn || window.wholeScreen || window.isEditing || window.photo))
        onActivated: menu.visible ? menu.closeUp() : viewer.crop.turnedOn ? viewer.crop.turnedOn = false : window.wholeScreen ? window.leaveFullscreen() : window.isEditing ? window.closeEdits() : window.toOverview()
    }

    // Keys without Ctrl are not shortcuts, so a focused slider or button gets them first
    Item {
        id: keyCaps
        anchors.fill: parent
        focus: true
        Keys.onPressed: u => {
            if (!window.is_vacant || u.modifiers & (Qt.ControlModifier | Qt.AltModifier)) return
            const k = u.key
            u.accepted = true
            // A held key must not delete one photo after another
            if (k === Qt.Key_Delete) { if (!u.isAutoRepeat) window.toTrash() }
            else if (Photos.overview) u.accepted = overview.item ? overview.item.key_cap(u) : false
            else if (viewer.crop.turnedOn) { if (k === Qt.Key_Return || k === Qt.Key_Enter) editSidebar.item.applyCrop(); else u.accepted = false }
            else if (k === Qt.Key_Right || k === Qt.Key_PageDown) window.offset(1)
            else if (k === Qt.Key_Left || k === Qt.Key_PageUp || k === Qt.Key_Backspace) window.offset(-1)
            else if (k === Qt.Key_Home) window.offset(-Photos.count)
            else if (k === Qt.Key_End) window.offset(Photos.count)
            else if (k === Qt.Key_Space) { if (window.wholeScreen) window.slideshow = !window.slideshow; else window.offset(1) }
            else if (k === Qt.Key_R) window.turn(u.modifiers & Qt.ShiftModifier ? -1 : 1)
            else u.accepted = false
        }

        ToolRow {
            id: toolRow
            visible: !window.wholeScreen
            isEditing: window.isEditing
            onOverview: window.toOverview()
            onParentFolder: Photos.parentFolder()
            onOffset: k => window.offset(k)
            onEdit: window.toggleEdits()
            onOpenButton: selection.open()
            onWholeScreen: window.goFullscreen()
            onFollowing: u => window.revealMenu(u, u.width - menu.breadth, u.height + Tokens.space1, window.photo ? window.photoMenu() : window.overviewMenu(false))
        }
        Item {
            id: center
            anchors { left: parent.left; right: parent.right; top: window.wholeScreen ? parent.top : toolRow.bottom; bottom: statusBar.visible ? statusBar.top : parent.bottom }
            Loader {
                id: overview
                anchors.fill: parent
                active: Photos.overview; visible: active
                sourceComponent: Overview {
                    id: grid
                    onOpenButton: i => { message.closeUp(); Photos.reveal(i) }
                    onOpenAnother: folderSelection.open()
                    onMenu: (x, y) => window.revealMenu(grid, x, y, window.overviewMenu(true))
                }
            }
            Viewer {
                id: viewer
                visible: window.photo
                anchors { left: parent.left; top: parent.top; right: sidebar.left; bottom: pas.visible ? pas.top : parent.bottom }
                wholeScreen: window.wholeScreen
                isEditing: window.isEditing
                hideIndicator: window.wholeScreen && !controls.shown
                onOffset: k => window.offset(k)
                onRightClick: (x, y) => window.revealMenu(viewer, x, y, window.photoMenu())
                onMouseMotion: if (window.wholeScreen) controls.wake()
            }
            Ribbon {
                id: pas
                visible: window.photo && Photos.pas && !window.wholeScreen && !window.isEditing && Photos.count > 1
                anchors { left: parent.left; right: sidebar.left; bottom: parent.bottom }
                onChosenCount: i => window.safely(() => Photos.reveal(i))
            }
            Item {
                id: sidebar
                readonly property bool shown: window.photo && !window.wholeScreen && (window.isEditing || Photos.infoSidebar)
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                width: shown ? 240 : 0; visible: shown
                Loader { anchors.fill: parent; active: sidebar.shown && !window.isEditing; sourceComponent: InfoSidebar {} }
                Loader {
                    id: editSidebar
                    anchors.fill: parent
                    active: sidebar.shown && window.isEditing
                    sourceComponent: EditSidebar { crop: viewer.crop; onSaveOption: window.save(); onSaveAs: window.saveAs(); onDone: window.closeEdits() }
                }
            }
            FullscreenControls {
                id: controls
                visible: window.wholeScreen
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: Tokens.space5 }
                slideshow: window.slideshow
                onOffset: k => window.offset(k)
                onToggleSlideshow: window.slideshow = !window.slideshow
                onEnd: window.leaveFullscreen()
            }
            Message { id: message; anchors { horizontalCenter: viewer.visible ? viewer.horizontalCenter : parent.horizontalCenter; bottom: parent.bottom; bottomMargin: Tokens.space4 + (pas.visible ? pas.height : 0) + (window.wholeScreen ? Tokens.sizeTargetTouch + Tokens.space5 : 0) } }
            DropArea {
                anchors.fill: parent
                onEntered: u => u.accepted = u.hasUrls && !u.source
                onDropped: u => { if (u.hasUrls && u.urls.length > 0) { window.open_up(u.urls[0]); u.accept(Qt.CopyAction) } }
                Rectangle { anchors.fill: parent; visible: parent.containsDrag; color: "transparent"; border { width: Tokens.focusWidth; color: Tokens.accent } }
            }
        }
        StatusLine {
            id: statusBar
            anchors.bottom: parent.bottom
            visible: !window.wholeScreen
            readonly property int chosenCount: overview.item ? overview.item.chosen.length : 0
            text: Photos.saving ? qsTr("Saving…")
                : window.photo ? qsTr("%1 of %2").arg(Photos.index + 1).arg(Photos.count) + (Photos.hasImage ? "  ·  " + qsTr("%1 × %2").arg(Photos.size.width).arg(Photos.size.height) : "") + (Photos.changed ? "  ·  " + qsTr("not saved") : "")
                : Photos.readingFolder && Photos.count === 0 ? qsTr("Reading the folder…")
                : qsTr("%n picture(s)", "", Photos.count) + (chosenCount > 1 ? ", " + qsTr("%n selected", "", chosenCount) : "")
            toRight: window.photo && Photos.hasImage ? qsTr("%1 %").arg(viewer.canvas.percent) : ""
        }
    }

    Timer {
        interval: 4000; repeat: true
        running: window.slideshow && !Photos.loading && window.is_vacant
        onTriggered: if (!Photos.offset(1)) Photos.reveal(0)
    }

    PopupMenu { id: menu; z: 50; breadth: 264 }
    Dialog {
        id: unsavedPrompt
        property var then: null
        headline: qsTr("The changes aren't saved")
        text: qsTr("Save the edited picture under a new name, or throw the changes away?")
        focusedIndex: 2
        buttonList: [
            { text: qsTr("Cancel"), action: () => {} },
            { text: qsTr("Discard changes"), action: () => { const a = unsavedPrompt.then; viewer.crop.turnedOn = false; Photos.discard(); window.isEditing = false; a() } },
            { text: qsTr("Save as…"), main: true, action: () => window.saveAs() }
        ]
        onClosed: keyCaps.forceActiveFocus()
    }
    Dialog {
        id: overwritePrompt
        headline: qsTr("Overwrite the original?")
        text: qsTr("The changes will be written into %1. Its original look can't be brought back.").arg(Photos.label)
        buttonList: [
            { text: qsTr("Cancel"), action: () => {} },
            { text: qsTr("Save as…"), action: () => window.saveAs() },
            { text: qsTr("Overwrite"), main: true, action: () => Photos.save() }
        ]
        onClosed: keyCaps.forceActiveFocus()
    }
    FileDialog {
        id: selection
        title: qsTr("Open a picture")
        currentFolder: Photos.folderAddress
        nameFilters: [qsTr("Pictures") + " (*.jpg *.jpeg *.png *.gif *.webp *.bmp *.svg *.svgz *.tif *.tiff *.ico *.avif *.heic *.heif *.jxl *.JPG *.JPEG *.PNG)", qsTr("All files") + " (*)"]
        onAccepted: window.open_up(selectedFile)
    }
    FolderDialog {
        id: folderSelection
        title: qsTr("Open a folder")
        currentFolder: Photos.folderAddress
        onAccepted: window.open_up(selectedFolder)
    }
    FileDialog {
        id: saveDialog
        title: qsTr("Save the picture")
        fileMode: FileDialog.SaveFile
        // The photo's own type first: the dialog takes the extension from it
        function kinds(name) {
            const v = ["JPEG (*.jpg *.jpeg)", "PNG (*.png)", "WebP (*.webp)", "TIFF (*.tif *.tiff)"], p = "*." + name.split(".").pop().toLowerCase()
            const i = v.findIndex(d => d.includes(p + " ") || d.includes(p + ")"))
            if (i > 0) v.unshift(v.splice(i, 1)[0])
            return i < 0 ? [qsTr("All files") + " (*)"].concat(v) : v.concat([qsTr("All files") + " (*)"])
        }
        onAccepted: Photos.saveAs(selectedFile)
    }
}
