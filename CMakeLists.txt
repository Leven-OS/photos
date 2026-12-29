# SPDX-FileCopyrightText: 2026 Project authors
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(photos VERSION 26.12.6 LANGUAGES C CXX)
if(PROJECT_IS_TOP_LEVEL)
    set(PLATFORM_CASTI "services")
    include(cmake/parts.cmake)
    parts(platform design)
    enable_testing()
endif()

# SPDX-FileCopyrightText: 2026 Leven OS contributors
# SPDX-License-Identifier: GPL-3.0-or-later
apps(photos PhotosApp
    FILES src/main.cpp src/photos.cpp src/photos.h src/list.cpp src/decoder.cpp src/decoder.h src/previews.cpp src/previews.h src/canvas.cpp src/canvas.h
    QML qml/Main.qml qml/ToolRow.qml qml/Viewer.qml qml/Ribbon.qml qml/Overview.qml qml/Tile.qml qml/InfoSidebar.qml qml/EditSidebar.qml qml/Crop.qml
        qml/FullscreenControls.qml
    LIBRARIES services KF6::KIOCore)
# KDE disables exceptions, but Rust core errors arrive as rust::Error
target_compile_options(leven-photos PRIVATE -fexceptions)
