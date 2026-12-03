#pragma once

#include <QImage>
#include <QString>
#include <QWidget>

class PageViewport final : public QWidget {
    Q_OBJECT

public:
    explicit PageViewport(QWidget* parent = nullptr);

    void setPageImage(const QImage& image);
    void setMessage(const QString& text);

    QSize sizeHint() const override;

signals:
    void devicePixelRatioChanged(double dpr);

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    QImage m_pageImage;
    QString m_message;
};
