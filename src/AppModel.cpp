#include "AppModel.h"
#include "HardwareModel.h"
#include "HardwareMonitor.h"
#include "DiskActivityModel.h"
#include "DiskActivityMonitor.h"
#include "StorageModel.h"
#include "StorageMonitor.h"
#include "SensorModel.h"
#include "SensorMonitor.h"
#include "GpuModel.h"
#include "GpuMonitor.h"
#include "NetworkModel.h"
#include "NetworkMonitor.h"
#include "WorkspaceModel.h"
#include "WorkspaceMonitor.h"
#include "OverviewRowsModel.h"

AppModel::AppModel(QObject *parent)
    : QObject(parent)
    , m_hardware(new HardwareModel(this))
    , m_monitor(new HardwareMonitor(m_hardware, QStringLiteral("/proc"), 1000, this))
    , m_diskActivity(new DiskActivityModel(this))
    , m_diskActivityMonitor(new DiskActivityMonitor(m_diskActivity, QStringLiteral("/sys/class/block"), QStringLiteral("/proc/diskstats"), 1000, this))
    , m_storage(new StorageModel(this))
    , m_storageMonitor(new StorageMonitor(m_storage, QStringLiteral("/"), {}, 5000, this))
    , m_sensors(new SensorModel(this))
    , m_sensorMonitor(new SensorMonitor(m_sensors, this))
    , m_gpu(new GpuModel(this))
    , m_gpuMonitor(new GpuMonitor(m_gpu, this))
    , m_network(new NetworkModel(this))
    , m_networkMonitor(new NetworkMonitor(m_network, this))
    , m_workspace(new WorkspaceModel(this))
    , m_workspaceMonitor(new WorkspaceMonitor(m_workspace, this))
    , m_storagePreview(new OverviewRowsModel(m_storage, 1, OverviewRowsModel::FirstRows, this))
    , m_gpuPreview(new OverviewRowsModel(m_gpu, 2, OverviewRowsModel::Gpu, this))
    , m_sensorPreview(new OverviewRowsModel(m_sensors, 5, OverviewRowsModel::Sensors, this))
    , m_vpnPreview(new OverviewRowsModel(qobject_cast<QAbstractItemModel *>(m_network->vpn()), 6, OverviewRowsModel::FirstRows, this))
{
}

AppModel::~AppModel()
{
    m_workspaceMonitor->stop();
    m_networkMonitor->stop();
    m_gpuMonitor->stop();
    m_sensorMonitor->stop();
    m_storageMonitor->stop();
    m_diskActivityMonitor->stop();
    m_monitor->stop();
}

QObject *AppModel::workspaceModel() const { return m_workspace; }
QAbstractItemModel *AppModel::storagePreviewModel() const { return m_storagePreview; }
QAbstractItemModel *AppModel::gpuPreviewModel() const { return m_gpuPreview; }
QAbstractItemModel *AppModel::sensorPreviewModel() const { return m_sensorPreview; }
QAbstractItemModel *AppModel::vpnPreviewModel() const { return m_vpnPreview; }
bool AppModel::workspaceStarted() const { return m_workspaceMonitor->isRunning(); }
void AppModel::startWorkspace()
{
    if (workspaceStarted()) return;
    m_workspaceMonitor->start();
    emit workspaceStartedChanged();
}
void AppModel::stopWorkspace()
{
    if (!workspaceStarted()) return;
    m_workspaceMonitor->stop();
    emit workspaceStartedChanged();
}

QAbstractItemModel *AppModel::sensorModel() const { return m_sensors; }
bool AppModel::sensorStarted() const { return m_sensorMonitor->isRunning(); }
void AppModel::startSensors()
{
    if (sensorStarted()) return;
    m_sensorMonitor->start();
    emit sensorStartedChanged();
}
void AppModel::stopSensors()
{
    if (!sensorStarted()) return;
    m_sensorMonitor->stop();
    emit sensorStartedChanged();
}

QAbstractItemModel *AppModel::gpuModel() const { return m_gpu; }
bool AppModel::gpuStarted() const { return m_gpuMonitor->isRunning(); }
void AppModel::startGpu()
{
    if (gpuStarted()) return;
    m_gpuMonitor->start();
    emit gpuStartedChanged();
}
void AppModel::stopGpu()
{
    if (!gpuStarted()) return;
    m_gpuMonitor->stop();
    emit gpuStartedChanged();
}

QObject *AppModel::networkModel() const { return m_network; }
bool AppModel::networkStarted() const { return m_networkMonitor->isRunning(); }
void AppModel::startNetwork()
{
    if (networkStarted()) return;
    m_networkMonitor->start();
    emit networkStartedChanged();
}
void AppModel::stopNetwork()
{
    if (!networkStarted()) return;
    m_networkMonitor->stop();
    emit networkStartedChanged();
}

QAbstractItemModel *AppModel::storageModel() const { return m_storage; }
bool AppModel::storageStarted() const { return m_storageMonitor->isRunning(); }

void AppModel::startStorage()
{
    if (storageStarted()) return;
    m_storageMonitor->start();
    emit storageStartedChanged();
}

void AppModel::stopStorage()
{
    if (!storageStarted()) return;
    m_storageMonitor->stop();
    emit storageStartedChanged();
}

QAbstractItemModel *AppModel::hardwareModel() const { return m_hardware; }
QAbstractItemModel *AppModel::diskActivityModel() const { return m_diskActivity; }
bool AppModel::diskActivityStarted() const { return m_diskActivityMonitor->isRunning(); }
void AppModel::startDiskActivity()
{
    if (diskActivityStarted()) return;
    m_diskActivityMonitor->start();
    emit diskActivityStartedChanged();
}
void AppModel::stopDiskActivity()
{
    if (!diskActivityStarted()) return;
    m_diskActivityMonitor->stop();
    emit diskActivityStartedChanged();
}
bool AppModel::hardwareStarted() const { return m_monitor->isRunning(); }

void AppModel::startHardware()
{
    if (hardwareStarted()) return;
    m_monitor->start();
    emit hardwareStartedChanged();
}

void AppModel::stopHardware()
{
    if (!hardwareStarted()) return;
    m_monitor->stop();
    emit hardwareStartedChanged();
}

QString AppModel::appTitle() const
{
    return m_appTitle;
}

void AppModel::setAppTitle(const QString &title)
{
    if (m_appTitle == title) {
        return;
    }
    m_appTitle = title;
    emit appTitleChanged();
}
