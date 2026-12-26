// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "decoder.h"
#include <QBuffer>
#include <QColorSpace>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QSaveFile>

using namespace Qt::StringLiterals;

namespace {
QString suffix(const QString &path) { return QFileInfo(path).suffix().toLower(); }
bool isJpeg(const QString &p) { return p == u"jpg"_s || p == u"jpeg"_s || p == u"jpe"_s || p == u"jfif"_s; }
QSize rotateBy(QSize s, QImageIOHandler::Transformations t) { return t & QImageIOHandler::TransformationRotate90 ? s.transposed() : s; }

// 32 bits per pixel; an image with an unused alpha channel is opaque
QImage to32(const QImage &o)
{
    if (!o.hasAlphaChannel())
        return o.convertToFormat(QImage::Format_RGB32);
    QImage a = o.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < a.height(); ++y) {
        const auto *r = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        for (int x = 0; x < a.width(); ++x)
            if (qAlpha(r[x]) != 255)
                return a;
    }
    a.reinterpretAsFormat(QImage::Format_RGB32);
    return a;
}
void supplyLevels(Picture &o)
{
    while (qMax(o.levels.last().width(), o.levels.last().height()) > 1024) {
        const QImage &p = o.levels.last();
        o.levels << p.scaled(qMax(1, p.width() / 2), qMax(1, p.height() / 2), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
}
QImage applyStatus(const QImage &z, const core::Status &status)
{
    const auto r = core::dimensions_after(status, quint32(z.width()), quint32(z.height()));
    QImage c(int(r.w), int(r.h), z.format());
    if (c.isNull())
        return {};
    c.setColorSpace(z.colorSpace());
    const bool ok = core::use_it(status, {z.constBits(), size_t(z.sizeInBytes())}, quint32(z.width()), quint32(z.height()), size_t(z.bytesPerLine()), {c.bits(), size_t(c.sizeInBytes())}, size_t(c.bytesPerLine()));
    return ok ? c : QImage();
}
}

quint64 Picture::byte_count() const
{
    quint64 b = 0;
    for (const QImage &u : levels)
        b += quint64(u.sizeInBytes());
    return b;
}

QImage Decoder::read(const QString &path, int side, Picture &o)
{
    const QString damaged = tr("This picture is damaged or isn't a picture at all.");
    QFile f(path);
    if (!f.exists()) {
        o.error = tr("The file is no longer there. It may have been moved or deleted.");
        return {};
    }
    if (!f.open(QFile::ReadOnly)) {
        o.error = tr("You don't have permission to read this file.");
        return {};
    }
    if (f.size() == 0) {
        o.error = tr("The file is empty.");
        return {};
    }
    const QByteArray head = f.peek(16);
    const auto big = [side](QSize s) { return side > 0 && qMax(s.width(), s.height()) > side * 5 / 4; };
    // WebP and TIFF are read by Rust: the base system has no Qt plugin for them
    if ((head.startsWith("RIFF") && head.mid(8, 4) == "WEBP") || head.startsWith("II*") || head.startsWith(QByteArrayView("MM\0*", 4))) {
        try {
            const auto b = core::load_bitmap(toRust(path));
            QImage i(b.data.data(), int(b.breadth), int(b.tallness), qsizetype(b.breadth) * 4, QImage::Format_RGBA8888);
            o.size = i.size();
            i = big(i.size()) ? i.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation) : i.copy();
            if (!b.icc.empty())
                i.setColorSpace(QColorSpace::fromIccProfile(QByteArray(reinterpret_cast<const char *>(b.icc.data()), qsizetype(b.icc.size()))));
            o.editable = true;
            return i;
        } catch (const rust::Error &) {
            o.error = damaged;
            return {};
        }
    }
    QImageReader r(&f);
    r.setAutoTransform(true);
    if (!r.canRead()) {
        const QString p = suffix(path);
        static const QStringList withoutModule{u"avif"_s, u"heic"_s, u"heif"_s, u"jxl"_s};
        o.error = withoutModule.contains(p) ? tr("Pictures of type %1 can't be opened yet.").arg(p.toUpper()) : damaged;
        return {};
    }
    const QByteArray format = r.format();
    o.isVector = format.startsWith("svg");
    o.editable = !o.isVector;
    const QSize s = r.size();
    if (s.isValid()) {
        o.size = rotateBy(s, r.transformation());
        if (big(s) || (o.isVector && side > 0))
            r.setScaledSize(s.scaled(side, side, Qt::KeepAspectRatio).expandedTo({1, 1}));
    }
    QImage i;
    if (!r.read(&i) || i.isNull()) {
        o.error = r.error() == QImageReader::InvalidDataError || r.error() == QImageReader::UnknownError ? damaged : tr("The picture can't be read: %1").arg(r.errorString());
        return {};
    }
    if (!o.size.isValid())
        o.size = i.size();
    return i;
}

ImagePtr Decoder::load(const QString &path, int side)
{
    auto o = std::make_shared<Picture>();
    QImage i = read(path, side, *o);
    if (i.isNull())
        return o;
    const QColorSpace srgb(QColorSpace::SRgb);
    if (i.colorSpace().isValid() && i.colorSpace() != srgb)
        i.convertToColorSpace(srgb);
    i = to32(i);
    o->transparent = i.hasAlphaChannel();
    o->filled = o->isVector || i.width() >= o->size.width();
    o->levels << i;
    supplyLevels(*o);
    const QString p = suffix(path);
    if (side > 0 && (p == u"gif"_s || p == u"webp"_s)) {
        try {
            core::open_animation(toRust(path));
            o->isMoving = true;
            o->editable = false;
        } catch (const rust::Error &) {
        }
    }
    return o;
}

ImagePtr Decoder::modify(const Picture &sourceRef, const core::Status &status)
{
    auto o = std::make_shared<Picture>(sourceRef);
    const auto r = core::dimensions_after(status, status.breadth, status.tallness);
    o->size = QSize(int(r.w), int(r.h));
    o->levels = {applyStatus(sourceRef.levels.first(), status)};
    if (o->levels.first().isNull())
        o->error = tr("There isn't enough memory for this picture.");
    else
        supplyLevels(*o);
    return o;
}

ImagePtr Decoder::fromShot(const QImage &shot)
{
    auto o = std::make_shared<Picture>();
    o->size = shot.size();
    o->transparent = shot.hasAlphaChannel();
    o->isMoving = true;
    o->levels << shot;
    return o;
}

QImage Decoder::entire(const QString &path, const core::Status *status, QString *error)
{
    Picture o;
    QImage i = read(path, 0, o);
    if (!i.isNull()) {
        // Edits work with three channels, print CMYK is converted
        if (i.colorSpace().isValid() && i.colorSpace().colorModel() != QColorSpace::ColorModel::Rgb)
            i.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
        i = to32(i);
        if (status)
            i = applyStatus(i, *status);
        if (i.isNull())
            o.error = tr("There isn't enough memory for this picture.");
    }
    if (error)
        *error = o.error;
    return i;
}

bool Decoder::canSave(const QString &path)
{
    const QString p = suffix(path);
    return isJpeg(p) || p == u"png"_s || p == u"webp"_s || p == u"tif"_s || p == u"tiff"_s || p == u"bmp"_s;
}

QString Decoder::save(const QString &origin, const QString &destination, const core::Status &status, bool changed)
{
    const QString p = suffix(destination);
    if (!canSave(destination))
        return tr("Pictures can't be saved as this type. Use JPG, PNG, WebP or TIFF.");
    if (changed && QFileInfo(origin).canonicalFilePath() == QFileInfo(destination).canonicalFilePath() && core::more_pages(toRust(origin)))
        return tr("This file has more pages and saving would keep only this one. Use Save as and choose another name.");
    QByteArray data;
    if (!changed && p == suffix(origin)) {
        // Unchanged is an exact copy, re-encoding would lose quality
        QFile f(origin);
        if (!f.open(QFile::ReadOnly))
            return tr("The original can't be read: %1").arg(f.errorString());
        data = f.readAll();
    } else {
        QString error;
        QImage i = entire(origin, &status, &error);
        if (i.isNull())
            return error;
        const auto exif = core::exif_for_save(toRust(origin), quint32(i.width()), quint32(i.height()));
        if (p == u"webp"_s || p.startsWith(u"tif"_s)) {
            // TIFF will not carry the color profile, convert to standard colors
            if (p != u"webp"_s && i.colorSpace().isValid())
                i.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
            i = i.convertToFormat(QImage::Format_RGBA8888);
            const QByteArray icc = i.colorSpace().isValid() ? i.colorSpace().iccProfile() : QByteArray();
            try {
                const auto v = core::encode(toRust(p), {i.constBits(), size_t(i.sizeInBytes())}, quint32(i.width()), quint32(i.height()), {exif.data(), exif.size()}, {reinterpret_cast<const uint8_t *>(icc.constData()), size_t(icc.size())});
                data = QByteArray(reinterpret_cast<const char *>(v.data()), qsizetype(v.size()));
            } catch (const rust::Error &e) {
                return tr("The picture can't be saved: %1").arg(QString::fromUtf8(e.what()));
            }
        } else {
            if (isJpeg(p) && i.hasAlphaChannel()) {
                QImage white(i.size(), QImage::Format_RGB32);
                white.fill(Qt::white);
                white.setColorSpace(i.colorSpace());
                QPainter m(&white);
                m.drawImage(0, 0, i);
                m.end();
                i = white;
            }
            QBuffer b(&data);
            b.open(QBuffer::WriteOnly);
            QImageWriter w(&b, isJpeg(p) ? "jpeg" : p == u"bmp"_s ? "bmp" : "png");
            if (isJpeg(p))
                w.setQuality(95);
            if (!w.write(i))
                return tr("The picture can't be saved: %1").arg(w.errorString());
            const auto v = core::insert_exif(toRust(p), {reinterpret_cast<const uint8_t *>(data.constData()), size_t(data.size())}, {exif.data(), exif.size()});
            data = QByteArray(reinterpret_cast<const char *>(v.data()), qsizetype(v.size()));
        }
    }
    // Written aside and renamed at the end, the original stays whole on error
    QSaveFile f(destination);
    if (!f.open(QFile::WriteOnly) || f.write(data) != data.size() || !f.commit())
        return tr("The picture couldn't be saved and the original file is unchanged. Check that the disk isn't full and that you may write into the folder.");
    return {};
}
