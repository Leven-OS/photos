// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QQuickAsyncImageProvider>
#include <QThreadPool>

// Thumbnails for strip and grid; disk cache shared per freedesktop, capped memory cache
class Previews : public QQuickAsyncImageProvider
{
public:
    Previews();
    ~Previews() override;
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &extent) override;
    static QString address(const QString &path, qint64 changed);
private:
    QThreadPool m_threads;
};
