// SPDX-License-Identifier: GPL-3.0-or-later
#include "configfile.h"
#include <QFile>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <atomic>
#include <thread>
#include <vector>

class ConfigTests : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void replacementWithIdenticalMetadataIsObservedAndPreserved() {
        QTemporaryDir folder;QVERIFY(folder.isValid());const auto path=folder.filePath("winixcopyrc");
        QFile original(path);QVERIFY(original.open(QIODevice::WriteOnly));
        original.write("[Window]\nWindowsStyleTitleBar=false\n");original.close();
        QSettings cached(path,QSettings::IniFormat);QVERIFY(!cached.value("Window/WindowsStyleTitleBar").toBool());
        const auto modified=QFileInfo(path).lastModified();const auto size=QFileInfo(path).size();
        QSaveFile replacement(path);QVERIFY(replacement.open(QIODevice::WriteOnly));
        replacement.write("[Window]\nWindowsStyleTitleBar=true \n");QVERIFY(replacement.commit());
        QFile stamp(path);QVERIFY(stamp.open(QIODevice::ReadWrite));QVERIFY(stamp.setFileTime(modified,QFileDevice::FileModificationTime));stamp.close();
        QCOMPARE(QFileInfo(path).size(),size);QCOMPARE(QFileInfo(path).lastModified(),modified);
        QVERIFY(WinixCopyConfig::Snapshot(path).value("Window/WindowsStyleTitleBar").toBool());
        QVERIFY(WinixCopyConfig::update(path,{{"Window/NormalGeometry",QRect(10,20,450,366)}}));
        const WinixCopyConfig::Snapshot result(path);
        QVERIFY(result.value("Window/WindowsStyleTitleBar").toBool());
        QCOMPARE(result.value("Window/NormalGeometry").toRect(),QRect(10,20,450,366));
    }
    void qtIniTypesAndUnrelatedKeysSurvive() {
        QTemporaryDir folder;const auto path=folder.filePath("winixcopyrc");
        const QStringList paths{"/tmp/a,b","/tmp/with\\slash","/tmp/\"quoted\"",QString::fromUtf8("/tmp/العربية")};
        const QByteArray blob("\0binary\xff",8);
        {QSettings original(path,QSettings::IniFormat);original.setValue("Logs/Directories",paths);original.setValue("Other/Blob",blob);original.sync();}
        QVERIFY(WinixCopyConfig::update(path,{{"Window/AutoClose",false}}));
        const WinixCopyConfig::Snapshot result(path);
        QCOMPARE(result.value("Logs/Directories").toStringList(),paths);QCOMPARE(result.value("Other/Blob").toByteArray(),blob);
        QVERIFY(!result.value("Window/AutoClose",true).toBool());
    }
    void concurrentWritersMergeTheirKeys() {
        QTemporaryDir folder;const auto path=folder.filePath("winixcopyrc");std::atomic<bool> ok=true;
        std::vector<std::thread> writers;
        for(int worker=0;worker<4;++worker)writers.emplace_back([&,worker]{
            for(int n=0;n<8;++n)if(!WinixCopyConfig::update(path,{{QString("Worker%1/Value%2").arg(worker).arg(n),n}}))ok=false;
        });
        for(auto &writer:writers)writer.join();QVERIFY(ok);
        const WinixCopyConfig::Snapshot result(path);
        for(int worker=0;worker<4;++worker)for(int n=0;n<8;++n)QCOMPARE(result.value(QString("Worker%1/Value%2").arg(worker).arg(n)).toInt(),n);
    }
    void concurrentAtomicReplacementNeverHidesExistingPreferences() {
        QTemporaryDir folder;QVERIFY(folder.isValid());const auto path=folder.filePath("winixcopyrc");
        QVERIFY(WinixCopyConfig::update(path,{{"Integration/Enabled",true},{"Window/AutoClose",false}}));
        std::atomic<bool> done=false,writesOk=true;
        int emptyOrChanged=0,reads=0;
        std::thread writer([&]{
            for(int n=0;n<1200;++n)
                if(!WinixCopyConfig::update(path,{{"Window/NormalGeometry",QRect(n%3,64,450,162)}}))writesOk=false;
            done=true;
        });
        while(!done){
            const WinixCopyConfig::Snapshot result(path);++reads;
            if(!result.value("Integration/Enabled",false).toBool()
                ||result.value("Window/AutoClose",true).toBool())++emptyOrChanged;
        }
        writer.join();QVERIFY(writesOk);QVERIFY(reads>0);QCOMPARE(emptyOrChanged,0);
    }
    void lockedConfigurationIsNotOverwritten() {
        QTemporaryDir folder;const auto path=folder.filePath("winixcopyrc");
        QVERIFY(WinixCopyConfig::update(path,{{"Window/AutoClose",true}}));
        QLockFile lock(path+".lock");QVERIFY(lock.tryLock());QString error;
        QVERIFY(!WinixCopyConfig::update(path,{{"Window/AutoClose",false}},{},&error));QVERIFY(!error.isEmpty());
        QVERIFY(WinixCopyConfig::Snapshot(path).value("Window/AutoClose").toBool());
    }
    void preferencesRemainReadableWithoutTemporaryStorage() {
        QTemporaryDir folder;const auto path=folder.filePath("winixcopyrc");
        QVERIFY(WinixCopyConfig::update(path,{{"Logs/Enabled",false},{"Window/WindowsStyleTitleBar",false}}));
        const auto previous=qgetenv("TMPDIR");qputenv("TMPDIR","/proc");
        const WinixCopyConfig::Snapshot result(path);QString error;
        const bool saved=WinixCopyConfig::update(path,{{"Logs/Enabled",true}},{},&error);
        if(previous.isNull())qunsetenv("TMPDIR");else qputenv("TMPDIR",previous);
        QVERIFY(!result.value("Logs/Enabled",true).toBool());
        QVERIFY(!result.value("Window/WindowsStyleTitleBar",true).toBool());
        QVERIFY(!saved);QVERIFY(!error.isEmpty());
        QVERIFY(!WinixCopyConfig::Snapshot(path).value("Logs/Enabled",true).toBool());
    }
};
QTEST_GUILESS_MAIN(ConfigTests)
#include "configfile.moc"
