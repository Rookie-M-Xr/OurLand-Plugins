// Portions of the HID query and safety rules in this file are derived from
// BrimDeck (https://github.com/MoFeng2223/BrimDeck)
// Copyright MoFeng2223 and contributors.
// Licensed under the Apache License, Version 2.0.
// See ThirdPartyNotices.txt and the Apache 2.0 license text distributed with
// this project / at http://www.apache.org/licenses/LICENSE-2.0

#include "DeviceBatteryHid.h"

#ifdef Q_OS_WIN

#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <setupapi.h>
// MinGW's hidsdi.h/hidpi.h declare C APIs without extern "C"; libhid.a
// exports unmangled C symbols, so wrap the includes to avoid C++ mangling.
extern "C" {
#  include <hidsdi.h>
#  include <hidpi.h>
}
#  include <cfgmgr32.h>
#  include <tlhelp32.h>
#  include <initguid.h>

#  include <QSet>
#  include <QStringList>
#  include <cstring>

namespace {

struct HidInfo
{
    QString path;
    QString name;
    quint16 vendor = 0;
    quint16 product = 0;
    quint16 usagePage = 0;
    quint16 usage = 0;
    int featureLen = 0;
    int inputLen = 0;
    int outputLen = 0;
    bool bluetooth = false;
};

bool pathLooksBluetooth(const QString &path)
{
    const QString u = path.toUpper();
    return u.contains(QStringLiteral("BTH")) || u.contains(QStringLiteral("BLUETOOTH"));
}

HANDLE openHid(const QString &path, bool write)
{
    const std::wstring w = path.toStdWString();
    const DWORD access = GENERIC_READ | (write ? GENERIC_WRITE : 0);
    HANDLE h = CreateFileW(w.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        h = CreateFileW(w.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        nullptr, OPEN_EXISTING, 0, nullptr);
    }
    return h;
}

QString hidName(HANDLE h, const HIDD_ATTRIBUTES &attr)
{
    wchar_t buf[256]{};
    if (HidD_GetProductString(h, buf, sizeof(buf)) && buf[0])
        return QString::fromWCharArray(buf).trimmed();
    return QStringLiteral("HID %1:%2")
        .arg(attr.VendorID, 4, 16, QLatin1Char('0'))
        .arg(attr.ProductID, 4, 16, QLatin1Char('0'));
}

QVector<HidInfo> listHid()
{
    QVector<HidInfo> out;
    GUID guid{};
    HidD_GetHidGuid(&guid);
    HDEVINFO info = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info == INVALID_HANDLE_VALUE)
        return out;
    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(info, nullptr, &guid, i, &iface); ++i) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(info, &iface, nullptr, 0, &need, nullptr);
        if (need == 0)
            continue;
        QByteArray blob(int(need), 0);
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(blob.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(info, &iface, detail, need, nullptr, nullptr))
            continue;
        const QString path = QString::fromWCharArray(detail->DevicePath);
        HANDLE h = openHid(path, false);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        HIDD_ATTRIBUTES attr{};
        attr.Size = sizeof(attr);
        PHIDP_PREPARSED_DATA preparsed = nullptr;
        HIDP_CAPS caps{};
        HidInfo item;
        item.path = path;
        item.bluetooth = pathLooksBluetooth(path);
        if (HidD_GetAttributes(h, &attr)) {
            item.vendor = attr.VendorID;
            item.product = attr.ProductID;
            item.name = hidName(h, attr);
        }
        if (HidD_GetPreparsedData(h, &preparsed) && preparsed) {
            if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS) {
                item.usagePage = caps.UsagePage;
                item.usage = caps.Usage;
                item.featureLen = int(caps.FeatureReportByteLength);
                item.inputLen = int(caps.InputReportByteLength);
                item.outputLen = int(caps.OutputReportByteLength);
            }
            HidD_FreePreparsedData(preparsed);
        }
        CloseHandle(h);
        out.push_back(item);
    }
    SetupDiDestroyDeviceInfoList(info);
    return out;
}

QSet<QString> runningProcessNames()
{
    QSet<QString> names;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return names;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            names.insert(QString::fromWCharArray(pe.szExeFile).toLower());
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return names;
}

// Two-step vendor queries stand aside while the brand's own software is running
// (BrimDeck DeviceSafety / VendorSoftware).
bool vendorSoftwareRunning(quint16 vendor, const QSet<QString> &procs)
{
    auto has = [&](const QStringList &needles) {
        for (const QString &n : procs) {
            for (const QString &k : needles) {
                if (n.contains(k, Qt::CaseInsensitive))
                    return true;
            }
        }
        return false;
    };
    switch (vendor) {
    case 0x3367: // Endgame Gear
        return has({QStringLiteral("endgamegear"), QStringLiteral("endgame gear"),
                    QStringLiteral("endgame_gear")});
    case 0x3554: // VAXEE (common)
    case 0x2EA8:
        return has({QStringLiteral("vaxee")});
    case 0x248A: // Inphic
    case 0x249A:
        return has({QStringLiteral("inphic"), QStringLiteral("英菲克")});
    default:
        return false;
    }
}

bool getFeature(HANDLE h, QByteArray *report)
{
    if (report->isEmpty())
        return false;
    return HidD_GetFeature(h, report->data(), ULONG(report->size()));
}

bool setFeature(HANDLE h, const QByteArray &report)
{
    if (report.isEmpty())
        return false;
    return HidD_SetFeature(h, const_cast<char *>(report.constData()), ULONG(report.size()));
}

bool queryFeature(const HidInfo &info, const QByteArray &request, int waitMs, QByteArray *reply)
{
    HANDLE h = openHid(info.path, true);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    QByteArray req = request;
    if (info.featureLen > 0 && req.size() < info.featureLen)
        req.resize(info.featureLen, 0);
    const bool okSet = setFeature(h, req);
    if (waitMs > 0)
        Sleep(DWORD(waitMs));
    QByteArray rec(qMax(info.featureLen, req.size()), 0);
    if (!rec.isEmpty())
        rec[0] = req.isEmpty() ? 0 : req[0];
    const bool okGet = okSet && getFeature(h, &rec);
    CloseHandle(h);
    if (!okGet)
        return false;
    *reply = rec;
    return true;
}

int clampPercent(int v)
{
    if (v < 0 || v > 100)
        return -1;
    return v;
}

BatteryDevice makeDev(const HidInfo &info, int percent, const QString &prefix)
{
    BatteryDevice d;
    d.id = prefix + QStringLiteral(":") + info.path.toLower();
    d.name = info.name.isEmpty() ? QStringLiteral("设备") : info.name;
    d.percent = percent;
    d.source = QStringLiteral("hid");
    return d;
}

// Standard HID Power Device / Battery System usage pages: read-only GetFeature,
// no vendor command written.
int readStandardHidBattery(const HidInfo &info)
{
    if (!(info.usagePage == 0x84 || info.usagePage == 0x85))
        return -1;
    HANDLE h = openHid(info.path, false);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    PHIDP_PREPARSED_DATA preparsed = nullptr;
    int found = -1;
    if (HidD_GetPreparsedData(h, &preparsed) && preparsed) {
        HIDP_CAPS caps{};
        if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS && caps.NumberFeatureValueCaps > 0) {
            QVector<HIDP_VALUE_CAPS> vcaps(int(caps.NumberFeatureValueCaps));
            USHORT n = caps.NumberFeatureValueCaps;
            if (HidP_GetValueCaps(HidP_Feature, vcaps.data(), &n, preparsed) == HIDP_STATUS_SUCCESS) {
                for (int i = 0; i < int(n); ++i) {
                    const HIDP_VALUE_CAPS &c = vcaps[i];
                    const bool bat = (c.UsagePage == 0x84 && (c.NotRange.Usage == 0x04 || c.NotRange.Usage == 0x12))
                                     || (c.UsagePage == 0x85 && (c.NotRange.Usage == 0x65 || c.NotRange.Usage == 0x66
                                                                 || c.NotRange.Usage == 0x67));
                    if (!bat)
                        continue;
                    QByteArray report(qMax(2, int(caps.FeatureReportByteLength)), 0);
                    report[0] = char(c.ReportID);
                    if (!HidD_GetFeature(h, report.data(), ULONG(report.size())))
                        continue;
                    ULONG val = 0;
                    if (HidP_GetUsageValue(HidP_Feature, c.UsagePage, 0, c.NotRange.Usage,
                                           &val, preparsed, report.data(), ULONG(report.size()))
                        == HIDP_STATUS_SUCCESS) {
                        if (c.LogicalMax > c.LogicalMin && c.LogicalMax > 1 && val <= ULONG(c.LogicalMax)) {
                            const int pct = int(qRound(100.0 * qreal(qint64(val) - c.LogicalMin)
                                                       / qreal(c.LogicalMax - c.LogicalMin)));
                            found = clampPercent(pct);
                        } else {
                            found = clampPercent(int(val));
                        }
                        if (found >= 0)
                            break;
                    }
                }
            }
        }
        HidD_FreePreparsedData(preparsed);
    }
    CloseHandle(h);
    return found;
}

// Compact Logitech HID++ 2.0 / 1.0 battery read (cabled or receiver 0xFF00 / headset).
int readHidppBattery(const HidInfo &info)
{
    if (info.vendor != 0x046D)
        return -1;
    if (!(info.usagePage == 0xFF00 || info.usagePage == 0xFF43))
        return -1;

    auto exchange = [&](const QByteArray &msg, QByteArray *out) -> bool {
        HANDLE h = openHid(info.path, true);
        if (h == INVALID_HANDLE_VALUE)
            return false;
        QByteArray send = msg;
        const int need = (uchar(msg[0]) == 0x11) ? 20 : 7;
        if (send.size() < need)
            send.resize(need, 0);
        DWORD written = 0;
        bool ok = WriteFile(h, send.constData(), DWORD(send.size()), &written, nullptr);
        if (ok) {
            QByteArray rec(qMax(need, info.inputLen), 0);
            DWORD got = 0;
            // Short wait for the reply; give up quickly on error (do not hang the poll).
            COMMTIMEOUTS to{};
            to.ReadTotalTimeoutConstant = 80;
            to.ReadIntervalTimeout = 20;
            SetCommTimeouts(h, &to);
            ok = ReadFile(h, rec.data(), DWORD(rec.size()), &got, nullptr) && got > 0;
            if (ok) {
                rec.resize(int(got));
                *out = rec;
            }
        }
        CloseHandle(h);
        return ok;
    };

    // HID++ 2.0: get feature 0x1000 (Battery Status) or 0x1004 (Unified Battery) via root (index 0).
    auto getFeatureIndex = [&](quint16 feat) -> int {
        QByteArray req(7, 0);
        req[0] = 0x10;
        req[1] = char(0xFF);
        req[2] = 0x00;
        req[3] = 0x0D; // root getFeature, swId 0x0D
        req[4] = char((feat >> 8) & 0xFF);
        req[5] = char(feat & 0xFF);
        QByteArray rec;
        if (!exchange(req, &rec) || rec.size() < 7)
            return -1;
        if (uchar(rec[0]) == 0x10 && uchar(rec[2]) == 0x8F)
            return -1; // error
        return int(uchar(rec[4]));
    };

    const int idx1004 = getFeatureIndex(0x1004);
    if (idx1004 > 0) {
        QByteArray req(20, 0);
        req[0] = 0x11;
        req[1] = char(0xFF);
        req[2] = char(idx1004);
        req[3] = 0x1D; // function 1 << 4 | swId
        QByteArray rec;
        if (exchange(req, &rec) && rec.size() >= 5) {
            const int pct = clampPercent(int(uchar(rec[4])));
            if (pct >= 0)
                return pct;
        }
    }
    const int idx1000 = getFeatureIndex(0x1000);
    if (idx1000 > 0) {
        QByteArray req(7, 0);
        req[0] = 0x10;
        req[1] = char(0xFF);
        req[2] = char(idx1000);
        req[3] = 0x0D; // function 0
        QByteArray rec;
        if (exchange(req, &rec) && rec.size() >= 5) {
            const int pct = clampPercent(int(uchar(rec[4])));
            if (pct >= 0)
                return pct;
        }
    }

    // HID++ 1.0 register 0x07 (battery status): discharge in byte 4, often 0-7 scale or percent.
    {
        QByteArray req(7, 0);
        req[0] = 0x10;
        req[1] = char(0xFF);
        req[2] = 0x00;
        req[3] = char(0x81); // get register
        req[4] = 0x07;
        QByteArray rec;
        if (exchange(req, &rec) && rec.size() >= 7 && uchar(rec[2]) != 0x8F) {
            const int a = int(uchar(rec[4]));
            if (a <= 100) {
                if (a <= 7) {
                    static const int kMap[] = {0, 5, 15, 30, 50, 70, 90, 100};
                    return kMap[qBound(0, a, 7)];
                }
                return clampPercent(a);
            }
        }
    }
    return -1;
}

int parseReplyByte(const QByteArray &rec, int index)
{
    if (index < 0 || index >= rec.size())
        return -1;
    return clampPercent(int(uchar(rec[index])));
}

} // namespace

QVector<BatteryDevice> DeviceBatteryHid::scan()
{
    QVector<BatteryDevice> out;
    const QVector<HidInfo> infos = listHid();
    if (infos.isEmpty())
        return out;
    const QSet<QString> procs = runningProcessNames();
    QSet<QString> claimed;

    auto add = [&](const BatteryDevice &d) {
        if (d.percent < 0)
            return;
        for (const BatteryDevice &e : out) {
            if (e.id == d.id)
                return;
        }
        out.push_back(d);
    };

    for (const HidInfo &info : infos) {
        if (info.bluetooth)
            continue; // Bluetooth level comes from the Windows cache, do not open/disturb.
        if (claimed.contains(info.path))
            continue;

        const int stdPct = readStandardHidBattery(info);
        if (stdPct >= 0) {
            claimed.insert(info.path);
            add(makeDev(info, stdPct, QStringLiteral("hid-std")));
            continue;
        }

        if (info.vendor == 0x046D && (info.usagePage == 0xFF00 || info.usagePage == 0xFF43)) {
            const int pct = readHidppBattery(info);
            claimed.insert(info.path);
            if (pct >= 0)
                add(makeDev(info, pct, QStringLiteral("hid-logitech")));
            continue;
        }

        if (vendorSoftwareRunning(info.vendor, procs))
            continue; // stand aside: do not send two-step vendor frames

        // A few well-known vendor feature queries used by BrimDeck (read-only request/reply).
        // On any error the device is skipped; nothing is treated as a battery if the reply is unreadable.
        struct Rule {
            quint16 vendor;
            quint16 usagePage;
            int featureLen;
            QByteArray request;
            int waitMs;
            int percentIndex;
        };
        const Rule rules[] = {
            // VGN / Attack Shark style 0xFF00 feature (common 2.4G dongles)
            {0x2EA8, 0xFF00, 0, QByteArray("\x00\x00\x00\x02", 4), 40, 4},
            {0x3252, 0xFF00, 0, QByteArray("\x00\x00\x00\x02", 4), 40, 4},
            // ATK / Compx-like
            {0x3554, 0xFF00, 0, QByteArray("\x05\x00", 2), 40, 2},
        };
        for (const Rule &r : rules) {
            if (info.vendor != r.vendor)
                continue;
            if (r.usagePage && info.usagePage != r.usagePage)
                continue;
            if (r.featureLen && info.featureLen != r.featureLen)
                continue;
            QByteArray rec;
            if (!queryFeature(info, r.request, r.waitMs, &rec))
                break;
            const int pct = parseReplyByte(rec, r.percentIndex);
            claimed.insert(info.path);
            if (pct >= 0)
                add(makeDev(info, pct, QStringLiteral("hid-vendor")));
            break;
        }
    }
    return out;
}

#else // !Q_OS_WIN

QVector<BatteryDevice> DeviceBatteryHid::scan()
{
    return {};
}

#endif
