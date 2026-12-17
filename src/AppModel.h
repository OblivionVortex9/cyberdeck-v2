#pragma once

#include <QObject>
#include <QAbstractItemModel>
#include <QString>

class HardwareModel;
class HardwareMonitor;
class DiskActivityModel;
class DiskActivityMonitor;
class StorageModel;
class StorageMonitor;
class SensorModel;
class SensorMonitor;
class GpuModel;
class GpuMonitor;
class NetworkModel;
class NetworkMonitor;
class WorkspaceModel;
class WorkspaceMonitor;
class OverviewRowsModel;

class AppModel final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString appTitle READ appTitle WRITE setAppTitle NOTIFY appTitleChanged FINAL)
    Q_PROPERTY(QAbstractItemModel *hardwareModel READ hardwareModel CONSTANT FINAL)
    Q_PROPERTY(bool hardwareStarted READ hardwareStarted NOTIFY hardwareStartedChanged FINAL)
    Q_PROPERTY(QAbstractItemModel *diskActivityModel READ diskActivityModel CONSTANT FINAL)
    Q_PROPERTY(bool diskActivityStarted READ diskActivityStarted NOTIFY diskActivityStartedChanged FINAL)
    Q_PROPERTY(QAbstractItemModel *storageModel READ storageModel CONSTANT FINAL)
    Q_PROPERTY(bool storageStarted READ storageStarted NOTIFY storageStartedChanged FINAL)
    Q_PROPERTY(QAbstractItemModel *sensorModel READ sensorModel CONSTANT FINAL)
    Q_PROPERTY(bool sensorStarted READ sensorStarted NOTIFY sensorStartedChanged FINAL)
    Q_PROPERTY(QAbstractItemModel *gpuModel READ gpuModel CONSTANT FINAL)
    Q_PROPERTY(bool gpuStarted READ gpuStarted NOTIFY gpuStartedChanged FINAL)
    Q_PROPERTY(QObject *networkModel READ networkModel CONSTANT FINAL)
    Q_PROPERTY(bool networkStarted READ networkStarted NOTIFY networkStartedChanged FINAL)
    Q_PROPERTY(QObject *workspaceModel READ workspaceModel CONSTANT FINAL)
    Q_PROPERTY(bool workspaceStarted READ workspaceStarted NOTIFY workspaceStartedChanged FINAL)
    Q_PROPERTY(QAbstractItemModel *storagePreviewModel READ storagePreviewModel CONSTANT FINAL)
    Q_PROPERTY(QAbstractItemModel *gpuPreviewModel READ gpuPreviewModel CONSTANT FINAL)
    Q_PROPERTY(QAbstractItemModel *sensorPreviewModel READ sensorPreviewModel CONSTANT FINAL)
    Q_PROPERTY(QAbstractItemModel *vpnPreviewModel READ vpnPreviewModel CONSTANT FINAL)

public:
    explicit AppModel(QObject *parent = nullptr);
    ~AppModel() override;

    QString appTitle() const;
    void setAppTitle(const QString &title);
    QAbstractItemModel *hardwareModel() const;
    bool hardwareStarted() const;
    void startHardware();
    void stopHardware();
    QAbstractItemModel *diskActivityModel() const;
    bool diskActivityStarted() const;
    void startDiskActivity();
    void stopDiskActivity();
    QAbstractItemModel *storageModel() const;
    bool storageStarted() const;
    void startStorage();
    void stopStorage();
    QAbstractItemModel *sensorModel() const;
    bool sensorStarted() const;
    void startSensors();
    void stopSensors();
    QAbstractItemModel *gpuModel() const;
    bool gpuStarted() const;
    void startGpu();
    void stopGpu();
    QObject *networkModel() const;
    bool networkStarted() const;
    void startNetwork();
    void stopNetwork();
    QObject *workspaceModel() const;
    bool workspaceStarted() const;
    void startWorkspace();
    void stopWorkspace();
    QAbstractItemModel *storagePreviewModel() const;
    QAbstractItemModel *gpuPreviewModel() const;
    QAbstractItemModel *sensorPreviewModel() const;
    QAbstractItemModel *vpnPreviewModel() const;

signals:
    void appTitleChanged();
    void hardwareStartedChanged();
    void diskActivityStartedChanged();
    void storageStartedChanged();
    void sensorStartedChanged();
    void gpuStartedChanged();
    void networkStartedChanged();
    void workspaceStartedChanged();

private:
    QString m_appTitle = QStringLiteral("Cyberdeck v2");
    HardwareModel *m_hardware;
    HardwareMonitor *m_monitor;
    DiskActivityModel *m_diskActivity;
    DiskActivityMonitor *m_diskActivityMonitor;
    StorageModel *m_storage;
    StorageMonitor *m_storageMonitor;
    SensorModel *m_sensors;
    SensorMonitor *m_sensorMonitor;
    GpuModel *m_gpu;
    GpuMonitor *m_gpuMonitor;
    NetworkModel *m_network;
    NetworkMonitor *m_networkMonitor;
    WorkspaceModel *m_workspace;
    WorkspaceMonitor *m_workspaceMonitor;
    OverviewRowsModel *m_storagePreview;
    OverviewRowsModel *m_gpuPreview;
    OverviewRowsModel *m_sensorPreview;
    OverviewRowsModel *m_vpnPreview;
};
