#include "DeckTestHost.h"

#include <QElapsedTimer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QResource>
#include <QTest>
#include <QVariant>
#include <QVector>

#include <array>
#include <cmath>

namespace {
constexpr qreal boundsTolerance = 2.0;
constexpr std::array<const char *, 4> panelNames{
    "uplinkPanel", "workspacePanel", "hardwarePanel", "connectionHealthPanel"};

QQuickItem *findItem(QQuickItem *parent, const QString &name)
{
    if (parent->objectName() == name) return parent;
    for (auto *child : parent->childItems()) {
        if (auto *found = findItem(child, name)) return found;
    }
    return nullptr;
}

struct Snapshot {
    QVector<qreal> dimensions;
    QString problem;
    QString details;
};

Snapshot observe(QQuickWindow *window)
{
    Snapshot snapshot;
    if (!window || !window->isVisible()) {
        snapshot.problem = QStringLiteral("The test host is not visible.");
        return snapshot;
    }
    if (!window->property("fontResourceReady").toBool()) {
        snapshot.problem = QStringLiteral("Bundled font resources have not become ready.");
        return snapshot;
    }
    auto *flick = findItem(window->contentItem(), QStringLiteral("dashboardFlickable"));
    if (!flick) {
        snapshot.problem = QStringLiteral("The shared desktop content has no dashboard viewport.");
        return snapshot;
    }
    auto *content = qvariant_cast<QQuickItem *>(flick->property("contentItem"));
    if (!content || flick->width() <= 0 || flick->height() < 24) {
        snapshot.problem = QStringLiteral("The dashboard has no readable viewport/content item.");
        return snapshot;
    }
    const qreal width = flick->property("contentWidth").toReal();
    const qreal height = flick->property("contentHeight").toReal();
    snapshot.dimensions = {qreal(window->width()), qreal(window->height()), flick->width(), flick->height(),
                           width, height, flick->property("contentX").toReal(), flick->property("contentY").toReal()};
    snapshot.details = QStringLiteral("viewport=%1x%2 content=%3x%4")
        .arg(flick->width()).arg(flick->height()).arg(width).arg(height);
    if (width > flick->width() + boundsTolerance || width < 0 || height < 0)
        snapshot.problem = QStringLiteral("The content extent does not fit the viewport width.");
    QList<QRectF> rectangles;
    for (const auto *name : panelNames) {
        auto *panel = findItem(window->contentItem(), QString::fromLatin1(name));
        if (!panel || !panel->isVisible() || panel->width() <= 0 || panel->height() <= 0) {
            snapshot.problem = QStringLiteral("Required panel is missing, hidden or empty: %1").arg(QString::fromLatin1(name));
            return snapshot;
        }
        const auto bounds = panel->mapRectToItem(content, QRectF(0, 0, panel->width(), panel->height()));
        snapshot.dimensions.append({bounds.x(), bounds.y(), bounds.width(), bounds.height()});
        snapshot.details += QStringLiteral("; %1=[%2,%3 %4x%5]").arg(QString::fromLatin1(name))
            .arg(bounds.x()).arg(bounds.y()).arg(bounds.width()).arg(bounds.height());
        if (bounds.left() < -boundsTolerance || bounds.right() > flick->width() + boundsTolerance
            || bounds.top() < -boundsTolerance || bounds.bottom() > height + boundsTolerance)
            snapshot.problem = QStringLiteral("Panel is outside the current content extent: %1").arg(QString::fromLatin1(name));
        for (const auto &other : rectangles) {
            const auto overlap = bounds.intersected(other);
            if (overlap.width() > boundsTolerance && overlap.height() > boundsTolerance)
                snapshot.problem = QStringLiteral("The current panel rectangles overlap.");
        }
        rectangles.append(bounds);
    }
    return snapshot;
}

bool sameGeometry(const Snapshot &left, const Snapshot &right)
{
    if (left.dimensions.size() != right.dimensions.size()) return false;
    for (qsizetype index = 0; index < left.dimensions.size(); ++index) {
        if (!std::isfinite(left.dimensions[index]) || !std::isfinite(right.dimensions[index])
            || std::abs(left.dimensions[index] - right.dimensions[index]) > 0.01) return false;
    }
    return true;
}
}

void initializeDeckTestHost()
{
    Q_INIT_RESOURCE(monitor_test_ui);
}

bool waitForDeckLayout(QQuickWindow *window, QString *failure, int timeoutMs)
{
    QElapsedTimer deadline;
    deadline.start();
    Snapshot previous;
    Snapshot current;
    int consecutive = 0;
    while (deadline.elapsed() < timeoutMs) {
        if (window) window->requestUpdate();
        QTest::qWait(16);
        current = observe(window);
        if (current.problem.isEmpty() && previous.problem.isEmpty() && sameGeometry(current, previous)) {
            if (++consecutive >= 2) return true;
        } else {
            consecutive = 0;
        }
        previous = current;
    }
    if (failure) {
        *failure = QStringLiteral("Desktop layout did not converge within %1ms: %2 %3")
            .arg(timeoutMs).arg(current.problem.isEmpty() ? QStringLiteral("geometry kept changing.") : current.problem,
                                current.details);
    }
    return false;
}

bool waitForDetailsLayout(QQuickWindow *window, QString *failure, int timeoutMs)
{
    QElapsedTimer deadline; deadline.start();
    QVector<qreal> previous;
    int stable = 0;
    QString problem;
    while (deadline.elapsed() < timeoutMs) {
        window->requestUpdate(); QTest::qWait(16);
        auto *pane = findItem(window->contentItem(), QStringLiteral("detailsPane"));
        auto *flick = pane ? findItem(pane, QStringLiteral("detailsFlickable")) : nullptr;
        if (!pane || !pane->isVisible() || !flick || flick->width() <= 0 || flick->height() < 24) {
            problem = QStringLiteral("The details pane has no visible, readable scrolling area."); stable = 0; continue;
        }
        const auto bounds = pane->mapRectToItem(window->contentItem(), QRectF(0, 0, pane->width(), pane->height()));
        const qreal width = flick->property("contentWidth").toReal(), height = flick->property("contentHeight").toReal();
        if (bounds.left() < -boundsTolerance || bounds.top() < -boundsTolerance
            || bounds.right() > window->width() + boundsTolerance || bounds.bottom() > window->height() + boundsTolerance
            || width > flick->width() + boundsTolerance || height < 0) {
            problem = QStringLiteral("Details bounds/content exceed the current viewport."); stable = 0; continue;
        }
        const QVector<qreal> current{bounds.x(), bounds.y(), bounds.width(), bounds.height(), flick->width(), flick->height(), width, height};
        bool same = current.size() == previous.size();
        for (qsizetype i = 0; same && i < current.size(); ++i)
            same = std::isfinite(current[i]) && std::abs(current[i] - previous[i]) <= .01;
        stable = same ? stable + 1 : 0; previous = current;
        if (stable >= 2) return true;
        problem = QStringLiteral("Details geometry kept changing.");
    }
    if (failure) *failure = problem;
    return false;
}
