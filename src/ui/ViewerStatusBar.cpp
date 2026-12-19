// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/ViewerStatusBar.h"

#include <QAction>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QStatusBar>
#include <QToolButton>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kButtonHeight = 22;
constexpr int kSeparatorHeight = 16;

QFrame* makeSeparator(QWidget* parent)
{
    auto* sep = new QFrame(parent);
    sep->setFrameShape(QFrame::VLine);
    sep->setFrameShadow(QFrame::Sunken);
    sep->setFixedHeight(kSeparatorHeight);
    return sep;
}

QToolButton* makeActionButton(QAction* action, const QString& shortText, QWidget* parent)
{
    auto* button = new QToolButton(parent);
    if (action != nullptr) {
        action->setIconText(shortText);
        button->setDefaultAction(action);
    } else {
        button->setText(shortText);
    }
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setAutoRaise(true);
    button->setFixedHeight(kButtonHeight);
    return button;
}

QToolButton* makeCompactButton(const QString& text, const QString& toolTip, QWidget* parent)
{
    auto* button = new QToolButton(parent);
    button->setText(text);
    button->setToolTip(toolTip);
    button->setAutoRaise(true);
    button->setFixedHeight(kButtonHeight);
    return button;
}

QString formatZoomPercent(double zoomPercent)
{
    return QStringLiteral("%1%").arg(qRound(zoomPercent));
}

} // namespace

ViewerStatusBar::ViewerStatusBar(
    QStatusBar* statusBar,
    QAction* toggleNavAction,
    QAction* toggleToolsAction,
    QAction* fitWidthAction,
    QAction* fitPageAction,
    QObject* parent)
    : QObject(parent)
{
    Q_ASSERT(statusBar != nullptr);
    statusBar->setSizeGripEnabled(false);

    // Left container: panel toggles + status text
    auto* leftContainer = new QWidget(statusBar);
    auto* leftLayout = new QHBoxLayout(leftContainer);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(4);

    leftLayout->addWidget(makeActionButton(toggleNavAction, tr("Nav"), leftContainer));
    leftLayout->addWidget(makeActionButton(toggleToolsAction, tr("Tools"), leftContainer));
    leftLayout->addWidget(makeSeparator(leftContainer));

    m_statusLabel = new QLabel(tr("Ready"), leftContainer);
    leftLayout->addWidget(m_statusLabel, 1);

    statusBar->addWidget(leftContainer, 1);

    // Right permanent container: page navigation + zoom controls
    auto* rightContainer = new QWidget(statusBar);
    auto* rightLayout = new QHBoxLayout(rightContainer);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(4);

    // Page navigation group
    m_prevPageButton = makeCompactButton(
        QStringLiteral("<"),
        tr("Previous Page (Alt+Left)"),
        rightContainer);
    connect(m_prevPageButton, &QToolButton::clicked, this, &ViewerStatusBar::previousPageRequested);
    rightLayout->addWidget(m_prevPageButton);

    m_pageEdit = new QLineEdit(rightContainer);
    m_pageEdit->setFixedSize(44, 20);
    m_pageEdit->setAlignment(Qt::AlignCenter);
    m_pageEdit->setValidator(new QIntValidator(1, 999999, m_pageEdit));
    m_pageEdit->installEventFilter(this);
    connect(m_pageEdit, &QLineEdit::returnPressed, this, &ViewerStatusBar::commitPageInput);
    rightLayout->addWidget(m_pageEdit);

    m_pageTotalLabel = new QLabel(QStringLiteral("/ \u2014"), rightContainer);
    rightLayout->addWidget(m_pageTotalLabel);

    m_nextPageButton = makeCompactButton(
        QStringLiteral(">"),
        tr("Next Page (Alt+Right)"),
        rightContainer);
    connect(m_nextPageButton, &QToolButton::clicked, this, &ViewerStatusBar::nextPageRequested);
    rightLayout->addWidget(m_nextPageButton);

    rightLayout->addWidget(makeSeparator(rightContainer));

    // Zoom group
    m_zoomOutButton = makeCompactButton(
        QStringLiteral("\u2212"),
        tr("Zoom Out (Ctrl+-)"),
        rightContainer);
    connect(m_zoomOutButton, &QToolButton::clicked, this, &ViewerStatusBar::zoomOutRequested);
    rightLayout->addWidget(m_zoomOutButton);

    m_zoomCombo = new QComboBox(rightContainer);
    m_zoomCombo->setEditable(true);
    m_zoomCombo->setInsertPolicy(QComboBox::NoInsert);
    m_zoomCombo->setFixedSize(78, 20);
    m_zoomCombo->addItems({
        QStringLiteral("25%"),
        QStringLiteral("50%"),
        QStringLiteral("75%"),
        QStringLiteral("100%"),
        QStringLiteral("125%"),
        QStringLiteral("150%"),
        QStringLiteral("200%"),
        QStringLiteral("300%"),
        QStringLiteral("400%"),
    });
    m_zoomCombo->setCurrentText(formatZoomPercent(m_zoomPercent));
    connect(m_zoomCombo, &QComboBox::textActivated, this, &ViewerStatusBar::commitZoomText);
    if (QLineEdit* comboEdit = m_zoomCombo->lineEdit(); comboEdit != nullptr) {
        comboEdit->installEventFilter(this);
        connect(comboEdit, &QLineEdit::returnPressed, this, [this]() {
            commitZoomText(m_zoomCombo->currentText());
        });
    }
    rightLayout->addWidget(m_zoomCombo);

    m_zoomInButton = makeCompactButton(
        QStringLiteral("+"),
        tr("Zoom In (Ctrl++)"),
        rightContainer);
    connect(m_zoomInButton, &QToolButton::clicked, this, &ViewerStatusBar::zoomInRequested);
    rightLayout->addWidget(m_zoomInButton);

    rightLayout->addWidget(makeActionButton(fitWidthAction, tr("Fit W"), rightContainer));
    rightLayout->addWidget(makeActionButton(fitPageAction, tr("Fit P"), rightContainer));

    statusBar->addPermanentWidget(rightContainer);

    setDocumentOpen(false, 0);
}

void ViewerStatusBar::setStatusText(const QString& text)
{
    m_statusLabel->setText(text);
}

void ViewerStatusBar::setDocumentOpen(bool open, int pageCount)
{
    m_documentOpen = open;
    m_pageCount = open ? std::max(0, pageCount) : 0;
    if (!m_documentOpen || m_pageCount <= 0) {
        m_currentPage = 0;
    } else {
        m_currentPage = std::clamp(m_currentPage, 0, m_pageCount - 1);
    }

    updatePageControls();

    m_zoomCombo->setEnabled(m_documentOpen);
    updateZoomText();
}

void ViewerStatusBar::setCurrentPage(int pageIndex, int pageCount)
{
    m_pageCount = std::max(0, pageCount);
    if (!m_documentOpen || m_pageCount <= 0) {
        m_currentPage = 0;
    } else {
        m_currentPage = std::clamp(pageIndex, 0, m_pageCount - 1);
    }
    updatePageControls();
}

void ViewerStatusBar::setZoomState(double zoomPercent, ZoomMode mode)
{
    m_zoomMode = mode;
    if (std::isfinite(zoomPercent)) {
        m_zoomPercent = std::clamp(zoomPercent, kMinZoomPercent, kMaxZoomPercent);
    }
    updateZoomText();
}

void ViewerStatusBar::focusPageInput()
{
    if (!m_documentOpen || !m_pageEdit->isEnabled()) {
        return;
    }
    m_pageEdit->setFocus();
    m_pageEdit->selectAll();
}

bool ViewerStatusBar::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::FocusOut) {
        if (watched == m_pageEdit) {
            commitPageInput();
        } else if (watched == m_zoomCombo->lineEdit()) {
            if (QLineEdit* comboEdit = m_zoomCombo->lineEdit(); comboEdit != nullptr && comboEdit->isModified()) {
                commitZoomText(m_zoomCombo->currentText());
            } else {
                updateZoomText(true);
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void ViewerStatusBar::commitPageInput()
{
    if (m_updatingWidgets || m_committingInput || !m_documentOpen || m_pageCount <= 0) {
        return;
    }

    bool ok = false;
    const int parsed = m_pageEdit->text().trimmed().toInt(&ok);
    if (!ok || parsed < 1) {
        m_updatingWidgets = true;
        m_pageEdit->setText(QString::number(m_currentPage + 1));
        m_updatingWidgets = false;
        return;
    }

    const int clamped = std::clamp(parsed, 1, m_pageCount);
    const int targetIndex = clamped - 1;

    m_updatingWidgets = true;
    m_pageEdit->setText(QString::number(clamped));
    m_updatingWidgets = false;

    if (targetIndex != m_currentPage) {
        m_committingInput = true;
        emit goToPageRequested(targetIndex);
        m_committingInput = false;
    }
}

void ViewerStatusBar::commitZoomText(const QString& rawText)
{
    if (m_updatingWidgets || m_committingInput || !m_documentOpen) {
        return;
    }

    QString cleaned = rawText.trimmed();
    if (cleaned.endsWith(QLatin1Char('%'))) {
        cleaned.chop(1);
        cleaned = cleaned.trimmed();
    }

    bool ok = false;
    const double parsed = cleaned.toDouble(&ok);
    if (!ok || !std::isfinite(parsed)) {
        updateZoomText(true);
        return;
    }

    const double clamped = std::clamp(parsed, kMinZoomPercent, kMaxZoomPercent);
    m_updatingWidgets = true;
    m_zoomCombo->setCurrentText(formatZoomPercent(clamped));
    if (QLineEdit* comboEdit = m_zoomCombo->lineEdit(); comboEdit != nullptr) {
        comboEdit->setModified(false);
    }
    m_updatingWidgets = false;

    if (m_zoomMode != ZoomMode::Custom || std::abs(clamped - m_zoomPercent) >= 0.01) {
        m_committingInput = true;
        emit zoomPercentRequested(clamped);
        m_committingInput = false;
    }
}

void ViewerStatusBar::updatePageControls()
{
    const bool hasPages = m_documentOpen && m_pageCount > 0;

    m_updatingWidgets = true;
    if (hasPages) {
        if (!m_pageEdit->hasFocus()) {
            m_pageEdit->setText(QString::number(m_currentPage + 1));
        }
        m_pageTotalLabel->setText(QStringLiteral("/ %1").arg(m_pageCount));
    } else {
        m_pageEdit->clear();
        m_pageTotalLabel->setText(QStringLiteral("/ \u2014"));
    }
    m_updatingWidgets = false;

    m_pageEdit->setEnabled(hasPages);
    m_prevPageButton->setEnabled(hasPages && m_currentPage > 0);
    m_nextPageButton->setEnabled(hasPages && m_currentPage + 1 < m_pageCount);
}

void ViewerStatusBar::updateZoomText(bool force)
{
    m_updatingWidgets = true;
    QLineEdit* comboEdit = m_zoomCombo->lineEdit();
    const bool hasComboFocus = m_zoomCombo->hasFocus() || (comboEdit != nullptr && comboEdit->hasFocus());
    if (force || !hasComboFocus) {
        m_zoomCombo->setCurrentText(formatZoomPercent(m_zoomPercent));
        if (comboEdit != nullptr) {
            comboEdit->setModified(false);
        }
    }
    m_updatingWidgets = false;

    m_zoomOutButton->setEnabled(m_documentOpen && m_zoomPercent > kMinZoomPercent + 0.5);
    m_zoomInButton->setEnabled(m_documentOpen && m_zoomPercent < kMaxZoomPercent - 0.5);
}
