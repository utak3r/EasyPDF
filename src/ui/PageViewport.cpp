#include "ui/PageViewport.h"

#include <QEvent>
#include <QPainter>
#include <QPaintEvent>

#include <algorithm>

PageViewport::PageViewport(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void PageViewport::setPageImage(const QImage& image)
{
    m_pageImage = image;
    m_message.clear();
    updateGeometry();
    resize(sizeHint());
    update();
}

void PageViewport::setMessage(const QString& text)
{
    m_pageImage = QImage();
    m_message = text;
    updateGeometry();
    update();
}

QSize PageViewport::sizeHint() const
{
    if (!m_pageImage.isNull()) {
        return m_pageImage.deviceIndependentSize().toSize();
    }
    return QSize(400, 300);
}

void PageViewport::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::DevicePixelRatioChange) {
        emit devicePixelRatioChanged(devicePixelRatioF());
    }
}

void PageViewport::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    painter.fillRect(event->rect(), palette().window());

    if (!m_pageImage.isNull()) {
        const QSizeF pageSize = m_pageImage.deviceIndependentSize();
        const qreal x = std::max<qreal>(0.0, (width() - pageSize.width()) * 0.5);
        const qreal y = std::max<qreal>(0.0, (height() - pageSize.height()) * 0.5);
        painter.drawImage(QPointF(x, y), m_pageImage);
        return;
    }

    if (!m_message.isEmpty()) {
        painter.setPen(palette().windowText().color());
        painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, m_message);
    }
}
