// SPDX-License-Identifier: GPL-3.0-or-later
#include "logview.h"
#include "operationlog.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QFile>
#include <QDir>
#include <csignal>
#include <unistd.h>
#include <QTemporaryDir>
#include <cstdio>
#include <sys/resource.h>
int main(int argc,char **argv) {
    struct rlimit noCore{0,0};setrlimit(RLIMIT_CORE,&noCore);
    QApplication app(argc,argv);QTemporaryDir temporary;qputenv("WINIXCOPY_LOG_RECOVERY_DIRECTORY",(temporary.path()+"/recovery").toUtf8());qputenv("WINIXCOPY_LOG_DIRECTORY",temporary.path().toUtf8());
    const auto check=[](bool ok,const char *message){if(!ok){std::fprintf(stderr,"FAIL %s\n",message);std::exit(1);}};
    WinixCopyLog::Writer writer("Copy");check(writer.error().isEmpty(),"writer starts");
    for(int n=0;n<5000;++n)writer.item("file:///fixture/"+QString::number(n),"file:///target/"+QString::number(n),"File",n,"Completed");
    check(writer.flush(),"fixture acknowledged");
    {
        LogReadDatabase db;db.setDatabaseName(writer.path());check(db.open(),"read-only RPC opens");
        LogReadQuery query(db);
        const auto attached=temporary.filePath("must-not-create.sqlite");
        check(!query.exec("ATTACH DATABASE '"+attached+"' AS writable"),"reader rejects attached databases");
        check(!QFileInfo::exists(attached),"read-only helper creates no attached file");
        check(!query.exec("PRAGMA query_only=OFF"),"reader policy cannot be disabled by caller");
        check(!query.exec("CREATE TEMP TABLE forbidden(value)"),"reader rejects temporary writes");
        check(query.exec("SELECT count FROM meta")&&query.next()&&query.value(0).toInt()==5000,"read queries still work after rejected requests");
        query.finish();
        check(query.exec("SELECT printf('%.*c',200000,'x') FROM items LIMIT 200"),"large reader replies use bounded chunks");
        int count=0;
        while(query.next()) {check(query.value(0).toString().size()==200000,"large text row remains complete");++count;}
        check(!query.lastError().isValid()&&count==200,"byte-limited chunks neither skip nor duplicate rows");
    }
    FileLogModel model;check(model.open(writer.path())&&model.itemCount()==5000,"isolated reader opens live log");
    check(model.data(model.index(400,FileLogModel::Name)).isValid(),"reader fetches bounded pages across RPC chunks");
    pid_t reader=-1;
    for(const auto &task:QDir("/proc/self/task").entryList(QDir::Dirs|QDir::NoDotAndDotDot)){
        QFile children("/proc/self/task/"+task+"/children");if(!children.open(QIODevice::ReadOnly))continue;
        for(const auto &pid:children.readAll().simplified().split(' ')){
            QFile cmd("/proc/"+pid+"/cmdline");if(!cmd.open(QIODevice::ReadOnly))continue;
            const auto args=cmd.readAll().split('\0');
            if(args.size()>2&&args[1]=="--read-only"&&args[2]==writer.path().toUtf8())reader=pid.toInt();
        }
    }
    check(reader>0&&::kill(reader,SIGBUS)==0,"only the isolated reader is killed");
    model.refresh();check(model.hasWarning(),"reader exit is reported");
    writer.item("file:///fixture/continued","file:///target/continued","File",1,"Completed");
    check(writer.flush(),"reader failure does not stop source-side logging");
    model.refresh();check(model.itemCount()==5001&&!model.hasWarning(),"a new read-only connection recovers committed progress");
    {
        QFile shm(writer.path()+"-shm");check(shm.open(QIODevice::WriteOnly|QIODevice::Truncate),"only generated SHM is damaged");
    }
    model.refresh();check(model.hasWarning(),"reader fault becomes an incomplete-log warning without killing UI");
    writer.item("file:///fixture/new","file:///target/new","File",1,"Completed");
    // Either the first attempt already recovered, or its retained event is
    // retried by the service. The reader fault must not discard that event.
    writer.flush();QElapsedTimer retry;retry.start();
    while(retry.elapsed()<12000){
        if(writer.error().isEmpty()&&writer.flush())break;
        QThread::msleep(100);
    }
    check(writer.error().isEmpty(),"writer recovers after generated SHM damage");writer.finish(0,{});
    check(model.open(writer.path())&&model.itemCount()==5002&&!model.hasWarning(),"all retained events recover with confirmed completion");
    check(model.data(model.index(4999,FileLogModel::Name)).isValid(),"recovered paging remains available");
    std::puts("PASS viewer survives simultaneous reader/writer SHM mapping faults and replays every retained event");return 0;
}
