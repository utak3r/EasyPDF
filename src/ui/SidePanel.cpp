// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/SidePanel.h"

#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

SidePanel::SidePanel(const QString& title, QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(160);

    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);

    auto* header = new QWidget(this);
    header->setFixedHeight(28);

    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 0, 4, 0);
    headerLayout->setSpacing(4);

    auto* titleLabel = new QLabel(title, header);
    QFont titleFont = titleLabel->font();
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    headerLayout->addWidget(titleLabel, 1);

    auto* closeButton = new QToolButton(header);
    closeButton->setText(QStringLiteral("\u00D7"));
    closeButton->setAutoRaise(true);
    closeButton->setFixedSize(22, 22);
    closeButton->setToolTip(tr("Hide %1").arg(title));
    connect(closeButton, &QToolButton::clicked, this, &SidePanel::closeRequested);
    headerLayout->addWidget(closeButton);

    m_layout->addWidget(header);

    auto* divider = new QFrame(this);
    divider->setFrameShape(QFrame::HLine);
    divider->setFrameShadow(QFrame::Sunken);
    m_layout->addWidget(divider);
}

void SidePanel::setContentWidget(QWidget* widget)
{
    if (widget == m_contentWidget) {
        return;
    }

    if (m_contentWidget != nullptr) {
        m_layout->removeWidget(m_contentWidget);
        m_contentWidget->hide();
        m_contentWidget->deleteLater();
        m_contentWidget = nullptr;
    }

    if (widget != nullptr) {
        m_contentWidget = widget;
        m_layout->addWidget(m_contentWidget, 1);
    }
}
