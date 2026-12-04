// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QString>
#include <QWidget>

class QVBoxLayout;

class SidePanel final : public QWidget {
    Q_OBJECT

public:
    explicit SidePanel(const QString& title, QWidget* parent = nullptr);

    void setContentWidget(QWidget* widget);

signals:
    void closeRequested();

private:
    QVBoxLayout* m_layout = nullptr;
    QWidget* m_contentWidget = nullptr;
};
