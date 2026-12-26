// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "photos.h"
#include <QColor>
#include <QQuickItem>

// Photo canvas; draws only visible tiles at the needed scale, so huge images stay fast
class Canvas : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(Photos *photos READ photos WRITE setPhotos NOTIFY photosChanged REQUIRED)
    Q_PROPERTY(bool fitWindow READ fitWindow NOTIFY viewChanged)
    Q_PROPERTY(int percent READ percent NOTIFY viewChanged)
    // Where the photo lies on the canvas, even beyond its edge
    Q_PROPERTY(QRectF spot READ spot NOTIFY viewChanged)
    Q_PROPERTY(bool fits READ fits NOTIFY viewChanged)
    Q_PROPERTY(int margin MEMBER m_margin NOTIFY marginChanged)
    Q_PROPERTY(QColor checkerA MEMBER m_checkerA NOTIFY checkerboardChanged)
    Q_PROPERTY(QColor checkerB MEMBER m_checkerB NOTIFY checkerboardChanged)
public:
    explicit Canvas(QQuickItem *owner = nullptr);
    Photos *photos() const { return m_photos; }
    void setPhotos(Photos *f);
    bool fitWindow() const { return m_fitWindow; }
    int percent() const { return qRound(m_scaleFactor * 100); }
    QRectF spot() const;
    bool fits() const;
    Q_INVOKABLE void zoom_in(qreal x, qreal y, qreal times);
    Q_INVOKABLE void setScaleFactor(qreal x, qreal y, qreal scaleFactor);
    Q_INVOKABLE void wholePhoto();
    // Double click: toggles between fit and actual size
    Q_INVOKABLE void toggle(qreal x, qreal y);
    Q_INVOKABLE void drag(qreal dx, qreal dy);
Q_SIGNALS:
    void photosChanged();
    void viewChanged();
    void marginChanged();
    void checkerboardChanged();
protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &freshOne, const QRectF &former) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
private:
    qreal density() const;
    qreal windowScaleFactor() const;
    void align();
    Photos *m_photos = nullptr;
    ImagePtr m_image;
    QSize m_size;
    qreal m_scaleFactor = 1;
    QPointF m_center;
    bool m_fitWindow = true;
    int m_margin = 0;
    quint64 m_version = 0;
    QColor m_checkerA, m_checkerB;
};
