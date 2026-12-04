// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/ToolsPanel.h"

#include "ui/SidePanel.h"

#include <QLabel>
#include <QVBoxLayout>

ToolsPanel::ToolsPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* panel = new SidePanel(tr("Tools"), this);
    connect(panel, &SidePanel::closeRequested, this, &ToolsPanel::closeRequested);

    m_placeholder = new QLabel(panel);
    m_placeholder->setAlignment(Qt::AlignCenter);
    m_placeholder->setWordWrap(true);
    m_placeholder->setEnabled(false);
    m_placeholder->setMargin(12);

    panel->setContentWidget(m_placeholder);
    layout->addWidget(panel);

    setDocumentOpen(false);
}

void ToolsPanel::setDocumentOpen(bool open)
{
    if (open) {
        m_placeholder->setText(
            tr("Editing & extraction tools\n(Selection, Export, Annotations, Signatures)\nwill appear here."));
    } else {
        m_placeholder->setText(tr("Open a document to use editing and extraction tools."));
    }
}
