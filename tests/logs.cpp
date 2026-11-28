// SPDX-License-Identifier: GPL-3.0-or-later
#include "operationlog.h"
#include "logview.h"
#include "joblog.h"
#include <QRegularExpression>
#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QSqlError>
#include <QTemporaryDir>
#include <QUrl>
#include <cstdio>
#include <sys/resource.h>

int main(int argc,char**argv){
    QApplication app(argc,argv);
    QTemporaryDir temporary;if(!temporary.isValid())return 1;
    qputenv("WINIXCOPY_LOG_RECOVERY_DIRECTORY",(temporary.path()+"/recovery").toUtf8());
    qputenv("XDG_CONFIG_HOME",(temporary.path()+"/config").toUtf8());
    qunsetenv("WINIXEXPLORER_DESKTOP_CONFIG_HOME");
    qputenv("WINIXCOPY_LOG_DIRECTORY",temporary.path().toUtf8());
    int count=10000;if(argc>1)count=QString::fromLocal8Bit(argv[1]).toInt();
    auto check=[](bool ok,const char*what){if(!ok){std::fprintf(stderr,"FAIL %s\n",what);std::exit(1);}};
    QString path;QElapsedTimer clock;clock.start();int peak=0;
    {
        WinixCopyLog::Writer writer("Copy");path=writer.path();check(writer.error().isEmpty(),"writer creation");check(WinixCopyLog::isRecording(path),"live writer lease");
        for(int i=0;i<count;++i){
            const QString source="file:///source/"+QString::number(i)+"_%25_%5F_%27_%D8%B9.txt";
            writer.item(source,"file:///destination/"+QString::number(i),"File",i);
            writer.item(source,"file:///destination/"+QString::number(i),"File",i,"Running");
            writer.item(source,"file:///destination/"+QString::number(i),"File",i,"Completed");
        }
        check(writer.flush(),"all events acknowledged");writer.finish(0,{});check(writer.error().isEmpty(),"no logging failure");peak=writer.peakQueue();
    }
    const auto elapsed=clock.elapsed();
    check(!WinixCopyLog::isRecording(path),"finished writer releases its lease");
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE","verify");db.setDatabaseName(path);check(db.open(),"reader open");QSqlQuery q(db);
        check(q.exec("SELECT COUNT(*),COUNT(DISTINCT source),MIN(id),MAX(id),SUM(state='Completed'),SUM(started IS NOT NULL AND finished>=started) FROM items")&&q.next(),"aggregate");
        for(int col:{0,1,3,4,5})check(q.value(col).toInt()==count,"no missing/duplicate IDs, complete states and timestamps");
        check(q.exec("SELECT active,complete,inventory_complete,count,completed,version FROM meta")&&q.next(),"metadata");check(!q.value(0).toBool()&&q.value(1).toBool()&&q.value(2).toBool()&&q.value(3).toInt()==count&&q.value(4).toInt()==count&&q.value(5).toInt()==8,"complete inventory and cached completion count");
        check(q.exec("SELECT COUNT(*),COUNT(DISTINCT item_id),COUNT(DISTINCT attempt_id),MIN(seq),MAX(seq),SUM(state='Completed') FROM results")&&q.next(),"result aggregate");
        for(int col:{0,1,2,4,5})check(q.value(col).toInt()==count,"one distinct result/attempt per copied item and dense result sequence");
        if(count>0)check(q.value(3).toInt()==1,"result sequence starts at one");
        check(q.exec("PRAGMA foreign_key_check")&&!q.next(),"result and attempt references are intact");
        check(q.exec("PRAGMA integrity_check")&&q.next()&&q.value(0).toString()=="ok","SQLite integrity");
    }
    FileLogModel model;check(model.open(path),"model open");check(model.rowCount()==count,"model total without materializing");
    check(model.hasCounts()&&model.itemCount()==count&&model.completedCount()==count,"reader completion summary");
    for(int row:{0,qMax(0,count/2),qMax(0,count-1)})check(model.data(model.index(row,FileLogModel::Name)).isValid(),"random access");
    check(model.cachedRows()<=512,"bounded page cache");
    {
        WinixCopyLog::Writer move("Move");
        move.item("file:///tree","file:///target","Directory",0);move.item("file:///tree/a_%25.txt","file:///target/a_%25.txt","File",1);move.item("file:///tree2/outside","file:///outside","File",1);
        move.subtree("file:///tree","file:///renamed","Completed","Atomic rename");move.finish(1,"Cancelled");
        FileLogModel other;check(other.open(move.path())&&other.rowCount()==2,"one subtree result and one operation cancellation, without invented child results");
        check(other.completedCount()==2,"atomic rename counts directory and descendants but excludes unattempted items");
        auto db=QSqlDatabase::addDatabase("QSQLITE","subtree");db.setDatabaseName(move.path());check(db.open(),"subtree open");QSqlQuery q(db);
        check(q.exec("SELECT destination,state FROM items WHERE source='file:///tree/a_%25.txt'")&&q.next()&&q.value(0).toString()=="file:///renamed/a_%25.txt"&&q.value(1).toString()=="Completed","atomic subtree preserves escaped paths");
        check(q.exec("SELECT state FROM items WHERE source='file:///tree2/outside'")&&q.next()&&q.value(0).toString()=="Not processed","unprocessed cancellation recorded");
    }
    {
        WinixCopyLog::Writer deletion("Delete");deletion.item("file:///tree/a.txt",{},"File",1,"Completed","Individual native completion");
        check(deletion.flush(),"individual deletion flush");
        deletion.subtree("file:///tree",{},"Completed","Directory deletion confirmed");deletion.finish(0,{});
        auto db=QSqlDatabase::addDatabase("QSQLITE","completed-timing");db.setDatabaseName(deletion.path());check(db.open(),"completion detail database");QSqlQuery q(db);
        check(q.exec("SELECT detail FROM items WHERE source='file:///tree/a.txt'")&&q.next()&&q.value(0).toString()=="Individual native completion","containing directory result preserves prior individual completion evidence");
    }
    {
        WinixCopyLog::Writer states("Copy");
        states.item("file:///one","file:///target","File",1,"Completed");check(states.flush(),"initial completed row flush");
        FileLogModel counts;check(counts.open(states.path())&&counts.itemCount()==1&&counts.completedCount()==1,"completed insert counted");
        states.item("file:///one","file:///target","File",1,"Completed");
        states.item("file:///one","file:///target","File",1,"Pending");check(states.flush(),"repeat and discovery flush");counts.refresh();check(counts.completedCount()==1,"repeated completion and discovery do not double count");
        states.item("file:///one","file:///target","File",1,"Running");check(states.flush(),"reopened item flush");counts.refresh();check(counts.completedCount()==0,"completion counter follows state transitions");
        states.finish(1,"Cancelled");counts.refresh();check(counts.completedCount()==0,"cancellation never counts as success");
    }
    {
        WinixCopyLog::Writer legacy("Copy");legacy.item("file:///legacy","file:///target","Directory",0,"Completed");legacy.item("file:///waiting","file:///target/waiting","File",1);legacy.finish(1,"Cancelled");
        auto db=QSqlDatabase::addDatabase("QSQLITE","legacy");db.setDatabaseName(legacy.path());check(db.open(),"legacy fixture open");QSqlQuery q(db);
        check(q.exec("DROP TRIGGER item_count")&&q.exec("UPDATE meta SET version=4"),"version 4 fixture");
        FileLogModel version4;check(version4.open(legacy.path())&&version4.itemCount()==2&&version4.completedCount()==1,"existing version 4 logs remain readable");
        check(q.exec("ALTER TABLE meta DROP COLUMN scope")&&q.exec("UPDATE meta SET version=3"),"version 3 schema without scope");
        FileLogModel version3;check(version3.open(legacy.path())&&!version3.operationOnly()&&version3.itemCount()==2&&version3.completedCount()==1,"existing source-process version 3 logs remain readable without migration");
        check(q.exec("DROP TRIGGER completed_count")&&q.exec("ALTER TABLE meta DROP COLUMN completed")&&q.exec("UPDATE meta SET version=2"),"legacy schema fixture");
        FileLogModel old;check(old.open(legacy.path())&&old.itemCount()==2&&old.completedCount()==1,"legacy log completion summary without migration");
        check(!old.refresh()&&old.completedCount()==1,"unchanged legacy snapshot retains completion count");
        check(q.exec("UPDATE items SET state='Completed' WHERE source='file:///waiting'")&&q.exec("UPDATE meta SET revision=revision+1"),"legacy completion update");
        check(old.refresh()&&old.completedCount()==2,"legacy writer revisions refresh completion summary");
    }
    {
        WinixCopyLog::Writer aliases("Copy");
        aliases.item("https://example.invalid/download","file:///one","File",1,"Completed",{},0,"query-one");
        aliases.item("https://example.invalid/download","file:///two","File",2,"Completed",{},0,"query-two");
        aliases.finish(0,{});FileLogModel aliased;check(aliased.open(aliases.path())&&aliased.rowCount()==2,"redacted URL identities remain distinct");
    }
    {
        WinixCopyLog::Writer formatted("Copy");
        for(int i=1;i<=25;++i)formatted.item(QString("file:///source/item-%1.txt").arg(i),QString("file:///target/item-%1.txt").arg(i),"File",1);
        formatted.item("file:///source/item-1.txt","file:///target/renamed.txt","File",1,"Running");check(formatted.flush(),"format fixture flush");
        FileLogModel view;check(view.open(formatted.path())&&view.rowCount()==0&&view.itemCount()==25,"running and Pending inventory do not reserve result numbers");
        formatted.item("file:///source/item-1.txt","file:///target/renamed.txt","File",1,"Completed");check(formatted.flush(),"format completion flush");view.refresh();
        auto fields=view.textFields(0);check(fields.size()==8&&fields[0]=="#0001","first actual result has its independent number");
        check(QRegularExpression("^[0-9]{2}-[0-9]{2}-[0-9]{4} [0-9]{2}:[0-9]{2}:[0-9]{2}$").match(fields[1]).hasMatch(),"day-month-year and seconds-only timestamp");
        check(fields[3]==QString::fromUtf8("item-1.txt → renamed.txt")&&fields[4]=="/source/"&&fields[5]=="/target/","names and parent locations separated with actual renamed destination");
        for(int i=26;i<=7805;++i)formatted.item(QString("file:///source/item-%1.txt").arg(i),{},"File",1);
        check(formatted.flush(),"grown inventory flush");view.refresh();check(view.textFields(0)[0]=="#0001","inventory growth never affects the result number");formatted.finish(1,"Test ended");
        WinixCopyLog::Writer deletion("Delete");deletion.item("file:///source/gone.txt",{},"File",2,"Completed");deletion.finish(0,{});
        check(view.open(deletion.path())&&view.textFields(0)[5]==QString::fromUtf8("—"),"permanent deletion has no invented destination");
    }
    {
        WinixCopyLog::Writer renamed("Copy");renamed.item("file:///a.txt","file:///out/a.txt","File",1,"Pending");check(renamed.flush(),"rename fixture flush");
        FileLogModel view;check(view.open(renamed.path())&&view.rowCount()==0,"pending record stays hidden");
        renamed.item("file:///a.txt","file:///out/a.txt","File",1,"Completed");check(renamed.flush(),"completion flush");view.refresh();
        renamed.renameDestination("file:///out/a.txt","file:///a-longer-output/renamed.txt");check(renamed.flush(),"rename metadata flush");view.refresh();
        const auto fields=view.textFields(0);check(fields.size()==8&&fields[3]=="a.txt"&&fields[5]=="/out/","later destination mapping never rewrites the historical result");
        renamed.finish(0,{});
    }
    {
        JobLog operation("Extracting");operation.update({{"summary","Extracting"},{"state","running"},{"totalBytes",100},{"value1","/tmp/source.zip"},{"destination","file:///tmp/output/"}});
        operation.update({{"summary","Extracting"},{"state","paused"},{"totalBytes",100}});
        operation.update({{"summary","Extracting"},{"state","stopped"},{"error",0},{"totalBytes",100}});
        FileLogModel generic;check(generic.open(operation.path())&&generic.operationOnly()&&generic.itemCount()==1&&generic.completedCount()==1,"generic publisher records one operation, not fabricated completed files");
        check(generic.textFields(0)[3]=="Extracting"&&generic.textLine(0).contains("individual file events are unavailable"),"operation summary and per-file limitation are explicit");
        QString interrupted;
        {JobLog unknown("Compressing");interrupted=unknown.path();unknown.update({{"summary","Compressing"},{"state","running"}});}
        check(generic.open(interrupted)&&generic.hasWarning()&&generic.textLine(0).contains("UNCONFIRMED"),"viewer disappearance never claims the originating job completed");
    }
    qputenv("WINIXCOPY_LOG_DIRECTORY","/proc/winixcopy-cannot-create-log");
    {WinixCopyLog::Writer failed("Copy");check(!failed.error().isEmpty()&&!failed.flush(),"initial failure observable without hang");}
    struct rusage usage{};getrusage(RUSAGE_SELF,&usage);
    const QJsonObject report{{"rows",count},{"elapsedMs",double(elapsed)},{"databaseBytes",double(QFileInfo(path).size())},{"peakQueue",peak},{"peakRssKiB",double(usage.ru_maxrss)},{"cachedRows",model.cachedRows()},{"missing",0},{"duplicates",0}};
    std::puts(QJsonDocument(report).toJson(QJsonDocument::Compact).constData());
}
