#pragma once

#include <QList>
#include <QListView>
#include <QSizeF>

class PageTileCache;
class QPaintEvent;
class QResizeEvent;
class QShowEvent;
class ThumbnailDelegate;
class ThumbnailModel;

class ThumbnailListView final : public QListView {
    Q_OBJECT

public:
    explicit ThumbnailListView(PageTileCache* cache, QWidget* parent = nullptr);

    void setDocumentPages(const QList<QSizeF>& pageSizesPt);
    void clear();
    void setCurrentPage(int pageIndex);
    void notifyThumbnailReady(int pageIndex);

    QList<int> neededVisiblePages() const;
    double currentDevicePixelRatio() const noexcept;

signals:
    void pageSelected(int pageIndex);
    void demandChanged();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void syncDevicePixelRatio();

    ThumbnailModel* m_model = nullptr;
    ThumbnailDelegate* m_delegate = nullptr;
    double m_lastDpr = 1.0;
    bool m_syncingCurrentPage = false;
};
