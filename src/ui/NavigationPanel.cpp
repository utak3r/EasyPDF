#include "ui/NavigationPanel.h"

#include "ui/SidePanel.h"

#include <QLabel>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {

QLabel* createPlaceholderLabel(QWidget* parent)
{
    auto* label = new QLabel(parent);
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    label->setEnabled(false);
    label->setMargin(12);
    return label;
}

} // namespace

NavigationPanel::NavigationPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* panel = new SidePanel(tr("Navigation"), this);
    connect(panel, &SidePanel::closeRequested, this, &NavigationPanel::closeRequested);

    auto* tabs = new QTabWidget(panel);
    tabs->setDocumentMode(true);

    m_pagesPlaceholder = createPlaceholderLabel(tabs);
    m_contentsPlaceholder = createPlaceholderLabel(tabs);

    tabs->addTab(m_pagesPlaceholder, tr("Pages"));
    tabs->addTab(m_contentsPlaceholder, tr("Contents"));

    panel->setContentWidget(tabs);
    layout->addWidget(panel);

    setDocumentOpen(false);
}

void NavigationPanel::setDocumentOpen(bool open)
{
    if (open) {
        m_pagesPlaceholder->setText(tr("Page thumbnails will appear here."));
        m_contentsPlaceholder->setText(tr("No table of contents available."));
    } else {
        m_pagesPlaceholder->setText(tr("No document open."));
        m_contentsPlaceholder->setText(tr("No document open."));
    }
}
