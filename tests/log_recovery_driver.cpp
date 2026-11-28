// SPDX-License-Identifier: GPL-3.0-or-later
// Tiny publisher controlled by the fault tests. It never performs file copies.
#include "operationlog.h"
#include "logoutbox.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <cstdio>
#include <iostream>
#include <unistd.h>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    WinixCopyLog::Writer writer("Copy");
    auto report=[&](bool ok){
        auto result=WinixCopyLog::Recovery::status(writer.path());
        result["ok"]=ok;result["path"]=writer.path();result["box"]=WinixCopyLog::Recovery::path(writer.path());result["error"]=writer.error();
        std::puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData());std::fflush(stdout);
    };
    report(writer.error().isEmpty());
    for(std::string line;std::getline(std::cin,line);){
        const auto command=QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
        const auto kind=command.value("command").toString();
        if(kind=="events"){
            const int first=command.value("first").toInt(),count=command.value("count").toInt(1);
            for(int i=first;i<first+count;++i)writer.item(QString("file:///fixture/file-%1").arg(i),QString("file:///target/file-%1").arg(i),"File",1,command.value("state").toString("Completed"));
            report(true);
        }else if(kind=="flush")report(writer.flush());
        else if(kind=="finish"){writer.finish(0,{});report(true);return 0;}
        else if(kind=="crash")::_exit(77);
        else report(true);
    }
    return 0;
}
