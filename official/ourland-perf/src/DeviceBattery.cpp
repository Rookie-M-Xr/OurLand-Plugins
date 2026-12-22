#include "DeviceBattery.h"
#include "DeviceBatteryHid.h"

#include <QTimer>
#include <QSet>
#include <algorithm>
#include <cstring>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  define INITGUID
#  include <initguid.h>
#  include <devpkey.h>
#  include <devguid.h>
#  include <cfgmgr32.h>
#  include <setupapi.h>
#endif

#ifdef Q_OS_WIN
namespace {

// Windows Settings' Bluetooth battery cache (same key BrimDeck / BlueGauge use).
DEFINE_DEVPROPKEY(PKEY_Bluetooth_Battery, 0x104ea319, 0x6ee2, 0x4701, 0xbd, 0x47, 0x8d, 0xdb, 0xf4, 0x25, 0xbb, 0xe5, 2);
// System.Devices.Aep.IsConnected / DeviceAddress
DEFINE_DEVPROPKEY(PKEY_Aep_IsConnected, 0x83da6326, 0x97a6, 0x4088, 0x94, 0x53, 0xa1, 0x92, 0x3f, 0x57, 0x3b, 0x29, 15);
DEFINE_DEVPROPKEY(PKEY_Aep_DeviceAddress, 0x83da6326, 0x97a6, 0x4088, 0x94, 0x53, 0xa1, 0x92, 0x3f, 0x57, 0x3b, 0x29, 12);

QString normalizeAddress(QString s)
{
    s = s.trimmed().toLower();
    s.replace(QLatin1Char(':'), QString());
    s.replace(QLatin1Char('-'), QString());
    s.replace(QLatin1Char(' '), QString());
    if (s.startsWith(QStringLiteral("0x")))
        s = s.mid(2);
    return s;
}

bool isForbiddenAddress(const QString &hex)
{
    if (hex.size() != 12)
        return true;
    // Bluetooth SIG base UUID 0000xxxx-0000-1000-8000-00805f9b34fb, or obviously invalid.
    if (hex == QLatin1String("00805f9b34fb")
        || hex == QLatin1String("000000000000")
        || hex == QLatin1String("ffffffffffff"))
        return true;
    return false;
}

int nameQuality(const QString &name, const QString &id)
{
    int score = 0;
    const QString u = id.toUpper();
    const QString n = name.toLower();
    if (u.contains(QStringLiteral("DEV_")) || u.contains(QStringLiteral("BLUETOOTHDEVICE_")))
        score += 3;
    if (n.contains(QStringLiteral("hands-free")) || n.contains(QStringLiteral("a2dp"))
        || n.contains(QStringLiteral("avrcp")) || n.contains(QStringLiteral("av remote"))
        || n.contains(QStringLiteral("serial port")) || n.contains(QStringLiteral("audio sink")))
        score -= 2;
    if (name.isEmpty())
        score -= 5;
    return score;
}

QString addressFromInstanceId(const QString &id)
{
    // Prefer DEV_<MAC>, then a trailing &<MAC>_ on classic BTHENUM service nodes.
    // Never take the first 12-hex run: that is often the Bluetooth base-UUID suffix
    // 00805f9b34fb, which then fails to merge with the connected Dev_ node.
    const QString u = id.toUpper();
    int at = u.lastIndexOf(QStringLiteral("DEV_"));
    if (at >= 0) {
        const QString hex = normalizeAddress(u.mid(at + 4, 12));
        if (hex.size() == 12 && !isForbiddenAddress(hex))
            return hex;
    }

    QString lastAmp;
    int from = 0;
    while (true) {
        const int amp = u.indexOf(QLatin1Char('&'), from);
        if (amp < 0)
            break;
        const QString hex = normalizeAddress(u.mid(amp + 1, 12));
        const int end = amp + 1 + 12;
        const QChar next = (end < u.size()) ? u.at(end) : QChar();
        const bool bounded = next.isNull() || next == QLatin1Char('_')
                             || next == QLatin1Char('\\') || !next.isLetterOrNumber();
        if (hex.size() == 12 && bounded && !isForbiddenAddress(hex))
            lastAmp = hex;
        from = amp + 1;
    }
    if (!lastAmp.isEmpty())
        return lastAmp;

    QString hex;
    QString lastGood;
    for (QChar c : u) {
        if (c.isDigit() || (c >= QLatin1Char('A') && c <= QLatin1Char('F'))) {
            if (hex.size() < 12)
                hex += c.toLower();
            else
                hex += QLatin1Char('x');
        } else {
            if (hex.size() == 12 && !isForbiddenAddress(hex))
                lastGood = hex;
            hex.clear();
        }
    }
    if (hex.size() == 12 && !isForbiddenAddress(hex))
        lastGood = hex;
    return lastGood;
}

bool getPropString(DEVINST inst, const DEVPROPKEY &key, QString *out)
{
    DEVPROPTYPE type = 0;
    ULONG size = 0;
    if (CM_Get_DevNode_PropertyW(inst, &key, &type, nullptr, &size, 0) != CR_BUFFER_SMALL)
        return false;
    QByteArray buf(int(size), 0);
    if (CM_Get_DevNode_PropertyW(inst, &key, &type, reinterpret_cast<PBYTE>(buf.data()), &size, 0) != CR_SUCCESS)
        return false;
    if (type == DEVPROP_TYPE_STRING) {
        *out = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(buf.constData()));
        return !out->isEmpty();
    }
    if (type == DEVPROP_TYPE_STRING_LIST) {
        *out = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(buf.constData()));
        return !out->isEmpty();
    }
    return false;
}

bool getPropBool(DEVINST inst, const DEVPROPKEY &key, bool *out)
{
    DEVPROPTYPE type = 0;
    ULONG size = 0;
    BYTE raw[16]{};
    size = sizeof(raw);
    if (CM_Get_DevNode_PropertyW(inst, &key, &type, raw, &size, 0) != CR_SUCCESS)
        return false;
    if (type == DEVPROP_TYPE_BOOLEAN) {
        *out = raw[0] != 0;
        return true;
    }
    if (type == DEVPROP_TYPE_BYTE || type == DEVPROP_TYPE_UINT16 || type == DEVPROP_TYPE_UINT32
        || type == DEVPROP_TYPE_INT32) {
        quint32 v = 0;
        memcpy(&v, raw, qMin(sizeof(v), size_t(size)));
        *out = v != 0;
        return true;
    }
    return false;
}

bool getPropBattery(DEVINST inst, int *percent)
{
    DEVPROPTYPE type = 0;
    ULONG size = 0;
    BYTE raw[16]{};
    size = sizeof(raw);
    if (CM_Get_DevNode_PropertyW(inst, &PKEY_Bluetooth_Battery, &type, raw, &size, 0) != CR_SUCCESS)
        return false;
    int v = -1;
    if (type == DEVPROP_TYPE_BYTE)
        v = raw[0];
    else if (type == DEVPROP_TYPE_UINT16 || type == DEVPROP_TYPE_INT16) {
        quint16 s = 0;
        memcpy(&s, raw, sizeof(s));
        v = int(s);
    } else if (type == DEVPROP_TYPE_UINT32 || type == DEVPROP_TYPE_INT32) {
        quint32 s = 0;
        memcpy(&s, raw, sizeof(s));
        v = int(s);
    } else {
        return false;
    }
    if (v < 0 || v > 100)
        return false;
    *percent = v;
    return true;
}

struct Node {
    QString id;
    QString name;
    QString address;
    int percent = -1;
    bool hasBattery = false;
    bool isAep = false;
    bool connected = false;
    bool hasConnected = false;
};

QVector<Node> enumDevNodes()
{
    QVector<Node> out;
    ULONG chars = 0;
    if (CM_Get_Device_ID_List_SizeW(&chars, nullptr, CM_GETIDLIST_FILTER_NONE) != CR_SUCCESS || chars == 0)
        return out;
    QVector<wchar_t> buf;
    buf.resize(int(chars));
    if (CM_Get_Device_ID_ListW(nullptr, buf.data(), chars, CM_GETIDLIST_FILTER_NONE) != CR_SUCCESS)
        return out;

    for (const wchar_t *p = buf.constData(); *p; p += wcslen(p) + 1) {
        const QString id = QString::fromWCharArray(p);
        const QString u = id.toUpper();
        const bool aep = u.startsWith(QStringLiteral("SWD\\AEP"));
        const bool bth = u.startsWith(QStringLiteral("BTH")) || u.contains(QStringLiteral("\\BTH"))
                         || u.startsWith(QStringLiteral("BTHLE")) || u.contains(QStringLiteral("BTHENUM"))
                         || u.contains(QStringLiteral("BTHLEDEVICE"));
        if (!aep && !bth)
            continue;
        // Skip non-Bluetooth AEPs (Wi-Fi / pairing of other buses).
        if (aep && !u.contains(QStringLiteral("E0CBF06C-CD8B-4647-BB8A-263B43F0F974"))
            && !u.contains(QStringLiteral("BB7BB8B1-9F27-4D89-A072-81A8F2021380"))
            && !u.contains(QStringLiteral("BTH")))
            continue;

        DEVINST inst = 0;
        if (CM_Locate_DevNodeW(&inst, const_cast<DEVINSTID_W>(p), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
            continue;

        Node n;
        n.id = id;
        n.isAep = aep;
        getPropString(inst, DEVPKEY_Device_FriendlyName, &n.name);
        QString addr;
        if (getPropString(inst, PKEY_Aep_DeviceAddress, &addr))
            n.address = normalizeAddress(addr);
        if (n.address.isEmpty())
            n.address = addressFromInstanceId(id);
        bool connected = false;
        if (getPropBool(inst, PKEY_Aep_IsConnected, &connected)) {
            n.hasConnected = true;
            n.connected = connected;
        }
        int pct = -1;
        if (getPropBattery(inst, &pct)) {
            n.hasBattery = true;
            n.percent = pct;
        }
        if (n.name.isEmpty() && n.address.isEmpty() && !n.hasBattery)
            continue;
        out.push_back(n);
    }
    return out;
}

} // namespace
#endif // Q_OS_WIN

DeviceBatteryMonitor::DeviceBatteryMonitor(QObject *parent)
    : QObject(parent)
{
    m_timer = new QTimer(this);
    m_timer->setInterval(5000);
    connect(m_timer, &QTimer::timeout, this, &DeviceBatteryMonitor::poll);
}

DeviceBatteryMonitor::~DeviceBatteryMonitor()
{
    stop();
}

QVector<BatteryDevice> DeviceBatteryMonitor::devices() const
{
    QMutexLocker lock(&m_mutex);
    return m_devices;
}

void DeviceBatteryMonitor::start()
{
    if (m_running)
        return;
    m_running = true;
    m_hidTick = 0;
    poll();
    m_timer->start();
}

void DeviceBatteryMonitor::stop()
{
    m_running = false;
    if (m_timer)
        m_timer->stop();
    QMutexLocker lock(&m_mutex);
    m_devices.clear();
}

QVector<BatteryDevice> DeviceBatteryMonitor::readBluetoothCached() const
{
    QVector<BatteryDevice> list;
#ifdef Q_OS_WIN
    const QVector<Node> nodes = enumDevNodes();
    // Address → best battery on a BTH/BTHLE node; address → connected AEP name.
    QHash<QString, int> batteryByAddr;
    QHash<QString, QString> nameByAddr;
    QHash<QString, int> nameScoreByAddr;
    QSet<QString> connectedAddrs;

    for (const Node &n : nodes) {
        if (!n.address.isEmpty() && n.hasBattery)
            batteryByAddr.insert(n.address, n.percent);
        if (!n.address.isEmpty() && !n.name.isEmpty()) {
            const int score = nameQuality(n.name, n.id) + (n.isAep ? 1 : 0);
            if (!nameByAddr.contains(n.address) || score > nameScoreByAddr.value(n.address)) {
                nameByAddr.insert(n.address, n.name);
                nameScoreByAddr.insert(n.address, score);
            }
        }
        if (n.isAep && n.hasConnected && n.connected && !n.address.isEmpty())
            connectedAddrs.insert(n.address);
        // Some classic devices expose connection on the BTH node, not an AEP.
        if (!n.isAep && n.hasConnected && n.connected && !n.address.isEmpty())
            connectedAddrs.insert(n.address);
    }

    // If no AEP IsConnected was found, fall back to "has a live battery node and is present"
    // is unsafe (Windows keeps last level after disconnect). Only list addresses marked connected.
    QSet<QString> seen;
    for (const QString &addr : connectedAddrs) {
        if (!batteryByAddr.contains(addr))
            continue; // connected but no cached level: do not invent
        if (!seen.contains(addr)) {
            seen.insert(addr);
            BatteryDevice d;
            d.id = QStringLiteral("bt:") + addr;
            d.name = nameByAddr.value(addr);
            if (d.name.isEmpty())
                d.name = addr;
            d.percent = batteryByAddr.value(addr);
            d.source = QStringLiteral("bluetooth");
            list.push_back(d);
        }
    }
#endif
    return list;
}

QVector<BatteryDevice> DeviceBatteryMonitor::readHidBatteries() const
{
#ifdef Q_OS_WIN
    return DeviceBatteryHid::scan();
#else
    return {};
#endif
}

void DeviceBatteryMonitor::poll()
{
    if (!m_running)
        return;
    QVector<BatteryDevice> list = readBluetoothCached();
    // HID queries are heavier; do them every other 5s tick (~10s) and always on the first poll.
    if (m_hidTick == 0) {
        const QVector<BatteryDevice> hid = readHidBatteries();
        QSet<QString> names;
        for (const BatteryDevice &d : list)
            names.insert(d.name.toLower());
        for (const BatteryDevice &d : hid) {
            if (d.percent < 0 || d.percent > 100)
                continue;
            // Prefer the Windows Bluetooth cache when the same name already has a level.
            if (names.contains(d.name.toLower()))
                continue;
            list.push_back(d);
        }
    }
    m_hidTick = (m_hidTick + 1) % 2;

    std::sort(list.begin(), list.end(), [](const BatteryDevice &a, const BatteryDevice &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });

    {
        QMutexLocker lock(&m_mutex);
        m_devices = list;
    }
    emit updated();
}
