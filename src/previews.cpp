// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "previews.h"
#include "decoder.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QImageWriter>
#include <QMutex>
#include <QSaveFile>
#include <QStandardPaths>
#include <atomic>

using namespace Qt::StringLiterals;

namespace {
constexpr quint64 MemoryCeiling = 48ull << 20;

struct PermissionStore {
    QMutex lockscreen;
    QHash<QString, QImage> pictures;
    rust::Box<core::Memory> memory = core::new_memory(MemoryCeiling);
};
PermissionStore &permissionStore()
{
    static PermissionStore s;
    return s;
}

bool write(const QString &destination, const QImage &o, const QString &uri, const QString &time)
{
    QDir().mkpath(QFileInfo(destination).absolutePath(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QSaveFile f(destination);
    if (!f.open(QFile::WriteOnly))
        return false;
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    QImageWriter w(&f, "png");
    w.setText(u"Thumb::URI"_s, uri);
    w.setText(u"Thumb::MTime"_s, time);
    w.setText(u"Software"_s, u"" PROJECT_ID ".photos"_s);
    return w.write(o) && f.commit();
}

class Answer : public QQuickImageResponse, public QRunnable
{
public:
    Answer(const QString &id, const QString &path, const QString &time, int side) : m_id(id), m_path(path), m_time(time), m_side(side) { setAutoDelete(false); }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_picture); }
    QString errorString() const override { return m_picture.isNull() ? u"no thumbnail"_s : QString(); }
    void cancel() override { m_enough = true; }
    void run() override
    {
        if (!m_enough)
            load();
        Q_EMIT finished();
    }
private:
    void load()
    {
        {
            QMutexLocker z(&permissionStore().lockscreen);
            m_picture = permissionStore().pictures.value(m_id);
            permissionStore().memory->used(toRust(m_id));
        }
        if (!m_picture.isNull() || !fromDrive())
            return;
        QMutexLocker z(&permissionStore().lockscreen);
        permissionStore().pictures.insert(m_id, m_picture);
        for (const auto &k : permissionStore().memory->insert(toRust(m_id), quint64(m_picture.sizeInBytes())))
            permissionStore().pictures.remove(fromRust(k));
    }
    bool fromDrive()
    {
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
        const auto r = toRust(m_path), c = toRust(cache);
        const QString saved = fromRust(core::preview_location(c, r, quint32(m_side))), failure = fromRust(core::failure_location(c, r)), uri = fromRust(core::uri(r));
        QImageReader finished(saved);
        if (finished.canRead() && finished.text(u"Thumb::MTime"_s) == m_time && finished.read(&m_picture))
            return true;
        if (QImageReader n(failure); n.canRead() && n.text(u"Thumb::MTime"_s) == m_time)
            return false;
        const ImagePtr o = Decoder::load(m_path, m_side);
        if (m_enough)
            return false;
        // No thumbnails of thumbnails, and a file being written must not be marked broken
        const bool saving = !m_path.startsWith(cache + u"/thumbnails/"_s) && m_time.toLongLong() + 2 < QDateTime::currentSecsSinceEpoch();
        if (!o->error.isEmpty()) {
            QImage blank(1, 1, QImage::Format_ARGB32);
            blank.fill(Qt::transparent);
            // An unreadable file is not broken; its mtime stays the same once readable
            if (saving && QFileInfo(m_path).isReadable())
                write(failure, blank, uri, m_time);
            return false;
        }
        m_picture = o->levels.first();
        if (m_picture.width() > m_side || m_picture.height() > m_side)
            m_picture = m_picture.scaled(m_side, m_side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (saving && qMax(o->size.width(), o->size.height()) > m_side)
            write(saved, m_picture, uri, m_time);
        return true;
    }
    QString m_id, m_path, m_time;
    int m_side;
    QImage m_picture;
    std::atomic_bool m_enough = false;
};
}

Previews::Previews()
{
    m_threads.setMaxThreadCount(qBound(1, QThread::idealThreadCount() / 3, 4));
    m_threads.setThreadPriority(QThread::LowPriority);
}
Previews::~Previews()
{
    m_threads.waitForDone();
}
QQuickImageResponse *Previews::requestImageResponse(const QString &id, const QSize &extent)
{
    // Standard sizes are 256 and 512, smaller ones blur on HiDPI
    const int side = qMax(extent.width(), extent.height()) > 256 ? 512 : 256;
    auto *o = new Answer(id + u'/' + QString::number(side), QString::fromUtf8(QByteArray::fromHex(id.section(u'/', 0, 0).toLatin1())), id.section(u'/', 1, 1), side);
    m_threads.start(o);
    return o;
}
QString Previews::address(const QString &path, qint64 changed)
{
    return u"image://preview/%1/%2"_s.arg(QString::fromLatin1(path.toUtf8().toHex())).arg(changed);
}
