#include <limits>

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <QtSvg/QSvgRenderer>

#include "Misc/ImagePreviewService.h"

namespace
{

constexpr int PREVIEW_MAX_SIDE = 300;
constexpr qint64 MAX_SOURCE_FILE_BYTES = 128LL * 1024 * 1024;

int cacheLimitKiB(qint64 bytes)
{
    const qint64 limit = qMax<qint64>(1, qMax<qint64>(1024, bytes) / 1024);
    return static_cast<int>(qMin<qint64>(limit, std::numeric_limits<int>::max()));
}

int imageCostKiB(const QImage &image)
{
    return qMax(1, static_cast<int>((image.sizeInBytes() + 1023) / 1024));
}

QSize previewSize(const QSize &source)
{
    if (source.isEmpty()) {
        return QSize();
    }
    QSize scaled = source;
    scaled.scale(QSize(PREVIEW_MAX_SIDE, PREVIEW_MAX_SIDE), Qt::KeepAspectRatio);
    return scaled;
}

ImagePreviewData decodeBitmap(const QString &file_path)
{
    ImagePreviewData preview;
    preview.fileSize = QFileInfo(file_path).size();
    if (preview.fileSize < 0 || preview.fileSize > MAX_SOURCE_FILE_BYTES) {
        return preview;
    }

    QImageReader reader(file_path);
    reader.setAutoTransform(true);
    preview.pixelSize = reader.size();
    const QSize target_size = previewSize(preview.pixelSize);
    if (target_size.isEmpty()) {
        return preview;
    }
    reader.setScaledSize(target_size);
    preview.image = reader.read();
    if (!preview.image.isNull() &&
        (preview.image.width() > PREVIEW_MAX_SIDE ||
         preview.image.height() > PREVIEW_MAX_SIDE)) {
        preview.image = preview.image.scaled(target_size, Qt::KeepAspectRatio,
                                             Qt::SmoothTransformation);
    }
    return preview;
}

ImagePreviewData decodeSvg(const QString &file_path)
{
    ImagePreviewData preview;
    preview.fileSize = QFileInfo(file_path).size();
    if (preview.fileSize < 0 || preview.fileSize > MAX_SOURCE_FILE_BYTES) {
        return preview;
    }

    QSvgRenderer renderer(file_path);
    if (!renderer.isValid()) {
        return preview;
    }
    preview.pixelSize = renderer.defaultSize();
    QSize target_size = previewSize(preview.pixelSize);
    if (target_size.isEmpty()) {
        target_size = QSize(PREVIEW_MAX_SIDE, PREVIEW_MAX_SIDE);
    }

    QImage image(target_size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    preview.image = image;
    return preview;
}

}

ImagePreviewService::ImagePreviewService(QObject *parent, qint64 max_cache_bytes)
    : QObject(parent),
      m_Cache(cacheLimitKiB(max_cache_bytes))
{
}

ImagePreviewService::~ImagePreviewService()
{
    cancelPending();
}

quint64 ImagePreviewService::request(const QString &file_path, Format format)
{
    const quint64 request_id = ++m_NextRequestId;
    m_ActiveRequests.insert(request_id);
    const QString key = cacheKey(file_path, format);
    if (const ImagePreviewData *cached = m_Cache.object(key)) {
        const ImagePreviewData preview = *cached;
        QTimer::singleShot(0, this, [this, request_id, preview]() {
            if (m_ActiveRequests.remove(request_id)) {
                emit previewReady(request_id, preview);
            }
        });
        return request_id;
    }

    auto cancelled = std::make_shared<std::atomic_bool>(false);
    auto *watcher = new QFutureWatcher<ImagePreviewData>(this);
    m_Pending.insert(request_id, {watcher, cancelled});
    connect(watcher, &QFutureWatcher<ImagePreviewData>::finished, this,
            [this, request_id, key, watcher, cancelled]() {
                finishRequest(request_id, key, watcher, cancelled);
            });
    watcher->setFuture(QtConcurrent::run([file_path, format, cancelled]() {
        if (cancelled->load()) {
            return ImagePreviewData();
        }
        ImagePreviewData preview = decode(file_path, format);
        if (cancelled->load()) {
            preview.image = QImage();
        }
        return preview;
    }));
    return request_id;
}

void ImagePreviewService::cancelPending()
{
    m_ActiveRequests.clear();
    for (auto it = m_Pending.begin(); it != m_Pending.end(); ++it) {
        it->cancelled->store(true);
    }
}

ImagePreviewData ImagePreviewService::decode(const QString &file_path, Format format)
{
    return format == Format::Svg ? decodeSvg(file_path) : decodeBitmap(file_path);
}

QString ImagePreviewService::cacheKey(const QString &file_path, Format format)
{
    const QFileInfo info(file_path);
    return QStringLiteral("%1|%2|%3|%4")
        .arg(QDir::cleanPath(info.absoluteFilePath()))
        .arg(info.size())
        .arg(info.lastModified().toMSecsSinceEpoch())
        .arg(format == Format::Svg ? QLatin1String("svg") : QLatin1String("bitmap"));
}

void ImagePreviewService::finishRequest(
    quint64 request_id,
    const QString &key,
    QFutureWatcher<ImagePreviewData> *watcher,
    const std::shared_ptr<std::atomic_bool> &cancelled)
{
    const ImagePreviewData preview = watcher->result();
    m_Pending.remove(request_id);
    watcher->deleteLater();
    if (cancelled->load() || !m_ActiveRequests.remove(request_id)) {
        return;
    }
    if (!preview.image.isNull()) {
        m_Cache.insert(key, new ImagePreviewData(preview), imageCostKiB(preview.image));
    }
    emit previewReady(request_id, preview);
}