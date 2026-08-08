#pragma once
#ifndef BOOKBROWSERTREEVIEW_H
#define BOOKBROWSERTREEVIEW_H

#include <functional>

#include <QPersistentModelIndex>
#include <QTreeView>

class QLabel;
class QTimer;
class Resource;
class ImagePreviewService;
struct ImagePreviewData;

class BookBrowserTreeView : public QTreeView
{
    Q_OBJECT

public:
    using ResourceResolver = std::function<Resource *(const QModelIndex &)>;

    explicit BookBrowserTreeView(QWidget *parent = nullptr);
    ~BookBrowserTreeView() override;

    void setResourceResolver(ResourceResolver resolver);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    void scheduleImagePreview(const QModelIndex &index);
    void showImagePreview();
    void imagePreviewReady(quint64 request_id, const ImagePreviewData &preview);
    void hideImagePreview();
    Resource *resourceForIndex(const QModelIndex &index) const;

    ResourceResolver m_ResourceResolver;
    QPersistentModelIndex m_ImagePreviewIndex;
    QLabel *m_ImagePreviewPopup;
    QTimer *m_ImagePreviewTimer;
    ImagePreviewService *m_ImagePreviewService;
    quint64 m_ImagePreviewRequestId;
    QString m_ImagePreviewPath;
};

#endif // BOOKBROWSERTREEVIEW_H