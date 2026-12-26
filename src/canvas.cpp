// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas.h"
#include <QHash>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGSimpleTextureNode>
#include <algorithm>

namespace {
constexpr int Tile = 512;
constexpr int PerShot = 12;
constexpr qreal Most = 16;
constexpr qreal MinSide = 32;

struct Key {
    int level, x, y;
    bool operator==(const Key &) const = default;
};
size_t qHash(const Key &k, size_t s) { return qHashMulti(s, k.level, k.x, k.y); }

struct Root : QSGNode {
    quint64 version = 0;
    QRgb checkerA = 0, checkerB = 0;
    QSGImageNode *checker = nullptr;
    QSGNode *backdrop = new QSGNode, *detail = new QSGNode;
    QSGImageNode *entire = nullptr;
    QHash<Key, QSGImageNode *> tile;
    Root() { appendChildNode(backdrop); appendChildNode(detail); }
    void discardTiles()
    {
        for (auto *d : std::as_const(tile)) { detail->removeChildNode(d); delete d; }
        tile.clear();
        if (entire) { backdrop->removeChildNode(entire); delete std::exchange(entire, nullptr); }
    }
};
}

Canvas::Canvas(QQuickItem *owner) : QQuickItem(owner)
{
    setFlag(ItemHasContents);
    setClip(true);
    connect(this, &Canvas::checkerboardChanged, this, &QQuickItem::update);
    connect(this, &Canvas::marginChanged, this, &Canvas::align);
}
void Canvas::setPhotos(Photos *f)
{
    if (m_photos == f)
        return;
    m_photos = f;
    connect(f, &Photos::imageChanged, this, [this] {
        const ImagePtr o = m_photos->hasImage() ? m_photos->image() : ImagePtr();
        if (o == m_image)
            return;
        m_image = o;
        ++m_version;
        if (o && o->size != m_size) {
            m_size = o->size;
            m_fitWindow = true;
        }
        align();
    });
    connect(f, &Photos::newImage, this, &Canvas::wholePhoto);
    Q_EMIT photosChanged();
}
qreal Canvas::density() const { return window() ? window()->effectiveDevicePixelRatio() : 1; }
qreal Canvas::windowScaleFactor() const
{
    if (m_size.isEmpty() || width() <= 0 || height() <= 0)
        return 1;
    const qreal m = qMin(qMax(1.0, width() - 2 * m_margin) / m_size.width(), qMax(1.0, height() - 2 * m_margin) / m_size.height()) * density();
    // A small photo is not upscaled, a vector SVG is
    return m_image && m_image->isVector ? m : qMin(m, 1.0);
}
QRectF Canvas::spot() const
{
    const qreal m = m_scaleFactor / density();
    const QSizeF s(m_size.width() * m, m_size.height() * m);
    // Snap to device pixels, or the photo blurs at 100 %
    const auto whole = [h = density()](qreal x) { return std::round(x * h) / h; };
    return {whole(width() / 2 - m_center.x() * m), whole(height() / 2 - m_center.y() * m), s.width(), s.height()};
}
bool Canvas::fits() const
{
    const QRectF r = spot();
    return r.width() <= width() + 1 && r.height() <= height() + 1;
}
void Canvas::align()
{
    if (m_fitWindow)
        m_scaleFactor = windowScaleFactor();
    const qreal m = m_scaleFactor / density();
    // Smaller than the canvas is centered, larger leaves no gap at the edge
    const auto axis = [m](qreal center, qreal whole, qreal spot) {
        const qreal half = spot / 2 / m;
        return whole <= 2 * half ? whole / 2 : qBound(half, center, whole - half);
    };
    m_center = {axis(m_center.x(), m_size.width(), width()), axis(m_center.y(), m_size.height(), height())};
    if (m_image && !m_image->filled && m_size.width() * m_scaleFactor > m_image->levels.first().width() * 1.05)
        m_photos->wantFilled();
    if (m_photos) {
        const QRectF r = mapRectToScene(spot());
        m_photos->setView(QStringLiteral("percent=%1 fitWindow=%2 spot=%3,%4,%5,%6").arg(percent()).arg(m_fitWindow ? QLatin1String("true") : QLatin1String("false")).arg(qRound(r.x())).arg(qRound(r.y())).arg(qRound(r.width())).arg(qRound(r.height())));
    }
    Q_EMIT viewChanged();
    update();
}
void Canvas::zoom_in(qreal x, qreal y, qreal times) { setScaleFactor(x, y, m_scaleFactor * times); }
void Canvas::setScaleFactor(qreal x, qreal y, qreal scaleFactor)
{
    if (!m_image || m_size.isEmpty())
        return;
    const qreal window = windowScaleFactor();
    const qreal least = qMin(window, MinSide * density() / qMax(m_size.width(), m_size.height()));
    // Stop at actual size so the wheel can hit it
    if ((m_scaleFactor < 0.999 && scaleFactor > 1.001) || (m_scaleFactor > 1.001 && scaleFactor < 0.999))
        scaleFactor = 1;
    scaleFactor = qBound(qMin(least, 1.0), scaleFactor, qMax(Most, window));
    const QPointF fromCenter(x - width() / 2, y - height() / 2);
    const QPointF pt = m_center + fromCenter * density() / m_scaleFactor;
    m_scaleFactor = scaleFactor;
    m_fitWindow = qAbs(scaleFactor - window) < 0.001 * window;
    m_center = pt - fromCenter * density() / m_scaleFactor;
    align();
}
void Canvas::wholePhoto()
{
    m_fitWindow = true;
    align();
}
void Canvas::toggle(qreal x, qreal y)
{
    if (!m_fitWindow)
        wholePhoto();
    else
        // A small photo is already at actual size, zoom in
        setScaleFactor(x, y, windowScaleFactor() < 0.999 ? 1 : 2 * m_scaleFactor);
}
void Canvas::drag(qreal dx, qreal dy)
{
    m_center -= QPointF(dx, dy) * density() / m_scaleFactor;
    align();
}
void Canvas::geometryChange(const QRectF &freshOne, const QRectF &former)
{
    QQuickItem::geometryChange(freshOne, former);
    if (freshOne.size() != former.size())
        align();
}
void Canvas::itemChange(ItemChange change, const ItemChangeData &data)
{
    QQuickItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || (change == ItemSceneChange && data.window))
        align();
}

QSGNode *Canvas::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    if (!m_image || m_image->levels.isEmpty() || width() <= 0 || height() <= 0) {
        delete old;
        return nullptr;
    }
    auto *k = static_cast<Root *>(old);
    if (!k)
        k = new Root;
    if (k->version != m_version) {
        k->discardTiles();
        k->version = m_version;
    }
    const QRectF goal = spot(), shown = goal & QRectF(0, 0, width(), height());
    const auto texture = [this](const QImage &o) { return window()->createTextureFromImage(o, m_image->transparent ? QQuickWindow::TextureHasAlphaChannel : QQuickWindow::TextureIsOpaque); };

    // Checkerboard under a transparent photo, only where visible
    if (k->checker && (!m_image->transparent || k->checkerA != m_checkerA.rgba() || k->checkerB != m_checkerB.rgba())) {
        k->removeChildNode(k->checker);
        delete std::exchange(k->checker, nullptr);
    }
    if (m_image->transparent) {
        if (!k->checker) {
            QImage s(32, 32, QImage::Format_RGB32);
            for (int y = 0; y < 32; ++y)
                for (int x = 0; x < 32; ++x)
                    s.setPixelColor(x, y, (x / 16 + y / 16) % 2 ? m_checkerA : m_checkerB);
            k->checkerA = m_checkerA.rgba();
            k->checkerB = m_checkerB.rgba();
            k->checker = window()->createImageNode();
            auto *t = window()->createTextureFromImage(s);
            t->setHorizontalWrapMode(QSGTexture::Repeat);
            t->setVerticalWrapMode(QSGTexture::Repeat);
            k->checker->setTexture(t);
            k->checker->setOwnsTexture(true);
            k->prependChildNode(k->checker);
        }
        k->checker->setRect(shown);
        k->checker->setSourceRect(QRectF(0, 0, shown.width() * 2, shown.height() * 2));
    }

    // Smallest level that still has enough pixels
    const auto &u = m_image->levels;
    int n = 0;
    while (n + 1 < u.size() && u[n + 1].width() >= goal.width() * density() * 0.98)
        ++n;
    const QImage &o = u[n];
    const qreal mx = goal.width() / o.width(), my = goal.height() / o.height();
    const auto filterMode = m_scaleFactor >= 3 && !m_image->isVector ? QSGTexture::Nearest : QSGTexture::Linear;
    const QRect span(QPoint(int((shown.left() - goal.left()) / mx) / Tile, int((shown.top() - goal.top()) / my) / Tile),
                       QPoint(qMin(o.width() - 1, int((shown.right() - goal.left()) / mx)) / Tile, qMin(o.height() - 1, int((shown.bottom() - goal.top()) / my)) / Tile));
    for (auto it = k->tile.begin(); it != k->tile.end();) {
        if (it.key().level == n && span.adjusted(-1, -1, 1, 1).contains(it.key().x, it.key().y)) {
            ++it;
        } else {
            k->detail->removeChildNode(it.value());
            delete it.value();
            it = k->tile.erase(it);
        }
    }
    int uploaded = 0;
    bool isMissing = false;
    if (!shown.isEmpty())
        for (int y = span.top(); y <= span.bottom(); ++y)
            for (int x = span.left(); x <= span.right(); ++x) {
                if (k->tile.contains({n, x, y}))
                    continue;
                // An animated image changes whole, tile by tile it would tear
                if (uploaded >= PerShot && !m_image->isMoving) {
                    isMissing = true;
                    continue;
                }
                auto *d = window()->createImageNode();
                d->setTexture(texture(o.copy(QRect(x * Tile, y * Tile, Tile, Tile) & o.rect())));
                d->setOwnsTexture(true);
                k->detail->appendChildNode(d);
                k->tile.insert({n, x, y}, d);
                ++uploaded;
            }
    for (auto it = k->tile.begin(); it != k->tile.end(); ++it) {
        const QRect z = QRect(it.key().x * Tile, it.key().y * Tile, Tile, Tile) & o.rect();
        it.value()->setRect(QRectF(QPointF(goal.left() + z.left() * mx, goal.top() + z.top() * my), QPointF(goal.left() + (z.left() + z.width()) * mx, goal.top() + (z.top() + z.height()) * my)));
        it.value()->setSourceRect(QRectF(QPointF(0, 0), z.size()));
        it.value()->setFiltering(filterMode);
    }
    // While tiles are missing, a small copy is drawn underneath; else transparency draws twice
    if (isMissing) {
        if (!k->entire) {
            k->entire = window()->createImageNode();
            k->entire->setTexture(texture(u.last()));
            k->entire->setOwnsTexture(true);
            k->entire->setFiltering(QSGTexture::Linear);
            k->backdrop->appendChildNode(k->entire);
        }
        k->entire->setRect(goal);
        k->entire->setSourceRect(QRectF(QPointF(0, 0), u.last().size()));
        QMetaObject::invokeMethod(this, &QQuickItem::update, Qt::QueuedConnection);
    } else if (k->entire) {
        k->backdrop->removeChildNode(k->entire);
        delete std::exchange(k->entire, nullptr);
    }
    return k;
}
