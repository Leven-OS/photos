// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "photos.h"
#include "previews.h"
#include "canvas.h"
#include "sharing.h"
#include "launches.h"
#include <QTimer>

int main(int argc, char **argv)
{
    return runApp(argc, argv, "photos", "PhotosApp", [](QApplication &app, QQmlApplicationEngine &engine) {
        auto *photos = new Photos(&app);
        qmlRegisterSingletonInstance("PhotosApp.Core", 1, 0, "Photos", photos);
        qmlRegisterType<Canvas>("PhotosApp.Core", 1, 0, "Canvas");
        qmlRegisterUncreatableType<List>("PhotosApp.Core", 1, 0, "List", QString());
        qmlRegisterUncreatableType<Grid>("PhotosApp.Core", 1, 0, "PhotoGrid", QString());
        auto *sharing = new Sharing(&app);
        qmlRegisterSingletonInstance("PhotosApp.Core", 1, 0, "Sharing", sharing);
        QTimer::singleShot(600, sharing, &Sharing::wake);
        engine.addImageProvider(QStringLiteral("preview"), new Previews);
        photos->begin(app.arguments().mid(1));
    });
}
