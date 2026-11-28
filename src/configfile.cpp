// SPDX-License-Identifier: GPL-3.0-or-later
#include "configfile.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryFile>
#include <QUuid>

namespace WinixCopyConfig {
namespace {
QString temporaryName(){return QDir::tempPath()+"/winixcopy-config-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+"-XXXXXX";}
bool snapshot(const QString &path,QTemporaryFile &copy,QString &error) {
    QFile source(path);QByteArray data;
    // Open first: QFile::exists() primes path metadata that can describe a
    // different inode after an atomic replacement. A subsequent readAll() can
    // then yield an empty snapshot even though the opened file is nonempty.
    // Read from one stable open file instead of checking the path before open.
    if(source.open(QIODevice::ReadOnly)){
        data=source.readAll();
        if(source.error()!=QFile::NoError){error=source.errorString();return false;}
    }else if(source.exists()){
        error=source.errorString();return false;
    }
    if(!copy.open()||copy.write(data)!=data.size()||!copy.flush()){
        error=copy.errorString();return false;
    }
    return true;
}
}
Snapshot::Snapshot(const QString &path) {
    if(!QFileInfo::exists(path))return;
    QTemporaryFile copy(temporaryName());QString error;
    // Reading preferences must not require free space in the temporary
    // filesystem. Keep ordinary QSettings read availability in that case;
    // atomic writes still fail explicitly without a usable staging file.
    const auto filename=snapshot(path,copy,error)?copy.fileName():path;
    QSettings ini(filename,QSettings::IniFormat);ini.sync();
    for(const auto &key:ini.allKeys())m_values.insert(key,ini.value(key));
}
bool update(const QString &path,const QVariantMap &values,const QStringList &removed,QString *error) {
    const auto fail=[&](const QString &message){if(error)*error=message;return false;};
    if(!QDir().mkpath(QFileInfo(path).absolutePath()))return fail("Cannot create the configuration directory.");
    // This is the same lock filename used by QSettings, including older
    // clients. Merge only after locking, never from an earlier cached copy.
    QLockFile lock(path+".lock");
    if(!lock.tryLock(1000))return fail("Cannot lock Winix Copy settings.");
    QTemporaryFile copy(temporaryName());QString message;
    if(!snapshot(path,copy,message))return fail(message);
    {
        QSettings ini(copy.fileName(),QSettings::IniFormat);
        for(const auto &key:removed)ini.remove(key);
        for(auto it=values.cbegin();it!=values.cend();++it)ini.setValue(it.key(),it.value());
        ini.sync();
        if(ini.status()!=QSettings::NoError)return fail("Cannot serialize Winix Copy settings.");
    }
    QFile encoded(copy.fileName());
    if(!encoded.open(QIODevice::ReadOnly))return fail(encoded.errorString());
    const auto data=encoded.readAll();
    if(encoded.error()!=QFile::NoError)return fail(encoded.errorString());
    QSaveFile output(path);output.setDirectWriteFallback(false);
    if(!output.open(QIODevice::WriteOnly))return fail(output.errorString());
    if(!QFileInfo::exists(path))output.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
    if(output.write(data)!=data.size()||!output.commit())return fail(output.errorString());
    return true;
}
}
