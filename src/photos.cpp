// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "photos.h"
#include <KIO/CopyJob>
#include <KIO/RestoreJob>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QLocale>
#include <QLoggingCategory>
#include <QMimeData>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

using namespace Qt::StringLiterals;
Q_LOGGING_CATEGORY(record, "leven.photos", QtWarningMsg)

namespace {
constexpr quint64 MemoryCeiling = 320ull << 20;
QString optionsFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + u"/" PROJECT_ID "/photos.ini"_s; }
// The copy must cover the whole screen, more pixels are needed only when zoomed
int screenSide()
{
    int s = 1920;
    for (const QScreen *o : QGuiApplication::screens())
        s = qMax(s, qRound(qMax(o->size().width(), o->size().height()) * o->devicePixelRatio()));
    return qMin(s, 3840);
}
}

Photos::Photos(QObject *parent)
    : QObject(parent), m_grid(&m_list, this), m_memory(core::new_memory(MemoryCeiling)), m_edits(core::new_edits(0, 0))
{
    QImageReader::setAllocationLimit(2048);
    m_decoders.setMaxThreadCount(qBound(2, QThread::idealThreadCount() / 2, 4));
    m_others.setMaxThreadCount(2);
    m_folderChange.setSingleShot(true);
    m_folderChange.setInterval(350);
    connect(&m_folderChange, &QTimer::timeout, this, [this] { loadList(m_index >= 0 ? path() : QString()); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_folderChange, qOverload<>(&QTimer::start));
    // The previous photo stays until the next is ready; waiting shows only if it takes long
    m_longWait.setSingleShot(true);
    m_longWait.setInterval(300);
    connect(&m_longWait, &QTimer::timeout, this, [this] { if (m_loading) setImage({}, true); });
    m_sharpenLater.setSingleShot(true);
    m_sharpenLater.setInterval(250);
    connect(&m_sharpenLater, &QTimer::timeout, this, [this] { revealEdited(true); });
    m_notice.setSingleShot(true);
    m_notice.setInterval(0);
    connect(&m_notice, &QTimer::timeout, this, &Photos::announce);
    for (auto s : {&Photos::overviewChanged, &Photos::listChanged, &Photos::indexChanged, &Photos::imageChanged, &Photos::editsChanged, &Photos::savingChanged})
        connect(this, s, &m_notice, qOverload<>(&QTimer::start));
    const QSettings v(optionsFile(), QSettings::IniFormat);
    m_infoSidebar = v.value("infoSidebar"_L1, false).toBool();
    m_ribbon = v.value("pas"_L1, true).toBool();
}
Photos::~Photos()
{
    delete m_motion;
    for (const auto &z : std::as_const(m_isRunning))
        *z = true;
    for (auto *p : {&m_decoders, &m_others}) {
        p->clear();
        p->waitForDone();
    }
}

void Photos::doWork(QThreadPool &kde, int priority, std::function<std::function<void()>()> work)
{
    // The job returns what to do with the result on the main thread
    kde.start([this, work = std::move(work)] {
        if (auto then = work())
            QMetaObject::invokeMethod(this, std::move(then), Qt::QueuedConnection);
    }, priority);
}

void Photos::setView(const QString &description)
{
    m_view = description;
    m_notice.start();
}
void Photos::announce()
{
    qCDebug(record).noquote().nospace() << "status= overview=" << m_overview << " i=" << m_index + 1 << " z=" << count() << " reading=" << m_readingFolder << " loading=" << m_loading << " image=" << hasImage()
        << " error=" << !error().isEmpty() << " size=" << size().width() << 'x' << size().height() << " changed=" << changed() << " back=" << canUndo() << " brightness=" << brightness() << " contrast=" << contrast()
        << " saving=" << m_saving << " animates=" << isMoving() << " screenshot=" << m_shotCount << " filled=" << (m_image && m_image->filled) << " memory=" << m_memory->total() / (1 << 20) << ' ' << m_view << " label=" << label() << ' ';
}

// --- Folder

QString Photos::folderTitle() const
{
    if (m_folder == QStandardPaths::writableLocation(QStandardPaths::PicturesLocation))
        return tr("Pictures");
    const QString n = QDir(m_folder).dirName();
    return n.isEmpty() ? m_folder : n;
}
int Photos::find(const QString &c) const
{
    const auto r = toRust(c);
    const auto &f = m_list.photos();
    for (size_t i = 0; i < f.size(); ++i)
        if (f[i].path == r)
            return int(i);
    return -1;
}
QList<int> Photos::indexes(const QList<QUrl> &addresses) const
{
    const QSet<QUrl> wanted(addresses.cbegin(), addresses.cend());
    QList<int> v;
    for (int i = 0; !wanted.isEmpty() && i < count(); ++i)
        if (wanted.contains(photoAddress(i)))
            v << i;
    return v;
}
QUrl Photos::photoAddress(int i) const
{
    return i < 0 || i >= count() ? QUrl() : QUrl::fromLocalFile(fromRust(m_list.photos()[size_t(i)].path));
}

void Photos::begin(const QStringList &arguments)
{
    if (!arguments.isEmpty()) {
        const QUrl u = QUrl::fromUserInput(arguments.first(), QDir::currentPath(), QUrl::AssumeLocalFile);
        open_up(u);
        return;
    }
    QString s = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    openFolder(s.isEmpty() ? QDir::homePath() : s);
}
void Photos::open_up(const QUrl &address)
{
    if (!address.isLocalFile()) {
        Q_EMIT jobError(tr("Only pictures stored on this computer can be opened."));
        return;
    }
    const QFileInfo f(address.toLocalFile());
    if (f.isDir()) {
        openFolder(f.absoluteFilePath());
        return;
    }
    m_folder = f.absolutePath();
    m_byDate = false;
    m_subfolders.clear();
    m_folderError.clear();
    Listing one;
    core::Photo x{};
    x.path = toRust(f.absoluteFilePath());
    x.label = toRust(f.fileName());
    x.changed = f.exists() ? f.lastModified().toSecsSinceEpoch() : 0;
    x.extent = quint64(f.size());
    one.push_back(std::move(x));
    m_index = -1;
    m_list.apply(std::move(one));
    m_overview = false;
    Q_EMIT folderChanged();
    Q_EMIT overviewChanged();
    setIndex(0, false);
    loadList(f.absoluteFilePath(), true);
}
void Photos::openFolder(const QString &c)
{
    m_folder = QDir::cleanPath(c);
    m_byDate = true;
    m_overview = true;
    m_subfolders.clear();
    m_folderError.clear();
    m_list.apply({});
    m_grid.recompute();
    setIndex(-1, false);
    Q_EMIT folderChanged();
    Q_EMIT overviewChanged();
    loadList({}, true);
}
void Photos::parentFolder()
{
    QDir d(m_folder);
    if (d.cdUp())
        openFolder(d.absolutePath());
}
void Photos::revealOverview()
{
    if (m_overview)
        return;
    m_overview = true;
    delete std::exchange(m_motion, nullptr);
    if (!m_byDate) {
        m_byDate = true;
        loadList(m_index >= 0 ? path() : QString());
    }
    Q_EMIT overviewChanged();
}

void Photos::loadList(const QString &wanted, bool first)
{
    if (first || m_watcher.directories() != QStringList{m_folder}) {
        if (!m_watcher.directories().isEmpty())
            m_watcher.removePaths(m_watcher.directories());
        if (QFileInfo::exists(m_folder))
            m_watcher.addPath(m_folder);
    }
    m_readingFolder = true;
    Q_EMIT listChanged();
    doWork(m_others, 1, [this, wanted, number = ++m_folderRead, folder = m_folder, byDate = m_byDate]() -> std::function<void()> {
        auto v = std::make_shared<Listing>();
        QStringList pod;
        QString error;
        try {
            *v = core::listing(toRust(folder), byDate);
            if (byDate)
                core::serad_podle_data(*v);
            for (const auto &p : core::subfolders(toRust(folder)))
                pod << fromRust(p);
        } catch (const rust::Error &) {
            error = QFileInfo::exists(folder) ? tr("You don't have permission to open this folder.") : tr("This folder doesn't exist.");
        }
        return [=, this] { if (number == m_folderRead) receiveList(std::move(*v), pod, error, wanted); };
    });
}
void Photos::receiveList(Listing v, const QStringList &subfolders, const QString &error, const QString &wanted)
{
    m_readingFolder = false;
    m_subfolders = subfolders;
    m_folderError = error;
    const QString previousValue = m_index >= 0 ? path() : wanted, previousKey = m_index >= 0 ? key(m_index) : QString();
    // The opened file may have an extension we do not list; it stays alone
    if (!m_overview && !previousValue.isEmpty() && std::none_of(v.begin(), v.end(), [r = toRust(previousValue)](const auto &f) { return f.path == r; }) && QFileInfo::exists(previousValue) && m_afterLoading.isEmpty()) {
        if (count() == 1) {
            Q_EMIT listChanged();
            return;
        }
    }
    const int before = m_index;
    m_index = -1;
    m_list.apply(std::move(v));
    m_grid.recompute();
    int i = m_afterLoading.isEmpty() ? -1 : find(m_afterLoading);
    const bool moveOn = i >= 0;
    if (moveOn)
        m_afterLoading.clear();
    else
        i = find(previousValue);
    if (i < 0 && before >= 0 && count() > 0)
        i = qMin(before, count() - 1);
    if (i >= 0 && !moveOn && key(i) == previousKey) {
        m_index = i;
        Q_EMIT indexChanged();
        if (!m_overview)
            for (const size_t k : core::plan(size_t(i), size_t(count()), m_back))
                prefetch(int(k), -int(k));
    } else if (i >= 0 && !moveOn && find(previousValue) == i && changed()) {
        // File changed outside but has unsaved edits: keep the edits
        m_index = i;
        Q_EMIT indexChanged();
    } else {
        setIndex(i, m_back);
        if (i < 0 && !m_overview) {
            m_overview = true;
            Q_EMIT overviewChanged();
        }
    }
    Q_EMIT listChanged();
}

// --- Shown photo

QString Photos::key(int i) const
{
    const auto &f = m_list.photos()[size_t(i)];
    return fromRust(f.path) + u'|' + QString::number(f.changed) + u'|' + QString::number(f.extent);
}
void Photos::reveal(int i)
{
    if (i < 0 || i >= count())
        return;
    const bool change = m_overview || i != m_index;
    if (m_overview) {
        m_overview = false;
        Q_EMIT overviewChanged();
    }
    if (change)
        setIndex(i, i < m_index);
}
bool Photos::offset(int how_many)
{
    const int i = qBound(0, m_index + how_many, count() - 1);
    if (m_index < 0 || i == m_index)
        return false;
    setIndex(i, how_many < 0);
    return true;
}
void Photos::setIndex(int i, bool back)
{
    m_index = i;
    m_back = back;
    delete std::exchange(m_motion, nullptr);
    m_original.reset();
    m_entire.reset();
    m_wantsWhole = false;
    m_recomputeAgain = m_newShape = false;
    m_sharpenLater.stop();
    m_shotCount = 0;
    blankEdits();
    load();
    loadInfo();
    Q_EMIT indexChanged();
}
void Photos::blankEdits()
{
    m_edits = core::new_edits(m_original ? quint32(m_original->size.width()) : 0, m_original ? quint32(m_original->size.height()) : 0);
    ++m_editsVersion;
    m_latestLight = 0;
    Q_EMIT editsChanged();
}
void Photos::load()
{
    if (m_index < 0 || m_overview) {
        m_loading = false;
        setImage({}, true);
        return;
    }
    const auto plan = core::plan(size_t(m_index), size_t(count()), m_back);
    QStringList wanted;
    for (const size_t k : plan)
        wanted << key(int(k));
    for (auto it = m_isRunning.begin(); it != m_isRunning.end();) {
        if (wanted.contains(it.key())) {
            ++it;
        } else {
            *it.value() = true;
            it = m_isRunning.erase(it);
        }
    }
    m_loading = true;
    m_longWait.start();
    int priority = 10;
    for (const size_t k : plan)
        prefetch(int(k), priority--);
    Q_EMIT imageChanged();
}
void Photos::prefetch(int i, int priority)
{
    const QString k = key(i);
    if (const ImagePtr o = m_doneImages.value(k)) {
        m_memory->used(toRust(k));
        if (i == m_index && m_loading)
            receive(k, o);
        return;
    }
    if (m_isRunning.contains(k))
        return;
    auto enough = std::make_shared<std::atomic_bool>(false);
    m_isRunning.insert(k, enough);
    doWork(m_decoders, priority, [this, k, enough, c = fromRust(m_list.photos()[size_t(i)].path), side = screenSide()]() -> std::function<void()> {
        if (*enough)
            return {};
        const ImagePtr o = Decoder::load(c, side);
        return [this, k, o, enough] {
            if (m_isRunning.value(k) == enough)
                m_isRunning.remove(k);
            m_doneImages.insert(k, o);
            for (const auto &gone : m_memory->insert(toRust(k), o->byte_count() + 1))
                m_doneImages.remove(fromRust(gone));
            receive(k, o);
        };
    });
}
void Photos::receive(const QString &k, const ImagePtr &o)
{
    if (m_index < 0 || m_overview || !m_loading || key(m_index) != k)
        return;
    m_loading = false;
    m_longWait.stop();
    m_original = o;
    // A broken file is not cached: it may still be downloading
    if (!o->error.isEmpty()) {
        m_doneImages.remove(k);
        m_memory->evict(toRust(k));
    }
    blankEdits();
    setImage(o, true);
    if (o->isMoving)
        runMotion();
}
void Photos::setImage(const ImagePtr &o, bool fresh)
{
    m_image = o;
    Q_EMIT imageChanged();
    if (fresh)
        Q_EMIT newImage();
}
void Photos::wantFilled()
{
    if (m_wantsWhole || !m_original || m_original->filled || m_loading)
        return;
    m_wantsWhole = true;
    if (m_readingWhole)
        return;
    m_readingWhole = true;
    const QString k = key(m_index);
    doWork(m_decoders, 9, [this, k, c = path()]() -> std::function<void()> {
        const ImagePtr o = Decoder::load(c, 0);
        return [this, k, o] {
            m_readingWhole = false;
            const bool applies = m_index >= 0 && !m_overview && key(m_index) == k;
            if (applies && m_wantsWhole && o->error.isEmpty()) {
                m_entire = o;
                if (changed())
                    revealEdited(true);
                else
                    setImage(o, false);
            } else if (!applies && m_wantsWhole) {
                m_wantsWhole = false;
                wantFilled();
            }
        };
    });
}

void Photos::runMotion()
{
    delete std::exchange(m_motion, nullptr);
    if (m_motionPaused || !isMoving() || m_overview)
        return;
    m_motion = new Motion(path(), this);
    connect(m_motion, &Motion::shot, this, [this, p = m_motion](const QImage &o) {
        if (p != m_motion || !isMoving())
            return;
        ++m_shotCount;
        auto n = std::make_shared<Picture>(*Decoder::fromShot(o));
        n->size = m_original->size;
        setImage(n, false);
    });
    m_motion->start(QThread::LowPriority);
}
void Photos::pauseMotion(bool halted)
{
    if (m_motionPaused == halted)
        return;
    m_motionPaused = halted;
    runMotion();
}

void Photos::loadInfo()
{
    m_details.clear();
    Q_EMIT infoChanged();
    if (m_index < 0)
        return;
    doWork(m_others, 0, [this, number = ++m_infoRead, c = path()]() -> std::function<void()> {
        const auto u = core::details(toRust(c));
        const QFileInfo f(c);
        const QLocale l;
        const auto time = [&l](const QDateTime &d) { return l.toString(d, tr("d MMMM yyyy, H:mm", "date and time a photo was taken")); };
        QVariantList v;
        const auto add = [&v](const QString &label, const QString &value) { if (!value.isEmpty()) v << QVariantMap{{u"label"_s, label}, {u"value"_s, value}}; };
        if (u.taken_at > 0)
            add(tr("Taken"), time(QDateTime::fromString(QString::number(u.taken_at), u"yyyyMMddHHmmss"_s)));
        else
            add(tr("Modified"), time(f.lastModified()));
        add(tr("File size"), l.formattedDataSize(f.size(), 1, QLocale::DataSizeSIFormat));
        add(tr("Type"), QMimeDatabase().mimeTypeForFile(f).comment());
        add(tr("Camera"), fromRust(u.camera));
        add(tr("Lens"), fromRust(u.lens));
        QStringList e;
        if (u.exposure > 0)
            e << (u.exposure < 0.4 ? tr("1/%1 s").arg(qRound(1 / u.exposure)) : tr("%1 s").arg(l.toString(u.exposure, 'g', 3)));
        if (u.aperture > 0)
            e << u"f/"_s + l.toString(u.aperture, 'g', 3);
        if (u.iso > 0)
            e << u"ISO "_s + QString::number(u.iso);
        add(tr("Exposure"), e.join(u" · "_s));
        if (u.focal_distance > 0)
            add(tr("Focal length"), tr("%1 mm").arg(l.toString(u.focal_distance, 'g', 4)));
        if (u.has_location)
            add(tr("Place"), u"%1° %2, %3° %4"_s.arg(l.toString(qAbs(u.breadth), 'f', 5), u.breadth < 0 ? tr("S") : tr("N"), l.toString(qAbs(u.len), 'f', 5), u.len < 0 ? tr("W") : tr("E")));
        add(tr("Folder"), f.absolutePath());
        return [this, number, v] {
            if (number != m_infoRead)
                return;
            m_details = v;
            Q_EMIT infoChanged();
        };
    });
}

// --- Edits

void Photos::turn(int quarter_turns)
{
    if (mayEdit()) { m_edits->turn(quarter_turns); newStatus(true); }
}
void Photos::flip(bool vertical)
{
    if (mayEdit()) { m_edits->flip(vertical); newStatus(true); }
}
void Photos::crop_to(const QRectF &v)
{
    if (!mayEdit())
        return;
    const QRect r = QRect(QPoint(qRound(v.left()), qRound(v.top())), QPoint(qRound(v.right()) - 1, qRound(v.bottom()) - 1)) & QRect(QPoint(0, 0), size());
    if (r.isEmpty())
        return;
    m_edits->crop_to(quint32(r.x()), quint32(r.y()), quint32(r.width()), quint32(r.height()));
    newStatus(true);
}
void Photos::light(int j, int k)
{
    if (!mayEdit() || (j == brightness() && k == contrast()))
        return;
    // One slider drag is one undo step; a pause or the other slider starts a new one
    const qint64 ted = QDateTime::currentMSecsSinceEpoch();
    const int co = j != brightness() ? 1 : 2;
    m_edits->light(j, k, co == m_latestWhat && ted - m_latestLight < 900);
    m_latestLight = ted;
    m_latestWhat = co;
    newStatus(false);
}
void Photos::back()
{
    if (mayEdit() && canUndo()) { m_edits->back(); m_latestLight = 0; newStatus(true); }
}
void Photos::again()
{
    if (mayEdit() && canRedo()) { m_edits->again(); m_latestLight = 0; newStatus(true); }
}
void Photos::discard()
{
    if (!m_original)
        return;
    const bool something = canUndo() || canRedo();
    m_recomputeAgain = m_newShape = false;
    m_sharpenLater.stop();
    blankEdits();
    if (something)
        setImage(m_entire ? m_entire : m_original, true);
}
void Photos::newStatus(bool tvar)
{
    ++m_editsVersion;
    m_newShape |= tvar;
    Q_EMIT editsChanged();
    // A zoomed huge image is recomputed from a smaller one, sharpened when the user stops
    if (m_entire)
        m_sharpenLater.start();
    revealEdited(false);
}
void Photos::revealEdited(bool sharp)
{
    // While dragging, compute one image at a time, then the latest
    if (m_recomputing) {
        m_recomputeAgain = true;
        return;
    }
    if (!m_original || !m_original->error.isEmpty())
        return;
    m_recomputing = true;
    const ImagePtr z = sharp && m_entire ? m_entire : m_original;
    doWork(m_others, 5, [this, z, status = m_edits->status(), change = changed(), photoKey = key(m_index), version = m_editsVersion]() -> std::function<void()> {
        const ImagePtr o = change ? Decoder::modify(*z, status) : z;
        return [this, o, photoKey, version] {
            m_recomputing = false;
            const bool applies = m_index >= 0 && m_original && key(m_index) == photoKey;
            if (applies && (version == m_editsVersion || (m_recomputeAgain && !m_newShape))) {
                const bool otherShape = size() != o->size;
                setImage(o, otherShape);
                m_newShape = false;
            }
            if (std::exchange(m_recomputeAgain, false))
                revealEdited(!m_sharpenLater.isActive());
        };
    });
}

// --- Saving

QUrl Photos::suggestedName() const
{
    if (m_index < 0)
        return {};
    const QFileInfo f(path());
    const QString suffix = Decoder::canSave(path()) ? f.suffix() : u"png"_s;
    for (int n = 1;; ++n) {
        const QString j = f.completeBaseName() + (n == 1 ? tr(" edited", "added to a file name") : tr(" edited %1").arg(n)) + u'.' + suffix;
        if (!QFileInfo::exists(f.dir().filePath(j)))
            return QUrl::fromLocalFile(f.dir().filePath(j));
    }
}
void Photos::save()
{
    if (m_index >= 0 && changed())
        saveTo(path());
}
void Photos::saveAs(const QUrl &destination)
{
    if (m_index < 0)
        return;
    if (!destination.isLocalFile()) {
        Q_EMIT jobError(tr("Pictures can be saved only to this computer."));
        return;
    }
    QString c = destination.toLocalFile();
    if (QFileInfo(c).suffix().isEmpty()) {
        c += u'.' + QFileInfo(suggestedName().toLocalFile()).suffix();
        if (QFileInfo::exists(c)) {
            Q_EMIT jobError(tr("A picture named %1 is already there. Choose another name.").arg(QFileInfo(c).fileName()));
            return;
        }
    }
    saveTo(c);
}
void Photos::saveTo(const QString &destination)
{
    if (m_saving)
        return;
    m_saving = true;
    Q_EMIT savingChanged();
    doWork(m_others, 8, [this, origin = path(), destination, status = m_edits->status(), change = changed(), version = m_editsVersion]() -> std::function<void()> {
        const QString error = Decoder::save(origin, destination, status, change);
        return [this, destination, error, version] {
            m_saving = false;
            if (error.isEmpty()) {
                if (version == m_editsVersion)
                    blankEdits();
                // New file content, even if time and size happen to match
                for (auto it = m_doneImages.begin(); it != m_doneImages.end();) {
                    if (it.key().startsWith(destination + u'|')) {
                        m_memory->evict(toRust(it.key()));
                        it = m_doneImages.erase(it);
                    } else {
                        ++it;
                    }
                }
                if (QFileInfo(destination).absolutePath() == m_folder) {
                    m_afterLoading = QFileInfo(destination).absoluteFilePath();
                    loadList(m_afterLoading);
                } else if (m_original) {
                    setImage(m_original, true);
                }
            }
            Q_EMIT savingChanged();
            if (error.isEmpty())
                Q_EMIT saved(QFileInfo(destination).fileName());
            else
                Q_EMIT jobError(error);
        };
    });
}

// --- Trash, clipboard, wallpaper

void Photos::toTrash(const QList<int> &indexes)
{
    QList<QUrl> co;
    for (const int i : indexes)
        if (const QUrl u = photoAddress(i); u.isValid())
            co << u;
    if (co.isEmpty())
        return;
    auto *j = KIO::trash(co, KIO::HideProgressInfo);
    j->setUiDelegate(nullptr);
    auto destination = std::make_shared<QList<QUrl>>();
    connect(j, &KIO::CopyJob::copyingDone, this, [destination](KIO::Job *, const QUrl &, const QUrl &goal) { *destination << goal; });
    connect(j, &KJob::result, this, [this, destination, co](KJob *j) {
        if (!destination->isEmpty()) {
            m_inTrash = *destination;
            m_fromTrash = co.first().toLocalFile();
            Q_EMIT trashChanged();
            Q_EMIT stashed(int(destination->size()), co.first().fileName());
            loadList({});
        }
        if (j->error())
            Q_EMIT jobError(tr("Moving to the trash didn't work: %1").arg(j->errorString()));
    });
}
void Photos::restoreFromTrash()
{
    if (m_inTrash.isEmpty())
        return;
    auto *j = KIO::restoreFromTrash(m_inTrash, KIO::HideProgressInfo);
    j->setUiDelegate(nullptr);
    m_inTrash.clear();
    Q_EMIT trashChanged();
    connect(j, &KJob::result, this, [this](KJob *j) {
        if (j->error())
            Q_EMIT jobError(tr("Restoring from the trash didn't work: %1").arg(j->errorString()));
        else
            m_afterLoading = m_fromTrash;
        loadList({});
    });
}

void Photos::copy()
{
    if (m_index < 0 || !hasImage())
        return;
    doWork(m_others, 6, [this, c = path(), status = m_edits->status(), change = changed(), isVector = m_image->isVector]() -> std::function<void()> {
        QString error;
        const QImage o = Decoder::entire(c, change && !isVector ? &status : nullptr, &error);
        return [this, o, c, change, error] {
            if (o.isNull()) {
                Q_EMIT jobError(error);
                return;
            }
            auto *m = new QMimeData;
            m->setImageData(o);
            // The file manager gets the file; with unsaved edits, only the image
            if (!change)
                m->setUrls({QUrl::fromLocalFile(c)});
            QGuiApplication::clipboard()->setMimeData(m);
            Q_EMIT copied();
        };
    });
}

void Photos::copyFiles(const QList<int> &indexes)
{
    QList<QUrl> co;
    for (const int i : indexes)
        if (const QUrl u = photoAddress(i); u.isValid())
            co << u;
    if (co.isEmpty())
        return;
    auto *m = new QMimeData;
    m->setUrls(co);
    QGuiApplication::clipboard()->setMimeData(m);
    Q_EMIT copied();
}

void Photos::asWallpaper()
{
    if (m_index < 0 || !hasImage())
        return;
    doWork(m_others, 6, [this, c = path(), status = m_edits->status(), change = changed(), isVector = m_image->isVector]() -> std::function<void()> {
        QImageReader r(c);
        const QByteArray f = r.format();
        const QSize s = r.size();
        // Wallpaper needs common formats, no EXIF rotation or huge images; make a copy for those
        QUrl address = QUrl::fromLocalFile(c);
        if (change || (f != "jpeg" && f != "png") || r.transformation() != QImageIOHandler::TransformationNone || qint64(s.width()) * s.height() > 40'000'000) {
            QString error;
            QImage o = Decoder::entire(c, change && !isVector ? &status : nullptr, &error);
            if (o.isNull())
                return [this, error] { Q_EMIT jobError(error); };
            if (qMax(o.width(), o.height()) > 3840)
                o = o.scaled(3840, 3840, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/" PROJECT_ID "/wallpapers"_s;
            QDir().mkpath(folder);
            // Different content gets a different name, or the desktop would not notice
            const QByteArray fingerprint = QCryptographicHash::hash({reinterpret_cast<const char *>(o.constBits()), o.sizeInBytes()}, QCryptographicHash::Md5).toHex().left(16);
            QSaveFile v(folder + u'/' + QString::fromLatin1(fingerprint) + (o.hasAlphaChannel() ? u".png"_s : u".jpg"_s));
            QImageWriter w(&v, o.hasAlphaChannel() ? "png" : "jpeg");
            w.setQuality(o.hasAlphaChannel() ? -1 : 93);
            if (!v.open(QFile::WriteOnly) || !w.write(o) || !v.commit())
                return [this, ch = v.errorString()] { Q_EMIT jobError(tr("The wallpaper can't be saved: %1").arg(ch)); };
            address = QUrl::fromLocalFile(v.fileName());
        }
        return [this, address] { Q_EMIT wallpaperReady(address); };
    });
}

void Photos::keepAwake(bool yes)
{
    // Keeps the screen on during a slideshow
    const auto call = [](const QString &method_name, const QVariantList &a) {
        auto m = QDBusMessage::createMethodCall(u"org.freedesktop.ScreenSaver"_s, u"/ScreenSaver"_s, u"org.freedesktop.ScreenSaver"_s, method_name);
        m.setArguments(a);
        return QDBusConnection::sessionBus().asyncCall(m);
    };
    m_wantsAwake = yes;
    if (yes && !m_awakeCookie) {
        auto *w = new QDBusPendingCallWatcher(call(u"Inhibit"_s, {QGuiApplication::applicationDisplayName(), tr("Slideshow")}), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            if (const QDBusPendingReply<uint> o = *w; o.isValid())
                m_awakeCookie = o.value();
            w->deleteLater();
            if (!m_wantsAwake)
                keepAwake(false);
        });
    } else if (!yes && m_awakeCookie) {
        call(u"UnInhibit"_s, {std::exchange(m_awakeCookie, 0u)});
    }
}
void Photos::saveOptions()
{
    QDir().mkpath(QFileInfo(optionsFile()).absolutePath());
    QSettings v(optionsFile(), QSettings::IniFormat);
    v.setValue("infoSidebar"_L1, m_infoSidebar);
    v.setValue("pas"_L1, m_ribbon);
}
