#include "DesktopHost.h"
#include "AppModel.h"
#include <QGuiApplication>
#include <QQuickView>
#include <QQuickItem>
#include <QQmlEngine>
#include <QScreen>
#include <QTimer>
#include <QVariant>
#include <QCoreApplication>
#include <QFileInfo>
#if DM_HAVE_LAYER_SHELL
#include <LayerShellQt/Window>
#endif

DesktopHost::DesktopHost(AppModel &model, DesktopPolicy::Backend backend, QObject *parent)
    : QObject(parent), m_model(model), m_backend(backend) {}
DesktopHost::~DesktopHost() = default;

bool DesktopHost::start(QString &error)
{
    auto *screen = QGuiApplication::primaryScreen();
    if (!screen) { error = QStringLiteral("No desktop output is currently available."); return false; }
    if (!createSurface(screen, error)) return false;
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, [this] { QTimer::singleShot(0, this, &DesktopHost::followPrimary); });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen *removed) {
        if (removed == m_screen) QTimer::singleShot(0, this, &DesktopHost::followPrimary);
    });
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this] { QTimer::singleShot(0, this, &DesktopHost::followPrimary); });
    connect(qGuiApp, &QGuiApplication::lastWindowClosed, this, [this] { if (!m_rebuilding) QCoreApplication::quit(); });
    return true;
}

bool DesktopHost::createSurface(QScreen *screen, QString &error)
{
    m_rebuilding = true;
    m_view.reset();
    m_screen = screen;
    auto view = std::make_unique<QQuickView>();
    view->setScreen(screen);
    view->setTitle(QStringLiteral("Cyberdeck v2"));
    view->setFlags(m_backend == DesktopPolicy::Backend::X11Desktop
                       ? Qt::WindowFlags(Qt::Desktop | Qt::FramelessWindowHint)
                       : Qt::WindowFlags(Qt::Window | Qt::FramelessWindowHint));
    view->setColor(Qt::transparent);
    view->setResizeMode(QQuickView::SizeRootObjectToView);
    view->setInitialProperties({{QStringLiteral("appModel"), QVariant::fromValue(static_cast<QObject *>(&m_model))}});
#if DM_HAVE_LAYER_SHELL
    if (m_backend == DesktopPolicy::Backend::LayerShell) {
        auto *layer = LayerShellQt::Window::get(view.get());
        layer->setScope(QStringLiteral("desktop"));
        layer->setLayer(LayerShellQt::Window::LayerBottom);
        layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom
                                                     | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight));
        layer->setExclusiveZone(0);
        // Layer-shell keyboard state is double-buffered. Include on-demand
        // input in the initial surface commit; a change after frameSwapped can
        // remain pending when an occluded surface gets no further frame.
        // OnDemand lets the compositor grant user focus without requesting it.
        layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
        layer->setCloseOnDismissed(false);
    }
#endif
    const QRect area = m_backend == DesktopPolicy::Backend::X11Desktop ? screen->availableGeometry() : screen->geometry();
    view->setGeometry(area);
    view->setSource(QUrl(QStringLiteral("qrc:/DesktopMonitor/DeckContent.qml")));
    if (view->status() != QQuickView::Ready || !view->rootObject()) {
        error = QStringLiteral("The desktop QML surface failed to load."); m_rebuilding = false; return false;
    }
    connect(view->engine(), &QQmlEngine::warnings, this, [this] { emit failed(QStringLiteral("Desktop interface emitted a QML warning.")); });
    connect(view.get(), &QQuickWindow::sceneGraphError, this, [this] { emit failed(QStringLiteral("Desktop renderer failed.")); });
    if (m_backend == DesktopPolicy::Backend::X11Desktop) {
        connect(screen, &QScreen::availableGeometryChanged, view.get(), [window = view.get()](const QRect &geometry) { window->setGeometry(geometry); });
    }
    m_view = std::move(view);
    m_view->show();
    m_rebuilding = false;
    return true;
}

void DesktopHost::followPrimary()
{
    if (m_rebuilding) return;
    auto *primary = QGuiApplication::primaryScreen();
    if (primary == m_screen && m_view) return;
    if (!primary) { m_rebuilding = true; m_view.reset(); m_screen.clear(); m_rebuilding = false; return; }
    QString error;
    if (!createSurface(primary, error)) emit failed(error);
}

QJsonObject DesktopHost::status() const
{
    const QRect geometry = m_view ? m_view->geometry() : QRect();
    return {{QStringLiteral("running"), true}, {QStringLiteral("backend"), DesktopPolicy::name(m_backend)},
            {QStringLiteral("pid"), QCoreApplication::applicationPid()},
            {QStringLiteral("executable"), QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath()},
            {QStringLiteral("desktopSurface"), true}, {QStringLiteral("normalWindowFallback"), false},
            {QStringLiteral("surfaceVisible"), m_view && m_view->isVisible()},
            {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("x"), geometry.x()}, {QStringLiteral("y"), geometry.y()},
                {QStringLiteral("width"), geometry.width()}, {QStringLiteral("height"), geometry.height()}}},
            {QStringLiteral("fontReady"), m_view && m_view->rootObject() && m_view->rootObject()->property("fontResourceReady").toBool()}};
}
