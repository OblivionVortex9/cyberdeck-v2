#pragma once

#include <QString>

class QQuickWindow;

void initializeDeckTestHost();

// Wait for normal QML polish/frame cycles, retaining the same strict bounds
// checks as the layout suite. A permanent layout error remains a test failure.
bool waitForDeckLayout(QQuickWindow *window, QString *failure = nullptr, int timeoutMs = 2000);
bool waitForDetailsLayout(QQuickWindow *window, QString *failure = nullptr, int timeoutMs = 2000);
