// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "decoder.h"
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <atomic>
#include <functional>

using Listing = rust::Vec<core::Photo>;

class List : public QAbstractListModel
{
    Q_OBJECT
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &r = {}) const override { return r.isValid() ? 0 : int(m_photos.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole, "preview"}, {Qt::UserRole + 1, "label"}, {Qt::UserRole + 2, "address"}}; }
    void apply(Listing v) { beginResetModel(); m_photos = std::move(v); endResetModel(); }
    const Listing &photos() const { return m_photos; }
private:
    Listing m_photos;
};

class Grid : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int column_count READ column_count WRITE setColumnCount NOTIFY columnCountChanged)
public:
    explicit Grid(List *s, QObject *parent) : QAbstractListModel(parent), m_list(s) {}
    int rowCount(const QModelIndex &r = {}) const override { return r.isValid() ? 0 : int(m_lines.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole, "headline"}, {Qt::UserRole + 1, "photos"}}; }
    int column_count() const { return m_columnCount; }
    void setColumnCount(int n);
    void recompute();
    Q_INVOKABLE int photoRow(int index) const;
    Q_INVOKABLE int firstPhoto(int line) const { return line < 0 || line >= rowCount() ? -1 : int(m_lines[size_t(line)].od); }
    Q_INVOKABLE int vertical(int index, int direction) const;
Q_SIGNALS:
    void columnCountChanged();
private:
    List *m_list;
    rust::Vec<core::Line> m_lines;
    int m_columnCount = 4;
};

// Animated image: its own thread prepares frames, one ahead
class Motion : public QThread
{
    Q_OBJECT
public:
    Motion(const QString &path, QObject *parent) : QThread(parent), m_path(path) {}
    ~Motion() override { requestInterruption(); wait(); }
Q_SIGNALS:
    void shot(const QImage &image);
protected:
    void run() override;
private:
    QString m_path;
};

class Photos : public QObject
{
    Q_OBJECT
    Q_PROPERTY(List *list READ list CONSTANT)
    Q_PROPERTY(Grid *grid READ grid CONSTANT)
    Q_PROPERTY(bool overview READ overview NOTIFY overviewChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QString folderTitle READ folderTitle NOTIFY folderChanged)
    Q_PROPERTY(QUrl folderAddress READ folderAddress NOTIFY folderChanged)
    Q_PROPERTY(QStringList subfolders READ subfolders NOTIFY listChanged)
    Q_PROPERTY(bool readingFolder READ readingFolder NOTIFY listChanged)
    Q_PROPERTY(QString folderError READ folderError NOTIFY listChanged)
    Q_PROPERTY(int count READ count NOTIFY listChanged)
    Q_PROPERTY(int index READ index NOTIFY indexChanged)
    Q_PROPERTY(QString label READ label NOTIFY indexChanged)
    Q_PROPERTY(QUrl address READ address NOTIFY indexChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY imageChanged)
    Q_PROPERTY(bool hasImage READ hasImage NOTIFY imageChanged)
    Q_PROPERTY(QString error READ error NOTIFY imageChanged)
    Q_PROPERTY(QSize size READ size NOTIFY imageChanged)
    Q_PROPERTY(bool editable READ editable NOTIFY imageChanged)
    Q_PROPERTY(bool isMoving READ isMoving NOTIFY imageChanged)
    Q_PROPERTY(QVariantList details READ details NOTIFY infoChanged)
    Q_PROPERTY(bool changed READ changed NOTIFY editsChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY editsChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY editsChanged)
    Q_PROPERTY(int brightness READ brightness NOTIFY editsChanged)
    Q_PROPERTY(int contrast READ contrast NOTIFY editsChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged)
    Q_PROPERTY(bool canRestoreTrash READ canRestoreTrash NOTIFY trashChanged)
    Q_PROPERTY(bool infoSidebar READ infoSidebar WRITE setInfoSidebar NOTIFY optionsChanged)
    Q_PROPERTY(bool pas READ pas WRITE setRibbon NOTIFY optionsChanged)
public:
    explicit Photos(QObject *parent = nullptr);
    ~Photos() override;

    List *list() { return &m_list; }
    Grid *grid() { return &m_grid; }
    bool overview() const { return m_overview; }
    QString folder() const { return m_folder; }
    QUrl folderAddress() const { return QUrl::fromLocalFile(m_folder); }
    QString folderTitle() const;
    QStringList subfolders() const { return m_subfolders; }
    bool readingFolder() const { return m_readingFolder; }
    QString folderError() const { return m_folderError; }
    int count() const { return m_list.rowCount(); }
    int index() const { return m_index; }
    QString label() const { return m_index < 0 ? QString() : fromRust(photo().label); }
    QUrl address() const { return m_index < 0 ? QUrl() : QUrl::fromLocalFile(path()); }
    bool loading() const { return m_loading; }
    bool hasImage() const { return m_image && m_image->error.isEmpty(); }
    QString error() const { return m_image ? m_image->error : QString(); }
    QSize size() const { return hasImage() ? m_image->size : QSize(); }
    bool editable() const { return hasImage() && m_image->editable; }
    bool isMoving() const { return hasImage() && m_image->isMoving; }
    QVariantList details() const { return m_details; }
    bool changed() const { return m_edits->changed(); }
    bool canUndo() const { return m_edits->can_undo(); }
    bool canRedo() const { return m_edits->can_redo(); }
    int brightness() const { return m_edits->status().brightness; }
    int contrast() const { return m_edits->status().contrast; }
    bool saving() const { return m_saving; }
    bool canRestoreTrash() const { return !m_inTrash.isEmpty(); }
    bool infoSidebar() const { return m_infoSidebar; }
    bool pas() const { return m_ribbon; }
    void setInfoSidebar(bool yes) { m_infoSidebar = yes; Q_EMIT optionsChanged(); }
    void setRibbon(bool yes) { m_ribbon = yes; Q_EMIT optionsChanged(); }

    ImagePtr image() const { return m_image; }
    void wantFilled();
    void setView(const QString &description);

    Q_INVOKABLE void begin(const QStringList &arguments);
    Q_INVOKABLE void open_up(const QUrl &address);
    Q_INVOKABLE void openFolder(const QString &path);
    Q_INVOKABLE void parentFolder();
    Q_INVOKABLE void revealOverview();
    Q_INVOKABLE void reveal(int index);
    // Moves by how_many, stops at the edge; returns whether it moved
    Q_INVOKABLE bool offset(int how_many);
    Q_INVOKABLE void turn(int quarter_turns);
    Q_INVOKABLE void flip(bool vertical);
    Q_INVOKABLE void crop_to(const QRectF &cutout);
    Q_INVOKABLE void light(int brightness, int contrast);
    Q_INVOKABLE void back();
    Q_INVOKABLE void again();
    Q_INVOKABLE void discard();
    Q_INVOKABLE void save();
    Q_INVOKABLE void saveAs(const QUrl &destination);
    Q_INVOKABLE QUrl suggestedName() const;
    Q_INVOKABLE void toTrash(const QList<int> &indexes);
    Q_INVOKABLE void restoreFromTrash();
    Q_INVOKABLE void copy();
    Q_INVOKABLE void copyFiles(const QList<int> &indexes);
    Q_INVOKABLE void asWallpaper();
    Q_INVOKABLE QUrl photoAddress(int index) const;
    Q_INVOKABLE QList<int> indexes(const QList<QUrl> &addresses) const;
    Q_INVOKABLE void keepAwake(bool yes);
    Q_INVOKABLE void saveOptions();
    Q_INVOKABLE void pauseMotion(bool halted);
Q_SIGNALS:
    void overviewChanged();
    void folderChanged();
    void listChanged();
    void indexChanged();
    void imageChanged();
    void newImage();
    void infoChanged();
    void editsChanged();
    void savingChanged();
    void trashChanged();
    void optionsChanged();
    void jobError(const QString &text);
    void saved(const QString &label);
    void stashed(int count, const QString &label);
    void copied();
    void wallpaperReady(const QUrl &address);
private:
    const core::Photo &photo() const { return m_list.photos()[size_t(m_index)]; }
    QString path() const { return fromRust(photo().path); }
    QString key(int index) const;
    int find(const QString &path) const;
    // An edit made during saving would be discarded when it finishes
    bool mayEdit() const { return editable() && !m_saving; }
    void loadList(const QString &wanted, bool first = false);
    void receiveList(Listing v, const QStringList &subfolders, const QString &error, const QString &wanted);
    void setIndex(int index, bool back);
    void load();
    void prefetch(int index, int priority);
    void receive(const QString &key, const ImagePtr &o);
    void setImage(const ImagePtr &o, bool fresh);
    void revealEdited(bool sharp);
    void newStatus(bool tvar);
    void blankEdits();
    void loadInfo();
    void runMotion();
    void saveTo(const QString &destination);
    void announce();
    void doWork(QThreadPool &kde, int priority, std::function<std::function<void()>()> work);

    List m_list;
    Grid m_grid;
    QFileSystemWatcher m_watcher;
    QTimer m_folderChange, m_longWait, m_sharpenLater, m_notice;
    QThreadPool m_decoders, m_others;
    QString m_folder, m_folderError, m_view;
    QStringList m_subfolders;
    bool m_overview = true, m_byDate = true, m_readingFolder = false, m_loading = false, m_saving = false, m_back = false;
    int m_index = -1;
    quint64 m_folderRead = 0, m_infoRead = 0, m_editsVersion = 0;
    QHash<QString, ImagePtr> m_doneImages;
    QHash<QString, std::shared_ptr<std::atomic_bool>> m_isRunning;
    rust::Box<core::Memory> m_memory;
    ImagePtr m_original;
    ImagePtr m_entire;
    ImagePtr m_image;
    bool m_wantsWhole = false, m_readingWhole = false, m_recomputing = false, m_recomputeAgain = false, m_newShape = false;
    rust::Box<core::Edits> m_edits;
    qint64 m_latestLight = 0;
    int m_latestWhat = 0;
    QVariantList m_details;
    Motion *m_motion = nullptr;
    bool m_motionPaused = false;
    int m_shotCount = 0;
    QList<QUrl> m_inTrash;
    QString m_afterLoading;
    QString m_fromTrash;
    uint m_awakeCookie = 0;
    bool m_wantsAwake = false, m_infoSidebar = false, m_ribbon = true;
};
