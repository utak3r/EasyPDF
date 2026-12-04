// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QWidget>

class QLabel;

class ToolsPanel final : public QWidget {
    Q_OBJECT

public:
    explicit ToolsPanel(QWidget* parent = nullptr);

    void setDocumentOpen(bool open);

signals:
    void closeRequested();

private:
    QLabel* m_placeholder = nullptr;
};
