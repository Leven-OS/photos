// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "photos.h"
#include "previews.h"
#include <QLocale>

QVariant List::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= rowCount())
        return {};
    const auto &f = m_photos[size_t(i.row())];
    switch (role) {
    case Qt::UserRole: return Previews::address(fromRust(f.path), f.changed);
    case Qt::UserRole + 1: return fromRust(f.label);
    case Qt::UserRole + 2: return QUrl::fromLocalFile(fromRust(f.path));
    }
    return {};
}

QVariant Grid::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= rowCount())
        return {};
    const auto &r = m_lines[size_t(i.row())];
    if (role == Qt::UserRole) {
        if (r.count)
            return QString();
        QString m = QLocale().standaloneMonthName(r.month) + QLatin1Char(' ') + QString::number(r.year);
        m[0] = m[0].toUpper();
        return m;
    }
    QVariantList v;
    for (size_t k = r.od; k < r.od + r.count; ++k) {
        const QModelIndex x = m_list->index(int(k));
        v << QVariantMap{{QStringLiteral("number"), int(k)}, {QStringLiteral("preview"), m_list->data(x, Qt::UserRole)}, {QStringLiteral("label"), m_list->data(x, Qt::UserRole + 1)}, {QStringLiteral("address"), m_list->data(x, Qt::UserRole + 2)}};
    }
    return v;
}
void Grid::setColumnCount(int n)
{
    n = qMax(1, n);
    if (n == m_columnCount)
        return;
    m_columnCount = n;
    recompute();
    Q_EMIT columnCountChanged();
}
void Grid::recompute()
{
    beginResetModel();
    m_lines = core::lines(m_list->photos(), size_t(m_columnCount));
    endResetModel();
}
int Grid::photoRow(int index) const
{
    for (size_t i = 0; i < m_lines.size(); ++i)
        if (m_lines[i].count && size_t(index) < m_lines[i].od + m_lines[i].count)
            return int(i);
    return 0;
}
int Grid::vertical(int index, int direction) const
{
    const int here = photoRow(index);
    if (here >= rowCount() || index < 0)
        return index;
    const int column = index - int(m_lines[size_t(here)].od);
    for (int i = here + direction; i >= 0 && i < rowCount(); i += direction)
        if (const auto &r = m_lines[size_t(i)]; r.count)
            return int(r.od) + qMin(column, int(r.count) - 1);
    return index;
}

void Motion::run()
{
    try {
        auto a = core::open_animation(toRust(m_path));
        while (!isInterruptionRequested() && a->following()) {
            const auto d = a->data();
            const QImage o = QImage(d.data(), int(a->breadth()), int(a->tallness()), qsizetype(a->breadth()) * 4, QImage::Format_RGBA8888).convertToFormat(QImage::Format_ARGB32_Premultiplied);
            Q_EMIT shot(o);
            // Sleep in small steps so closing does not wait for a slow frame
            for (quint32 remaining = a->delay(); remaining > 0 && !isInterruptionRequested();) {
                const quint32 t = qMin(remaining, 50u);
                msleep(t);
                remaining -= t;
            }
        }
    } catch (const rust::Error &e) {
        qWarning("Animace: %s", e.what());
    }
}
