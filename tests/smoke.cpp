#include "AppModel.h"
#include "DeckTestHost.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlError>
#include <QQuickWindow>
#include <QResource>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>
#include <QVariant>

#include <memory>

class SmokeTest final : public QObject
{
    Q_OBJECT

private slots:
    void modelBindingAndWindowLifecycle()
    {
        AppModel model;
        auto engine = std::make_unique<QQmlApplicationEngine>();
        QSignalSpy warnings(engine.get(), &QQmlEngine::warnings);
        QVERIFY(warnings.isValid());

        engine->setInitialProperties({{QStringLiteral("appModel"),
                                      QVariant::fromValue(static_cast<QObject *>(&model))}});
        engine->load(QUrl(QStringLiteral("qrc:/DesktopMonitorTests/DeckTestWindow.qml")));
        QCOMPARE(engine->rootObjects().size(), 1);
        QVERIFY2(warnings.isEmpty(), "The real QML window emitted startup warnings.");

        auto *window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY_WITH_TIMEOUT(window->isVisible(), 3000);
        QString settlingFailure;
        QVERIFY2(waitForDeckLayout(window, &settlingFailure), qPrintable(settlingFailure));
        QVERIFY(!window->findChild<QObject *>(QStringLiteral("usage_cpu")));
        QVERIFY(!window->findChild<QObject *>(QStringLiteral("sensorDetailsToggle")));
        QVERIFY(window->findChild<QObject *>(QStringLiteral("hardwareViewAllButton")));
        QVERIFY(window->findChild<QObject *>(QStringLiteral("uplinkViewAllButton")));
        auto *title = window->findChild<QObject *>(QStringLiteral("appTitleLabel"));
        QVERIFY(title);
        const QString visibleHeading = QStringLiteral("KHALIBUR TECHNOLOGIES");
        QCOMPARE(title->property("text").toString(), visibleHeading);
        QCOMPARE(window->title(), model.appTitle());

        QSignalSpy titleChanged(&model, &AppModel::appTitleChanged);
        QVERIFY(titleChanged.isValid());
        const QString changedTitle = QStringLiteral("Desktop Monitor v2 | binding check");
        model.setAppTitle(changedTitle);
        QTRY_COMPARE_WITH_TIMEOUT(window->title(), changedTitle, 3000);
        QCOMPARE(title->property("text").toString(), visibleHeading);
        QCOMPARE(titleChanged.count(), 1);

        model.setAppTitle(changedTitle);
        QCOMPARE(titleChanged.count(), 1);
        QCOMPARE(title->property("text").toString(), visibleHeading);
        QVERIFY2(warnings.isEmpty(), "The QML binding emitted runtime warnings.");

        QSignalSpy destroyed(window, &QObject::destroyed);
        QVERIFY(destroyed.isValid());
        QVERIFY(window->close());
        QTRY_VERIFY_WITH_TIMEOUT(!window->isVisible(), 3000);
        engine.reset();
        QCOMPARE(destroyed.count(), 1);
    }
};

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    Q_INIT_RESOURCE(monitor_ui);
    initializeDeckTestHost();
    SmokeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "smoke.moc"
