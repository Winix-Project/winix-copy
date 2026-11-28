// SPDX-License-Identifier: GPL-3.0-or-later
#include "operationlog.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <cstdio>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static bool databaseLocked(const QString &path) {
    for(const auto &fd:QDir("/proc/self/fd").entryList(QDir::AllEntries|QDir::NoDotAndDotDot)) {
        char link[4096];const auto name=QFile::encodeName("/proc/self/fd/"+fd);
        const auto size=readlink(name.constData(),link,sizeof(link));
        if(size>0&&QByteArray(link,size)==QFile::encodeName(path)) {
            QFile info("/proc/self/fdinfo/"+fd);
            if(info.open(QIODevice::ReadOnly)&&info.readAll().contains("POSIX"))return true;
        }
    }
    return false;
}
static int producer(bool legacy) {
    QTemporaryDir temporary;qputenv("WINIXCOPY_LOG_RECOVERY_DIRECTORY",(temporary.path()+"/recovery").toUtf8());qputenv("WINIXCOPY_LOG_DIRECTORY",temporary.path().toUtf8());
    if(legacy) {
        const auto path=temporary.filePath("legacy.sqlite");
        auto db=QSqlDatabase::addDatabase("QSQLITE","legacy");db.setDatabaseName(path);if(!db.open())return 2;
        QSqlQuery q(db);if(!q.exec("PRAGMA journal_mode=WAL")||!q.exec("CREATE TABLE meta(value INTEGER)")||!q.exec("INSERT INTO meta VALUES(1)"))return 3;
        const int lease=::open(QFile::encodeName(path).constData(),O_RDONLY|O_CLOEXEC);
        if(lease<0||flock(lease,LOCK_EX|LOCK_NB)!=0)return 4;
        std::puts(path.toUtf8().constData());std::fflush(stdout);std::getchar();
        q.finish();db.close();::close(lease);
        std::puts("finished");std::fflush(stdout);std::getchar();return 0;
    }
    WinixCopyLog::Writer writer("Copy");if(!writer.error().isEmpty())return 5;
    writer.item("file:///fixture/a","file:///fixture/b","File",1,"Completed");if(!writer.flush())return 6;
    std::puts(writer.path().toUtf8().constData());std::fflush(stdout);std::getchar();writer.finish(0,{});
    std::puts("finished");std::fflush(stdout);std::getchar();return writer.error().isEmpty()?0:7;
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(argc>1)return producer(QString::fromLocal8Bit(argv[1])=="--legacy");
    const auto check=[](bool ok,const char *why){if(!ok){std::fprintf(stderr,"FAIL %s\n",why);std::exit(1);}};
    for(const bool legacy:{false,true}) {
        QProcess source;source.start(QCoreApplication::applicationFilePath(),{legacy?"--legacy":"--producer"});
        check(source.waitForReadyRead(5000),"producer ready");const auto path=QString::fromUtf8(source.readLine()).trimmed();
        check(!path.isEmpty(),"producer supplies database");
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE","locking-reader");db.setDatabaseName(path);db.setConnectOptions("QSQLITE_OPEN_READONLY");
            check(db.open()&&db.transaction(),"reader starts snapshot");QSqlQuery q(db);
            check(q.exec("SELECT * FROM meta")&&q.next(),"reader holds real SQLite locks");
            check(databaseLocked(path),"database is locked before recording probe");
            for(int n=0;n<20;++n)check(WinixCopyLog::isRecording(path),"live lease survives repeated probes");
            check(databaseLocked(path),"recording probe preserves SQLite POSIX locks");
            source.write("\n");source.waitForBytesWritten(1000);check(source.waitForReadyRead(5000),"writer closes");
            check(source.readLine().trimmed()=="finished","writer acknowledges finish");
            check(!WinixCopyLog::isRecording(path),"finished writer releases live lease");
            check(QFileInfo::exists(path+"-shm"),"SHM is retained while reader remains connected");
            check(databaseLocked(path),"reader database lock remains after writer closes");
            q.finish();check(db.commit(),"reader snapshot remains valid");db.close();
        }
        QSqlDatabase::removeDatabase("locking-reader");source.write("\n");source.waitForBytesWritten(1000);
        check(source.waitForFinished(5000)&&source.exitCode()==0,"producer exits cleanly");
        std::printf("PASS %s writer lease and reader lock lifetime\n",legacy?"legacy":"isolated");
    }
    check(!WinixCopyLog::isRecording("/nonexistent/winixcopy-log.sqlite"),"missing recording is inactive");
    QTemporaryDir unsafe;
    const auto path=unsafe.filePath("unsafe.sqlite");
    check(::mkfifo(QFile::encodeName(path+".lease").constData(),0600)==0,"FIFO lease fixture created");
    check(!WinixCopyLog::isRecording(path),"FIFO lease cannot block the viewer");
    QFile::remove(path+".lease");
    QFile linkTarget(unsafe.filePath("foreign-lease"));check(linkTarget.open(QIODevice::WriteOnly),"lease target created");linkTarget.close();
    check(::link(QFile::encodeName(linkTarget.fileName()).constData(),QFile::encodeName(path+".lease").constData())==0,"hardlink lease fixture created");
    const int locked=::open(QFile::encodeName(linkTarget.fileName()).constData(),O_RDONLY|O_CLOEXEC);
    check(locked>=0&&flock(locked,LOCK_EX|LOCK_NB)==0,"foreign lease held");
    check(!WinixCopyLog::isRecording(path),"multiply linked lease is rejected");::close(locked);
    return 0;
}
