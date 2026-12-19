// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/AppSettings.h"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QWidget>

#include <algorithm>
#include <cmath>

QString appSettingsFilePath()
{
    return QDir(QDir::homePath()).filePath(QStringLiteral(".EasyPDF/settings.ini"));
}

void loadWindowSettings(QWidget* window, UiLayoutOptions& layoutOptions, const QString& filePath)
{
    QSettings settings(filePath.isEmpty() ? appSettingsFilePath() : filePath, QSettings::IniFormat);

    if (window != nullptr) {
        const QByteArray geometry = settings.value(QStringLiteral("window/geometry")).toByteArray();
        if (!geometry.isEmpty()) {
            window->restoreGeometry(geometry);
        }
    }

    layoutOptions.showNavigationPanel = settings.value(
        QStringLiteral("panels/navigationVisible"),
        layoutOptions.showNavigationPanel).toBool();
    layoutOptions.showToolsPanel = settings.value(
        QStringLiteral("panels/toolsVisible"),
        layoutOptions.showToolsPanel).toBool();

    const int windowWidth = window != nullptr ? window->width() : 1000;
    const int maxPanelWidth = std::max(1, std::min(600, windowWidth / 2));
    layoutOptions.navigationPanelWidth = std::clamp(
        settings.value(
            QStringLiteral("panels/navigationWidth"),
            layoutOptions.navigationPanelWidth).toInt(),
        1,
        maxPanelWidth);
    layoutOptions.toolsPanelWidth = std::clamp(
        settings.value(
            QStringLiteral("panels/toolsWidth"),
            layoutOptions.toolsPanelWidth).toInt(),
        1,
        maxPanelWidth);

    if (layoutOptions.showNavigationPanel && layoutOptions.showToolsPanel) {
        const int maxTotalWidth = std::max(2, windowWidth - 200);
        const int totalPanelWidth = layoutOptions.navigationPanelWidth + layoutOptions.toolsPanelWidth;
        if (totalPanelWidth > maxTotalWidth) {
            const double scale = static_cast<double>(maxTotalWidth) / static_cast<double>(totalPanelWidth);
            layoutOptions.navigationPanelWidth = std::max(
                1,
                static_cast<int>(std::round(layoutOptions.navigationPanelWidth * scale)));
            layoutOptions.toolsPanelWidth = std::max(
                1,
                maxTotalWidth - layoutOptions.navigationPanelWidth);
        }
    }
}

void saveWindowSettings(const QWidget* window, const UiLayoutOptions& layoutOptions, const QString& filePath)
{
    const QString path = filePath.isEmpty() ? appSettingsFilePath() : filePath;
    QDir().mkpath(QFileInfo(path).absolutePath());

    QSettings settings(path, QSettings::IniFormat);
    if (window != nullptr) {
        settings.setValue(QStringLiteral("window/geometry"), window->saveGeometry());
    }
    settings.setValue(QStringLiteral("panels/navigationVisible"), layoutOptions.showNavigationPanel);
    settings.setValue(QStringLiteral("panels/toolsVisible"), layoutOptions.showToolsPanel);
    settings.setValue(QStringLiteral("panels/navigationWidth"), layoutOptions.navigationPanelWidth);
    settings.setValue(QStringLiteral("panels/toolsWidth"), layoutOptions.toolsPanelWidth);
    settings.sync();
}
