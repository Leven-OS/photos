// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rust/cxx.h"
#include "leven-photos-core/src/lib.rs.h"
#include <QCoreApplication>
#include <QImage>
#include <QList>
#include <memory>

inline QString fromRust(const rust::String &s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
inline rust::String toRust(const QString &s) { const QByteArray b = s.toUtf8(); return rust::String::lossy(b.constData(), size_t(b.size())); }

// Image ready to draw: largest first, then halves, the last fits in one texture
struct Picture {
    QList<QImage> levels;
    QSize size;
    bool filled = true;
    bool transparent = false;
    bool isVector = false;
    bool isMoving = false;
    bool editable = false;
    QString error;          // empty = OK
    quint64 byte_count() const;
};
using ImagePtr = std::shared_ptr<const Picture>;

class Decoder
{
    Q_DECLARE_TR_FUNCTIONS(Decoder)
public:
    // side: size the copy should fit, 0 = full image; only much larger images are scaled
    static ImagePtr load(const QString &path, int side);
    static ImagePtr modify(const Picture &sourceRef, const core::Status &status);
    static ImagePtr fromShot(const QImage &shot);
    // Full image in its own colors with edits applied, for save and clipboard
    static QImage entire(const QString &path, const core::Status *status, QString *error);
    static QString save(const QString &origin, const QString &destination, const core::Status &status, bool changed);
    static bool canSave(const QString &path);
private:
    static QImage read(const QString &path, int side, Picture &o);
};
