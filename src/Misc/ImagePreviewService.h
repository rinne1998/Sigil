#pragma once
#ifndef IMAGEPREVIEWSERVICE_H
#define IMAGEPREVIEWSERVICE_H

#include <atomic>
#include <memory>

#include <QCache>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>

struct ImagePreviewData {
    QImage image;
    QSize pixelSize;
    qint64 fileSize = 0;
};

class ImagePreviewService : public QObject
{
    Q_OBJECT

public:
    enum class Format {
        Bitmap,
        Svg
    };

    explicit ImagePreviewService(QObject *parent = nullptr,
                                 qint64 max_cache_bytes = 32LL * 1024 * 1024);
    ~ImagePreviewService() override;

    quint64 request(const QString &file_path, Format format);
    void cancelPending();

signals:
    void previewReady(quint64 request_id, const ImagePreviewData &preview);

private:
    struct PendingRequest {
        QFutureWatcher<ImagePreviewData> *watcher = nullptr;
        std::shared_ptr<std::atomic_bool> cancelled;
    };

    static ImagePreviewData decode(const QString &file_path, Format format);
    static QString cacheKey(const QString &file_path, Format format);
    void finishRequest(quint64 request_id,
                       const QString &key,
                       QFutureWatcher<ImagePreviewData> *watcher,
                       const std::shared_ptr<std::atomic_bool> &cancelled);

    QCache<QString, ImagePreviewData> m_Cache;
    QHash<quint64, PendingRequest> m_Pending;
    QSet<quint64> m_ActiveRequests;
    quint64 m_NextRequestId = 0;
};

#endif // IMAGEPREVIEWSERVICE_H