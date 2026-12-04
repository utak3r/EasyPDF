#pragma once

inline constexpr double kMinZoomPercent = 25.0;
inline constexpr double kMaxZoomPercent = 400.0;

enum class ZoomMode {
    Custom,
    FitWidth,
    FitPage,
};

struct UiLayoutOptions {
    bool showNavigationPanel = false;
    bool showToolsPanel = false;
    int navigationPanelWidth = 220;
    int toolsPanelWidth = 260;
    ZoomMode defaultZoomMode = ZoomMode::Custom;
    double defaultZoomPercent = 100.0;
};
