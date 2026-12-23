#pragma once

#include <QObject>
#include <QMutex>
#include <QString>
#include <QHash>
#include <QVector>

struct ProcessEntry
{
    QString name;
    QString iconPath;
    bool cpuValid = false;
    qreal cpuPercent = 0;
    bool memValid = false;
    quint64 memBytes = 0;
};

struct SystemSnapshot
{
    bool cpuValid = false;
    qreal cpuPercent = 0;
    bool memValid = false;
    qreal memPercent = 0;
    quint64 memUsedBytes = 0;
    quint64 memTotalBytes = 0;
    bool gpuValid = false;
    qreal gpuPercent = 0;
    bool diskValid = false;
    qreal diskPercent = 0;
    quint64 diskUsedBytes = 0;
    quint64 diskTotalBytes = 0;
    bool netValid = false;
    qreal netUpBps = 0;
    qreal netDownBps = 0;
    QVector<ProcessEntry> processes;
};

// Background ~1s poll of CPU / memory / GPU occupancy, disk capacity, and network rates.
// No helper processes, no admin, no fake numbers: a metric stays invalid until a real sample arrives.
class SystemMetrics : public QObject
{
    Q_OBJECT
public:
    explicit SystemMetrics(QObject *parent = nullptr);
    ~SystemMetrics() override;

    SystemSnapshot snapshot() const;

public slots:
    void warmup();
    void start();
    void pause();
    void stop();

signals:
    void updated();
    void warningOccurred(const QString &message);

private slots:
    void poll();

private:
    void closeQuery();
    bool ensureQuery();
    void sampleCpu();
    void sampleMemory();
    void sampleGpu();
    void sampleDisk();
    void sampleNetwork();
    void sampleProcesses();

    mutable QMutex m_mutex;
    SystemSnapshot m_snap;
    class QTimer *m_timer = nullptr;
    class QTimer *m_warmupTimer = nullptr;
    bool m_running = false;
    bool m_warmedUp = false;

#ifdef Q_OS_WIN
    void *m_query = nullptr; // PDH_HQUERY
    void *m_cpuCounter = nullptr;
    void *m_gpuCounter = nullptr;
    bool m_cpuPdhReady = false;
    bool m_gpuPdhReady = false;
    bool m_haveTimes = false;
    quint64 m_idleTime = 0;
    quint64 m_kernelTime = 0;
    quint64 m_userTime = 0;
    bool m_haveNet = false;
    quint64 m_inOctets = 0;
    quint64 m_outOctets = 0;
    qint64 m_netTickMs = 0;
    bool m_firstCollect = true;
    qreal m_cpuEma = -1;
    qreal m_memEma = -1;
    qreal m_gpuEma = -1;
    qreal m_netUpEma = -1;
    qreal m_netDownEma = -1;
    struct PidSample {
        quint64 procTime = 0;
        quint64 wall = 0;
        bool have = false;
    };
    QHash<quint32, PidSample> m_pidCpu;
    QHash<quint32, qreal> m_procCpuEma;
#endif
};
