#pragma once

#include <QWidget>

class QLabel;

class NavigationPanel final : public QWidget {
    Q_OBJECT

public:
    explicit NavigationPanel(QWidget* parent = nullptr);

    void setDocumentOpen(bool open);

signals:
    void closeRequested();

private:
    QLabel* m_pagesPlaceholder = nullptr;
    QLabel* m_contentsPlaceholder = nullptr;
};
