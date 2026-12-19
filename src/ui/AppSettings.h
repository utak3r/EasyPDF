// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ui/UiLayoutOptions.h"

#include <QString>

class QWidget;

QString appSettingsFilePath();
void loadWindowSettings(QWidget* window, UiLayoutOptions& layoutOptions, const QString& filePath = {});
void saveWindowSettings(const QWidget* window, const UiLayoutOptions& layoutOptions, const QString& filePath = {});
