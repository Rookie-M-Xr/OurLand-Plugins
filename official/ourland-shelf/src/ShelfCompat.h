#pragma once

#include <ourland/NativePluginInterface.h>

#include <QByteArray>
#include <QDebug>
#include <QFile>
#include <QString>

#ifdef Q_OS_WIN
#  include <io.h>
#endif

inline OurLandNative::INativePluginHost *&ourLandShelfLogHost()
{
    static OurLandNative::INativePluginHost *s_host = nullptr;
    return s_host;
}

inline void ourLandSetShelfLogHost(OurLandNative::INativePluginHost *host)
{
    ourLandShelfLogHost() = host;
}

inline bool &ourLandShelfEnglishFlag()
{
    static bool s_en = false;
    return s_en;
}

inline void ourLandSetShelfLanguage(const QString &languageCode)
{
    ourLandShelfEnglishFlag() = languageCode.startsWith(QLatin1String("en"), Qt::CaseInsensitive);
}

inline bool ourLandShelfIsEnglish()
{
    return ourLandShelfEnglishFlag();
}

inline QString shelfTr(const char *zh, const char *en)
{
    return ourLandShelfEnglishFlag() ? QString::fromUtf8(en) : QString::fromUtf8(zh);
}

inline void ourLandLogDebug(const QString &msg)
{
    if (auto *h = ourLandShelfLogHost())
        h->log(OurLandNative::NativeLogLevel::Debug, msg);
    else
        qDebug().noquote() << "[ourland-shelf]" << msg;
}

inline void ourLandLogInfo(const QString &msg)
{
    if (auto *h = ourLandShelfLogHost())
        h->log(OurLandNative::NativeLogLevel::Info, msg);
    else
        qInfo().noquote() << "[ourland-shelf]" << msg;
}

inline void ourLandLogWarn(const QString &msg)
{
    if (auto *h = ourLandShelfLogHost())
        h->log(OurLandNative::NativeLogLevel::Warn, msg);
    else
        qWarning().noquote() << "[ourland-shelf]" << msg;
}

inline void ourLandLogError(const QString &msg)
{
    if (auto *h = ourLandShelfLogHost())
        h->log(OurLandNative::NativeLogLevel::Error, msg);
    else
        qCritical().noquote() << "[ourland-shelf]" << msg;
}

inline bool ourLandWriteFileFlushed(const QString &path, const QByteArray &data)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (!data.isEmpty() && f.write(data) != data.size())
        return false;
    if (!f.flush())
        return false;
#ifdef Q_OS_WIN
    if (f.handle() >= 0)
        _commit(f.handle());
#endif
    f.close();
    return true;
}
