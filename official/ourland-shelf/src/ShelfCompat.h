#pragma once

#include <QByteArray>
#include <QDebug>
#include <QFile>
#include <QString>

#ifdef Q_OS_WIN
#  include <io.h>
#endif

inline void ourLandLogDebug(const QString &msg)
{
    qDebug().noquote() << "[ourland-shelf]" << msg;
}

inline void ourLandLogWarn(const QString &msg)
{
    qWarning().noquote() << "[ourland-shelf]" << msg;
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
