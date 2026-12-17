#include "GpuMonitor.h"
#include "GpuModel.h"
#include <utility>
GpuMonitor::GpuMonitor(GpuModel *model, QObject *parent, QString drmRoot, int intervalMs, LinuxGpuProvider::Reader reader, QString probeExecutable)
    : QObject(parent),m_model(model),m_root(std::move(drmRoot)),m_interval(intervalMs),m_reader(std::move(reader)),m_program(std::move(probeExecutable))
{
    qRegisterMetaType<GpuSnapshot>();
    m_thread.setObjectName(QStringLiteral("Linux GPU provider"));
    m_staleTimer.setInterval(1000);
    connect(&m_staleTimer,&QTimer::timeout,this,[this]{if(m_model)m_model->checkStale(QDateTime::currentDateTimeUtc());});
}
GpuMonitor::~GpuMonitor(){stop();}
bool GpuMonitor::isRunning()const{return m_running;}
void GpuMonitor::start()
{
    if(m_running||!m_model)return;
    m_model->reset();m_running=true;const auto generation=++m_generation;
    m_provider=new LinuxGpuProvider(m_root,m_interval,nullptr,m_reader,m_program);
    m_provider->moveToThread(&m_thread);
    connect(&m_thread,&QThread::started,m_provider,&LinuxGpuProvider::start);
    connect(&m_thread,&QThread::finished,m_provider,&QObject::deleteLater);
    connect(m_provider,&LinuxGpuProvider::snapshotReady,this,[this,generation](const GpuSnapshot &value){
        if(m_running&&generation==m_generation&&m_model)m_model->applySnapshot(value);
    },Qt::QueuedConnection);
    m_staleTimer.start();m_thread.start();
}
void GpuMonitor::stop()
{
    if(!m_running)return;
    m_running=false;++m_generation;m_staleTimer.stop();
    if(m_thread.isRunning()&&m_provider)QMetaObject::invokeMethod(m_provider,"stop",Qt::BlockingQueuedConnection);
    m_thread.quit();m_thread.wait();m_provider=nullptr;
    if(m_model)m_model->markStopped();
}
