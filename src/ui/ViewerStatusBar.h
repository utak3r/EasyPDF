// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ui/UiLayoutOptions.h"

#include <QObject>
#include <QString>

class QAction;
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QStatusBar;
class QToolButton;

class ViewerStatusBar final : public QObject {
    Q_OBJECT

public:
    ViewerStatusBar(
        QStatusBar* statusBar,
        QAction* toggleNavAction,
        QAction* toggleToolsAction,
        QAction* fitWidthAction,
        QAction* fitPageAction,
        QObject* parent = nullptr);

    void setStatusText(const QString& text);
    void setDocumentOpen(bool open, int pageCount = 0);
    void setCurrentPage(int pageIndex, int pageCount);
    void setZoomState(double zoomPercent, ZoomMode mode);
    void focusPageInput();

signals:
    void previousPageRequested();
    void nextPageRequested();
    void goToPageRequested(int pageIndex);
    void zoomInRequested();
    void zoomOutRequested();
    void zoomPercentRequested(double zoomPercent);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void commitPageInput();
    void commitZoomText(const QString& rawText);
    void updatePageControls();
    void updateZoomText(bool force = false);

    QLabel* m_statusLabel = nullptr;
    QToolButton* m_prevPageButton = nullptr;
    QLineEdit* m_pageEdit = nullptr;
    QLabel* m_pageTotalLabel = nullptr;
    QToolButton* m_nextPageButton = nullptr;
    QToolButton* m_zoomOutButton = nullptr;
    QComboBox* m_zoomCombo = nullptr;
    QToolButton* m_zoomInButton = nullptr;

    bool m_documentOpen = false;
    bool m_updatingWidgets = false;
    bool m_committingInput = false;
    int m_currentPage = 0;
    int m_pageCount = 0;
    ZoomMode m_zoomMode = ZoomMode::Custom;
    double m_zoomPercent = 100.0;
};
