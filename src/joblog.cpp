// SPDX-License-Identifier: GPL-3.0-or-later
#include "joblog.h"
#include <QDir>
#include <QUrl>

static QString reportedUrl(const QString &text){
    if(QDir::isAbsolutePath(text))return WinixCopyLog::safeUrl(QUrl::fromLocalFile(text));
    const QUrl url(text);return url.isValid()&&!url.isRelative()?WinixCopyLog::safeUrl(url):QString();
}
JobLog::JobLog(const QString &operation):m_writer(operation.isEmpty()?QStringLiteral("Operation"):operation,QStringLiteral("operation")),m_operation(operation){}
JobLog::~JobLog(){
    if(!m_finished){record("Unconfirmed",m_cancelRequested?"Cancellation was requested by the user; progress reporting ended before a confirmed native result.":"The viewer stopped observing this operation before a confirmed native result.");m_writer.finish(-1,"Native result not observed.");}
}
void JobLog::requestCancel(){
    if(m_finished||m_cancelRequested)return;
    m_cancelRequested=true;
    record(m_snapshot.value("state").toString()=="paused"?"Paused":"Running","Cancellation requested by the user; awaiting the originating job's result.");
}
void JobLog::record(const QString &state,const QString &detail,int error){
    QString destination=m_snapshot.value("value2").toString();if(destination.isEmpty())destination=m_snapshot.value("destination").toString();
    const qint64 total=m_snapshot.value("totalBytes").toInteger(-1);
    m_writer.item(reportedUrl(m_snapshot.value("value1").toString()),reportedUrl(destination),"Operation",
        total>0?total:-1,state,
        "Whole-operation record; individual file events are unavailable. "+detail,error,"operation",m_snapshot.value("summary").toString().isEmpty()?m_operation:m_snapshot.value("summary").toString());
}
void JobLog::update(const QJsonObject &snapshot){
    if(m_finished)return;
    QJsonObject relevant;for(const auto *key:{"summary","value1","value2","destination","totalBytes","state","error","body"})relevant[key]=snapshot.value(key);
    if(relevant==m_snapshot)return;
    m_snapshot=relevant;const QString state=snapshot.value("state").toString();const int error=snapshot.value("error").toInt();
    if(state=="stopped"){
        const QString detail=error==0?QStringLiteral("The originating job reported successful completion."):
            (error==1?(m_cancelRequested?QStringLiteral("Cancelled by the user."):QStringLiteral("The originating job reported cancellation.")):
                QString("The originating job stopped with error %1. %2").arg(error).arg(snapshot.value("body").toString().left(4096)));
        record(error==0?"Completed":(error==1?"Cancelled":"Failed"),detail,error);
        m_writer.finish(error,error==1?detail:(error?QString("Native job error %1.").arg(error):QString()));m_finished=true;
    }else record(state=="paused"?"Paused":"Running",state=="paused"?"The native job is paused.":"The native job is running.");
}
void JobLog::supersede(){
    if(m_finished)return;
    record("Superseded","The exact source-side per-item log is now attached to this operation.");
    m_writer.finish(0,{});m_finished=true;
}
