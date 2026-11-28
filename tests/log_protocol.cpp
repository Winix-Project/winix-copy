// SPDX-License-Identifier: GPL-3.0-or-later
#include "logprotocol.h"
#include <QtTest>

using namespace WinixCopyLog::Protocol;
class ProtocolTests : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void sizeMatchesUnicodeWireEncoding() {
        Event event{.type=Result,.source=QString::fromUtf8("file:///العربية/📁"),
            .destination="file:///target",.kind="File",.state="Completed",.detail="{}",.ticket=1};
        QByteArray bytes;QDataStream stream(&bytes,QIODevice::WriteOnly);
        stream.setVersion(QDataStream::Qt_6_0);stream<<event;
        QCOMPARE(encodedSize(event),bytes.size());
        const auto data=batch({event});QCOMPARE(data.size(),bytes.size()+9);
        QDataStream input(data);input.setVersion(QDataStream::Qt_6_0);
        quint32 size=0,count=0;quint8 kind=255;Event decoded;
        input>>size>>kind>>count>>decoded;
        QCOMPARE(size,quint32(data.size()-4));QCOMPARE(kind,quint8(Batch));QCOMPARE(count,quint32(1));
        QCOMPARE(decoded.source,event.source);QCOMPARE(input.status(),QDataStream::Ok);QVERIFY(input.atEnd());
    }
    void boundsBeforeSerialization() {
        QVERIFY(batch({}).isEmpty());
        std::deque<Event> many(1025);QVERIFY(batch(many).isEmpty());
        Event huge;huge.detail=QString(maxFrame/2,QLatin1Char('x'));
        QVERIFY(batch({huge}).isEmpty());
    }
    void malformedEventIsRejected() {
        Event event;
        QByteArray invalid(1,char(255));QDataStream badType(invalid);badType>>event;
        QVERIFY(badType.status()!=QDataStream::Ok);
        QByteArray truncated;QDataStream out(&truncated,QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_6_0);out<<quint8(Item)<<quint32(0x7ffffffe);
        QDataStream badLength(truncated);badLength.setVersion(QDataStream::Qt_6_0);badLength>>event;
        QVERIFY(badLength.status()!=QDataStream::Ok);
    }
};
QTEST_GUILESS_MAIN(ProtocolTests)
#include "log_protocol.moc"
