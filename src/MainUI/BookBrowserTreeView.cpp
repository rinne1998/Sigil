#include <QApplication>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QTimer>

#include "MainUI/BookBrowserTreeView.h"
#include "Misc/ImagePreviewService.h"
#include "ResourceObjects/Resource.h"

namespace
{

constexpr int IMAGE_PREVIEW_DELAY_MS = 150;

QString formatPreviewFileSize(qint64 bytes)
{
    if (bytes < 1024) {
        return QString("%1 B").arg(bytes);
    }

    double size = bytes / 1024.0;
    QString unit = "KB";
    if (size >= 1024.0) {
        size /= 1024.0;
        unit = "MB";
    }
    if (size >= 1024.0) {
        size /= 1024.0;
        unit = "GB";
    }

    return QString("%1 %2").arg(QString::number(size, 'f', size < 10.0 ? 1 : 0), unit);
}

QString formatPreviewInfo(const QSize &pixel_size, qint64 file_size)
{
    const QString dimensions = pixel_size.isEmpty()
        ? QString("Unknown px")
        : QString("%1 x %2 px").arg(pixel_size.width()).arg(pixel_size.height());
    return QString("%1 | %2").arg(dimensions, formatPreviewFileSize(file_size));
}

QPixmap imagePreviewWithInfoBar(const ImagePreviewData &preview,
                                const QFont &font,
                                const QPalette &palette)
{
    const QString info = formatPreviewInfo(preview.pixelSize, preview.fileSize);
    const QFontMetrics font_metrics(font);
    const int horizontal_padding = 12;
    const int info_height = font_metrics.height() + 10;
    const int width = qMax(preview.image.width(),
                           font_metrics.horizontalAdvance(info) + horizontal_padding * 2);
    const int height = preview.image.height() + info_height;

    QPixmap pixmap(width, height);
    pixmap.fill(palette.base().color());

    QPainter painter(&pixmap);
    const int image_x = (width - preview.image.width()) / 2;
    painter.drawImage(image_x, 0, preview.image);

    const QRect info_rect(0, preview.image.height(), width, info_height);
    painter.fillRect(info_rect, palette.window().color());
    painter.setPen(palette.mid().color());
    painter.drawLine(info_rect.topLeft(), info_rect.topRight());
    painter.setFont(font);
    painter.setPen(palette.text().color());
    painter.drawText(info_rect.adjusted(horizontal_padding, 0, -horizontal_padding, 0),
                     Qt::AlignCenter, info);
    return pixmap;
}

QPoint imagePreviewPopupPosition(const QRect &anchor_global, const QSize &popup_size)
{
    constexpr int gap = 12;
    constexpr int margin = 8;

    QScreen *screen = QGuiApplication::screenAt(anchor_global.center());
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (!screen) {
        return QPoint(anchor_global.right() + gap, anchor_global.top());
    }

    const QRect available = screen->availableGeometry().adjusted(margin, margin, -margin, -margin);
    const int available_right = available.x() + available.width();
    const int available_bottom = available.y() + available.height();
    const int max_x = available.x() + qMax(0, available.width() - popup_size.width());
    const int max_y = available.y() + qMax(0, available.height() - popup_size.height());

    int x = anchor_global.right() + gap;
    if (x + popup_size.width() > available_right) {
        const int left_x = anchor_global.left() - gap - popup_size.width();
        x = left_x >= available.x() ? left_x : max_x;
    }
    x = qBound(available.x(), x, max_x);

    int y = anchor_global.top();
    if (y + popup_size.height() > available_bottom) {
        y = max_y;
    }
    y = qBound(available.y(), y, max_y);

    return QPoint(x, y);
}

}

BookBrowserTreeView::BookBrowserTreeView(QWidget *parent)
    : QTreeView(parent),
      m_ImagePreviewIndex(QModelIndex()),
      m_ImagePreviewPopup(new QLabel(nullptr, Qt::ToolTip)),
      m_ImagePreviewTimer(new QTimer(this)),
      m_ImagePreviewService(new ImagePreviewService(this)),
      m_ImagePreviewRequestId(0)
{
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    m_ImagePreviewPopup->setAttribute(Qt::WA_ShowWithoutActivating);
    m_ImagePreviewPopup->setAlignment(Qt::AlignCenter);
    m_ImagePreviewPopup->setStyleSheet("QLabel { background: palette(base); border: 1px solid palette(mid); padding: 4px; }");
    m_ImagePreviewPopup->hide();
    m_ImagePreviewTimer->setSingleShot(true);
    connect(m_ImagePreviewTimer, &QTimer::timeout, this, &BookBrowserTreeView::showImagePreview);
    connect(m_ImagePreviewService, &ImagePreviewService::previewReady,
            this, &BookBrowserTreeView::imagePreviewReady);
}

BookBrowserTreeView::~BookBrowserTreeView()
{
    delete m_ImagePreviewPopup;
}

void BookBrowserTreeView::setResourceResolver(ResourceResolver resolver)
{
    m_ResourceResolver = std::move(resolver);
}

Resource *BookBrowserTreeView::resourceForIndex(const QModelIndex &index) const
{
    return m_ResourceResolver ? m_ResourceResolver(index) : nullptr;
}

void BookBrowserTreeView::scheduleImagePreview(const QModelIndex &index)
{
    Resource *resource = resourceForIndex(index);
    if (!resource ||
        (resource->Type() != Resource::ImageResourceType &&
         resource->Type() != Resource::SVGResourceType)) {
        hideImagePreview();
        return;
    }

    if (m_ImagePreviewIndex == index &&
        (m_ImagePreviewPopup->isVisible() || m_ImagePreviewTimer->isActive() ||
         m_ImagePreviewRequestId != 0)) {
        return;
    }

    m_ImagePreviewService->cancelPending();
    m_ImagePreviewRequestId = 0;
    m_ImagePreviewPath.clear();
    m_ImagePreviewIndex = index;
    m_ImagePreviewPopup->hide();
    m_ImagePreviewTimer->start(IMAGE_PREVIEW_DELAY_MS);
}

void BookBrowserTreeView::showImagePreview()
{
    Resource *resource = resourceForIndex(m_ImagePreviewIndex);
    if (!resource ||
        (resource->Type() != Resource::ImageResourceType &&
         resource->Type() != Resource::SVGResourceType)) {
        hideImagePreview();
        return;
    }

    m_ImagePreviewPath = resource->GetFullPath();
    if (m_ImagePreviewPath.isEmpty()) {
        hideImagePreview();
        return;
    }

    const ImagePreviewService::Format format = resource->Type() == Resource::SVGResourceType
        ? ImagePreviewService::Format::Svg
        : ImagePreviewService::Format::Bitmap;
    m_ImagePreviewRequestId = m_ImagePreviewService->request(m_ImagePreviewPath, format);
}

void BookBrowserTreeView::imagePreviewReady(quint64 request_id,
                                             const ImagePreviewData &preview)
{
    if (request_id != m_ImagePreviewRequestId || !m_ImagePreviewIndex.isValid()) {
        return;
    }

    Resource *resource = resourceForIndex(m_ImagePreviewIndex);
    if (!resource || resource->GetFullPath() != m_ImagePreviewPath || preview.image.isNull()) {
        hideImagePreview();
        return;
    }

    const QPixmap pixmap = imagePreviewWithInfoBar(preview,
                                                    m_ImagePreviewPopup->font(),
                                                    m_ImagePreviewPopup->palette());
    m_ImagePreviewPopup->setPixmap(pixmap);
    m_ImagePreviewPopup->adjustSize();

    const QRect item_rect = visualRect(m_ImagePreviewIndex);
    const QRect anchor_global(viewport()->mapToGlobal(item_rect.topLeft()), item_rect.size());
    m_ImagePreviewPopup->move(imagePreviewPopupPosition(anchor_global, m_ImagePreviewPopup->size()));
    m_ImagePreviewPopup->show();
    m_ImagePreviewRequestId = 0;
}

void BookBrowserTreeView::hideImagePreview()
{
    m_ImagePreviewTimer->stop();
    m_ImagePreviewService->cancelPending();
    m_ImagePreviewRequestId = 0;
    m_ImagePreviewPath.clear();
    m_ImagePreviewIndex = QPersistentModelIndex();
    m_ImagePreviewPopup->hide();
}

void BookBrowserTreeView::mousePressEvent(QMouseEvent *event)
{
    hideImagePreview();
    QTreeView::mousePressEvent(event);
}

void BookBrowserTreeView::mouseMoveEvent(QMouseEvent *event)
{
    QTreeView::mouseMoveEvent(event);
    if (event->buttons() == Qt::NoButton) {
        scheduleImagePreview(indexAt(event->position().toPoint()));
    }
}

void BookBrowserTreeView::leaveEvent(QEvent *event)
{
    hideImagePreview();
    QTreeView::leaveEvent(event);
}

void BookBrowserTreeView::scrollContentsBy(int dx, int dy)
{
    hideImagePreview();
    QTreeView::scrollContentsBy(dx, dy);
}