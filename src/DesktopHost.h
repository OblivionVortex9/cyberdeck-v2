#pragma once
#include "DesktopPolicy.h"
#include <QObject>
#include <QJsonObject>
#include <QPointer>
#include <memory>

class AppModel;
class QQuickView;
class QScreen;

class DesktopHost final : public QObject {
    Q_OBJECT
public:
    DesktopHost(AppModel &model, DesktopPolicy::Backend backend, QObject *parent = nullptr);
    ~DesktopHost() override;
    bool start(QString &error);
    QJsonObject status() const;
signals:
    void failed(const QString &message);
private:
    bool createSurface(QScreen *screen, QString &error);
    void followPrimary();
    AppModel &m_model;
    DesktopPolicy::Backend m_backend;
    std::unique_ptr<QQuickView> m_view;
    QPointer<QScreen> m_screen;
    bool m_rebuilding = false;
};
