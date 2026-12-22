#pragma once

#include <QObject>
#include <QMutex>
#include <QString>
#include <QVector>
#include <QHash>

struct BatteryDevice
{
    QString id;
    QString name;
    int percent = -1; // 0-100 only when readable
    QString source;   // bluetooth / hid
};

// Connected-device battery list: Windows Bluetooth cache (~5s, no active GATT)
// plus a read-only port of BrimDeck 2.4G/HID protocols. Never invents a percent.
class DeviceBatteryMonitor : public QObject
{
    Q_OBJECT
public:
    explicit DeviceBatteryMonitor(QObject *parent = nullptr);
    ~DeviceBatteryMonitor() override;

    QVector<BatteryDevice> devices() const;

public slots:
    void start();
    void stop();

signals:
    void updated();

private slots:
    void poll();

private:
    QVector<BatteryDevice> readBluetoothCached() const;
    QVector<BatteryDevice> readHidBatteries() const;

    mutable QMutex m_mutex;
    QVector<BatteryDevice> m_devices;
    class QTimer *m_timer = nullptr;
    bool m_running = false;
    int m_hidTick = 0;
};
