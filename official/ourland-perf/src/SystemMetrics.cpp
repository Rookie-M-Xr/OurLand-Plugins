#include "SystemMetrics.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <pdh.h>
#  include <pdhmsg.h>
#  include <iphlpapi.h>
#  include <psapi.h>
#  include <tlhelp32.h>
#  include <winver.h>
#endif

namespace {

qreal ema(qreal previous, qreal sample)
{
    if (previous < 0)
        return sample;
    return previous * 0.55 + sample * 0.45;
}

#ifdef Q_OS_WIN
quint64 fileTimeToU64(const FILETIME &ft)
{
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return u.QuadPart;
}

bool isIgnoredIface(const MIB_IFROW &row)
{
    if (row.dwType == MIB_IF_TYPE_LOOPBACK)
        return true;
    if (row.dwOperStatus != IF_OPER_STATUS_OPERATIONAL
        && row.dwOperStatus != IF_OPER_STATUS_CONNECTED)
        return true;
    return false;
}

qreal readPdhDouble(PDH_HCOUNTER counter)
{
    PDH_FMT_COUNTERVALUE value{};
    const PDH_STATUS st = PdhGetFormattedCounterValue(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
                                                      nullptr, &value);
    if (st != ERROR_SUCCESS || (value.CStatus != ERROR_SUCCESS && value.CStatus != PDH_CSTATUS_VALID_DATA))
        return -1;
    if (!std::isfinite(value.doubleValue) || value.doubleValue < 0)
        return -1;
    return value.doubleValue;
}
#endif

} // namespace

SystemMetrics::SystemMetrics(QObject *parent)
    : QObject(parent)
{
    m_timer = new QTimer(this);
    // 2 s steady-state interval to lower idle CPU; poll() uses real wall-clock deltas.
    m_timer->setInterval(2000);
    connect(m_timer, &QTimer::timeout, this, &SystemMetrics::poll);

    m_warmupTimer = new QTimer(this);
    m_warmupTimer->setSingleShot(true);
    m_warmupTimer->setInterval(250);
    connect(m_warmupTimer, &QTimer::timeout, this, &SystemMetrics::poll);
}

SystemMetrics::~SystemMetrics()
{
    stop();
}

SystemSnapshot SystemMetrics::snapshot() const
{
    QMutexLocker lock(&m_mutex);
    return m_snap;
}

void SystemMetrics::warmup()
{
    if (m_warmedUp || m_running)
        return;
    m_warmedUp = true;
#ifdef Q_OS_WIN
    ensureQuery();
#endif
    // First poll establishes PDH/CPU/Net/Process baselines; quick follow-up 250ms later
    // produces a complete warm snapshot so opening the card shows live data immediately.
    poll();
    if (m_warmupTimer)
        m_warmupTimer->start();
}

void SystemMetrics::start()
{
    if (m_running)
        return;
    m_running = true;
    m_warmedUp = true;
#ifdef Q_OS_WIN
    const bool cold = !m_query || m_firstCollect;
    if (!m_query)
        ensureQuery();
#else
    const bool cold = false;
#endif
    poll();
    if (cold && m_warmupTimer)
        m_warmupTimer->start();
    if (m_timer)
        m_timer->start();
}

void SystemMetrics::pause()
{
    m_running = false;
    if (m_timer)
        m_timer->stop();
    // Keep PDH query, baselines, and last snapshot warm so re-opening the card is instant.
}

void SystemMetrics::stop()
{
    m_running = false;
    m_warmedUp = false;
    if (m_timer)
        m_timer->stop();
    if (m_warmupTimer)
        m_warmupTimer->stop();
#ifdef Q_OS_WIN
    closeQuery();
    m_firstCollect = true;
    m_haveTimes = false;
    m_haveNet = false;
    m_cpuEma = m_memEma = m_gpuEma = -1;
    m_netUpEma = m_netDownEma = -1;
    m_pidCpu.clear();
    m_procCpuEma.clear();
    {
        QMutexLocker lock(&m_mutex);
        m_snap = SystemSnapshot{};
    }
#endif
}

#ifdef Q_OS_WIN

void SystemMetrics::closeQuery()
{
    if (m_query) {
        PdhCloseQuery(static_cast<PDH_HQUERY>(m_query));
        m_query = nullptr;
    }
    m_cpuCounter = nullptr;
    m_gpuCounter = nullptr;
    m_cpuPdhReady = false;
    m_gpuPdhReady = false;
}

bool SystemMetrics::ensureQuery()
{
    if (m_query)
        return true;
    PDH_HQUERY query = nullptr;
    const PDH_STATUS openSt = PdhOpenQueryW(nullptr, 0, &query);
    if (openSt != ERROR_SUCCESS) {
        emit warningOccurred(QStringLiteral("PDH PdhOpenQueryW failed status=0x%1")
                                 .arg(static_cast<qulonglong>(openSt), 0, 16));
        return false;
    }
    m_query = query;

    PDH_HCOUNTER cpu = nullptr;
    if (PdhAddEnglishCounterW(query, L"\\Processor Information(_Total)\\% Processor Time", 0, &cpu) == ERROR_SUCCESS
        || PdhAddEnglishCounterW(query, L"\\Processor(_Total)\\% Processor Time", 0, &cpu) == ERROR_SUCCESS) {
        m_cpuCounter = cpu;
        m_cpuPdhReady = true;
    }

    PDH_HCOUNTER gpu = nullptr;
    if (PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &gpu) == ERROR_SUCCESS) {
        m_gpuCounter = gpu;
        m_gpuPdhReady = true;
    }

    m_firstCollect = true;
    PdhCollectQueryData(query);
    return true;
}

void SystemMetrics::sampleCpu()
{
    qreal raw = -1;
    if (m_cpuPdhReady && m_cpuCounter && !m_firstCollect)
        raw = readPdhDouble(static_cast<PDH_HCOUNTER>(m_cpuCounter));

    if (raw < 0) {
        FILETIME idle{}, kernel{}, user{};
        if (GetSystemTimes(&idle, &kernel, &user)) {
            const quint64 i = fileTimeToU64(idle);
            const quint64 k = fileTimeToU64(kernel);
            const quint64 u = fileTimeToU64(user);
            if (m_haveTimes) {
                const quint64 di = i - m_idleTime;
                const quint64 dk = k - m_kernelTime;
                const quint64 du = u - m_userTime;
                const quint64 total = dk + du;
                if (total > 0)
                    raw = 100.0 * qreal(total - di) / qreal(total);
            }
            m_idleTime = i;
            m_kernelTime = k;
            m_userTime = u;
            m_haveTimes = true;
        }
    }

    if (raw < 0)
        return;
    raw = qBound(0.0, raw, 100.0);
    m_cpuEma = ema(m_cpuEma, raw);
    QMutexLocker lock(&m_mutex);
    m_snap.cpuValid = true;
    m_snap.cpuPercent = m_cpuEma;
}

void SystemMetrics::sampleMemory()
{
    MEMORYSTATUSEX st;
    st.dwLength = sizeof(st);
    if (!GlobalMemoryStatusEx(&st) || st.ullTotalPhys == 0)
        return;
    const quint64 used = st.ullTotalPhys - st.ullAvailPhys;
    const qreal raw = 100.0 * qreal(used) / qreal(st.ullTotalPhys);
    m_memEma = ema(m_memEma, qBound(0.0, raw, 100.0));
    QMutexLocker lock(&m_mutex);
    m_snap.memValid = true;
    m_snap.memPercent = m_memEma;
    m_snap.memUsedBytes = used;
    m_snap.memTotalBytes = st.ullTotalPhys;
}

void SystemMetrics::sampleGpu()
{
    if (!m_gpuPdhReady || !m_gpuCounter || m_firstCollect)
        return;

    DWORD size = 0;
    DWORD count = 0;
    PDH_STATUS st = PdhGetFormattedCounterArrayW(static_cast<PDH_HCOUNTER>(m_gpuCounter),
                                                 PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, nullptr);
    if (st != PDH_MORE_DATA || size == 0)
        return;
    QByteArray buf(int(size), 0);
    auto *items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buf.data());
    st = PdhGetFormattedCounterArrayW(static_cast<PDH_HCOUNTER>(m_gpuCounter),
                                      PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, items);
    if (st != ERROR_SUCCESS || count == 0)
        return;

    qreal best3d = -1;
    qreal bestAny = -1;
    for (DWORD i = 0; i < count; ++i) {
        const PDH_FMT_COUNTERVALUE &v = items[i].FmtValue;
        if (v.CStatus != ERROR_SUCCESS && v.CStatus != PDH_CSTATUS_VALID_DATA)
            continue;
        if (!std::isfinite(v.doubleValue) || v.doubleValue < 0)
            continue;
        const qreal val = qBound(0.0, v.doubleValue, 100.0);
        bestAny = qMax(bestAny, val);
        const wchar_t *name = items[i].szName ? items[i].szName : L"";
        const QString n = QString::fromWCharArray(name).toLower();
        if (n.contains(QStringLiteral("engtype_3d")) || n.contains(QStringLiteral("3d")))
            best3d = qMax(best3d, val);
    }
    const qreal raw = best3d >= 0 ? best3d : bestAny;
    if (raw < 0)
        return;
    m_gpuEma = ema(m_gpuEma, raw);
    QMutexLocker lock(&m_mutex);
    m_snap.gpuValid = true;
    m_snap.gpuPercent = m_gpuEma;
}

void SystemMetrics::sampleDisk()
{
    const DWORD mask = GetLogicalDrives();
    quint64 total = 0;
    quint64 freeBytes = 0;
    for (int i = 0; i < 26; ++i) {
        if ((mask & (1u << i)) == 0)
            continue;
        wchar_t root[4] = { wchar_t(L'A' + i), L':', L'\\', 0 };
        if (GetDriveTypeW(root) != DRIVE_FIXED)
            continue;
        ULARGE_INTEGER avail{}, tot{}, fr{};
        if (!GetDiskFreeSpaceExW(root, &avail, &tot, &fr) || tot.QuadPart == 0)
            continue;
        total += tot.QuadPart;
        freeBytes += fr.QuadPart;
    }
    if (total == 0)
        return;
    const quint64 used = total > freeBytes ? total - freeBytes : 0;
    QMutexLocker lock(&m_mutex);
    m_snap.diskValid = true;
    m_snap.diskUsedBytes = used;
    m_snap.diskTotalBytes = total;
    m_snap.diskPercent = 100.0 * qreal(used) / qreal(total);
}

void SystemMetrics::sampleNetwork()
{
    ULONG size = 0;
    GetIfTable(nullptr, &size, FALSE);
    if (size == 0)
        return;
    QByteArray buf(int(size), 0);
    auto *table = reinterpret_cast<MIB_IFTABLE *>(buf.data());
    if (GetIfTable(table, &size, FALSE) != NO_ERROR)
        return;
    quint64 in = 0;
    quint64 out = 0;
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const MIB_IFROW &row = table->table[i];
        if (isIgnoredIface(row))
            continue;
        in += row.dwInOctets;
        out += row.dwOutOctets;
    }

    const qint64 now = GetTickCount64();
    if (m_haveNet && now > m_netTickMs) {
        const qreal dt = qreal(now - m_netTickMs) / 1000.0;
        if (dt > 0.2) {
            const qreal up = qMax(0.0, qreal(qint64(out - m_outOctets)) / dt);
            const qreal down = qMax(0.0, qreal(qint64(in - m_inOctets)) / dt);
            m_netUpEma = ema(m_netUpEma, up);
            m_netDownEma = ema(m_netDownEma, down);
            QMutexLocker lock(&m_mutex);
            m_snap.netValid = true;
            m_snap.netUpBps = m_netUpEma;
            m_snap.netDownBps = m_netDownEma;
        }
    }
    m_inOctets = in;
    m_outOctets = out;
    m_netTickMs = now;
    m_haveNet = true;
}

QString processFileBase(const QString &path, const QString &fallback)
{
    QString n = path;
    const int slash = qMax(n.lastIndexOf(QLatin1Char('\\')), n.lastIndexOf(QLatin1Char('/')));
    if (slash >= 0)
        n = n.mid(slash + 1);
    if (n.isEmpty())
        n = fallback;
    if (n.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
        n.chop(4);
    return n;
}

bool isRuntimeHostName(const QString &base)
{
    const QString n = base.toLower();
    return n == QLatin1String("node")
        || n == QLatin1String("python") || n == QLatin1String("pythonw") || n == QLatin1String("python3")
        || n == QLatin1String("java") || n == QLatin1String("javaw")
        || n == QLatin1String("pwsh") || n == QLatin1String("powershell")
        || n == QLatin1String("ruby") || n == QLatin1String("php")
        || n == QLatin1String("deno") || n == QLatin1String("bun");
}

bool isGenericDescription(const QString &desc)
{
    const QString d = desc.trimmed().toLower();
    if (d.isEmpty())
        return true;
    if (d == QLatin1String("node.js") || d.startsWith(QLatin1String("node.js ")))
        return true;
    if (d.contains(QLatin1String("javascript runtime")))
        return true;
    if (d == QLatin1String("python") || d.startsWith(QLatin1String("python ")))
        return true;
    return false;
}

QString queryFileDescription(const QString &path)
{
    if (path.isEmpty())
        return {};
    const std::wstring w = path.toStdWString();
    DWORD dummy = 0;
    const DWORD size = GetFileVersionInfoSizeW(w.c_str(), &dummy);
    if (size == 0 || size > 1024 * 1024)
        return {};
    QByteArray buf(int(size), 0);
    if (!GetFileVersionInfoW(w.c_str(), 0, size, buf.data()))
        return {};
    struct LangCode { WORD lang; WORD code; };
    LangCode *trans = nullptr;
    UINT transLen = 0;
    if (!VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation",
                        reinterpret_cast<LPVOID *>(&trans), &transLen)
        || !trans || transLen < sizeof(LangCode))
        return {};
    const QString key = QStringLiteral("\\StringFileInfo\\%1%2\\FileDescription")
                            .arg(trans->lang, 4, 16, QLatin1Char('0'))
                            .arg(trans->code, 4, 16, QLatin1Char('0'));
    const std::wstring keyW = key.toStdWString();
    wchar_t *desc = nullptr;
    UINT descLen = 0;
    if (!VerQueryValueW(buf.data(), keyW.c_str(), reinterpret_cast<LPVOID *>(&desc), &descLen)
        || !desc || descLen == 0)
        return {};
    return QString::fromWCharArray(desc).trimmed();
}

QString runtimeOwnerName(const QString &path)
{
    QString p = path;
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QString lower = p.toLower();
    if (lower.contains(QLatin1String("cursor-agent")))
        return QStringLiteral("Cursor Agent");
    if (lower.contains(QLatin1String("/cursor/")))
        return QStringLiteral("Cursor");
    if (lower.contains(QLatin1String("claudecode")) || lower.contains(QLatin1String("claude-code")))
        return QStringLiteral("Claude Code");
    return {};
}

QString processDisplayName(const QString &path, const QString &fallback)
{
    const QString base = processFileBase(path, fallback);
    if (isRuntimeHostName(base)) {
        const QString owner = runtimeOwnerName(path);
        if (!owner.isEmpty())
            return owner;
    }
    const QString desc = queryFileDescription(path);
    if (!desc.isEmpty() && !isGenericDescription(desc))
        return desc;
    return base;
}

QString iconPathFor(const QString &exePath, const QString &displayName)
{
    if (displayName == QLatin1String("Cursor")
        || displayName == QLatin1String("Cursor Agent")) {
        QString dir = exePath;
        for (int i = 0; i < 8; ++i) {
            const int slash = qMax(dir.lastIndexOf(QLatin1Char('\\')),
                                   dir.lastIndexOf(QLatin1Char('/')));
            if (slash <= 2)
                break;
            dir = dir.left(slash);
            const QString cand = dir + QStringLiteral("/Cursor.exe");
            if (QFile::exists(cand))
                return QDir::toNativeSeparators(cand);
            const QString cand2 = dir + QStringLiteral("/cursor.exe");
            if (QFile::exists(cand2))
                return QDir::toNativeSeparators(cand2);
        }
    }
    return exePath;
}

QString cachedDisplayName(const QString &path, const QString &fallback)
{
    const QString key = path.isEmpty()
        ? (QStringLiteral("#") + fallback.toLower())
        : path.toLower();
    static QHash<QString, QString> cache;
    const auto it = cache.constFind(key);
    if (it != cache.cend())
        return it.value();
    const QString name = processDisplayName(path, fallback);
    cache.insert(key, name);
    return name;
}

QString cachedIconPath(const QString &path, const QString &display)
{
    const QString key = path.isEmpty()
        ? (QStringLiteral("#") + display.toLower())
        : path.toLower();
    static QHash<QString, QString> cache;
    const auto it = cache.constFind(key);
    if (it != cache.cend())
        return it.value();
    const QString icon = iconPathFor(path, display);
    cache.insert(key, icon);
    return icon;
}

quint64 readResidentMemory(HANDLE h, bool *ok)
{
    *ok = false;
    struct MemEx2 {
        DWORD cb;
        DWORD PageFaultCount;
        SIZE_T PeakWorkingSetSize;
        SIZE_T WorkingSetSize;
        SIZE_T QuotaPeakPagedPoolUsage;
        SIZE_T QuotaPagedPoolUsage;
        SIZE_T QuotaPeakNonPagedPoolUsage;
        SIZE_T QuotaNonPagedPoolUsage;
        SIZE_T PagefileUsage;
        SIZE_T PeakPagefileUsage;
        SIZE_T PrivateUsage;
        SIZE_T PrivateWorkingSetSize;
        SIZE_T SharedCommitUsage;
    } pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(h, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc))) {
        *ok = true;
        if (pmc.PrivateWorkingSetSize)
            return quint64(pmc.PrivateWorkingSetSize);
        return quint64(pmc.WorkingSetSize);
    }
    PROCESS_MEMORY_COUNTERS pmc2{};
    pmc2.cb = sizeof(pmc2);
    if (GetProcessMemoryInfo(h, &pmc2, sizeof(pmc2))) {
        *ok = true;
        return quint64(pmc2.WorkingSetSize);
    }
    return 0;
}

bool isIgnoredProcess(quint32 pid, const QString &name)
{
    if (pid == 0)
        return true;
    const QString n = name.toLower();
    return n == QLatin1String("idle") || n == QLatin1String("system idle process");
}

void SystemMetrics::sampleProcesses()
{
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;

    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const qreal ncpu = qMax(1.0, qreal(info.dwNumberOfProcessors));
    const quint64 wall = GetTickCount64() * 10000ull;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    QSet<quint32> seen;
    QVector<ProcessEntry> list;

    if (Process32FirstW(snap, &pe)) {
        do {
            const quint32 pid = pe.th32ProcessID;
            const QString fallback = QString::fromWCharArray(pe.szExeFile);
            if (isIgnoredProcess(pid, fallback))
                continue;

            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!h)
                continue;

            QString path;
            wchar_t buf[MAX_PATH];
            DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(h, 0, buf, &n) && n > 0)
                path = QString::fromWCharArray(buf, int(n));
            const QString display = cachedDisplayName(path, fallback);
            if (isIgnoredProcess(pid, display) || display.isEmpty()) {
                CloseHandle(h);
                continue;
            }

            FILETIME create{}, exit{}, kernel{}, user{};
            bool cpuOk = false;
            qreal cpuPct = 0;
            if (GetProcessTimes(h, &create, &exit, &kernel, &user)) {
                const quint64 procTime = fileTimeToU64(kernel) + fileTimeToU64(user);
                PidSample &st = m_pidCpu[pid];
                if (st.have && wall > st.wall && procTime >= st.procTime) {
                    const qreal dt = qreal(wall - st.wall);
                    if (dt > 2000.0 * 10000.0 * 0.2) { // >0.4s in 100ns
                        cpuPct = 100.0 * qreal(procTime - st.procTime) / (dt * ncpu);
                        if (std::isfinite(cpuPct)) {
                            cpuPct = qBound(0.0, cpuPct, 100.0);
                            cpuOk = true;
                        }
                    }
                }
                st.procTime = procTime;
                st.wall = wall;
                st.have = true;
                seen.insert(pid);
            }

            bool memOk = false;
            const quint64 memBytes = readResidentMemory(h, &memOk);
            CloseHandle(h);

            if (!cpuOk && !memOk)
                continue;

            ProcessEntry e;
            e.name = display;
            e.iconPath = cachedIconPath(path, display);
            if (memOk) {
                e.memValid = true;
                e.memBytes = memBytes;
            }
            if (cpuOk) {
                e.cpuValid = true;
                auto emaIt = m_procCpuEma.find(pid);
                const qreal prev = (emaIt == m_procCpuEma.end()) ? -1.0 : emaIt.value();
                e.cpuPercent = ema(prev, cpuPct);
                m_procCpuEma[pid] = e.cpuPercent;
            }
            list.append(e);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    // Drop stale PID samples so reused PIDs don't inherit old times.
    for (auto it = m_pidCpu.begin(); it != m_pidCpu.end(); ) {
        if (!seen.contains(it.key()))
            it = m_pidCpu.erase(it);
        else
            ++it;
    }
    for (auto it = m_procCpuEma.begin(); it != m_procCpuEma.end(); ) {
        if (!seen.contains(it.key()))
            it = m_procCpuEma.erase(it);
        else
            ++it;
    }

    QMutexLocker lock(&m_mutex);
    m_snap.processes = list;
}

#endif // Q_OS_WIN

void SystemMetrics::poll()
{
    if (!m_running)
        return;
#ifdef Q_OS_WIN
    if (m_query)
        PdhCollectQueryData(static_cast<PDH_HQUERY>(m_query));
    sampleMemory();
    sampleDisk();
    if (!m_firstCollect) {
        sampleCpu();
        sampleGpu();
    }
    sampleNetwork();
    sampleProcesses();
    m_firstCollect = false;
    emit updated();
#endif
}
