#pragma once
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QSaveFile>
#include <QtCore/QUuid>

namespace lapse {
class RywdBridge {
    static QString local(){return QCoreApplication::applicationDirPath()+"/data/rywd-outbox";}
    static bool validId(const QString&id){return !QUuid(id).isNull();}
    static bool write(const QString&path,const QJsonObject&job){QDir().mkpath(QFileInfo(path).absolutePath());QSaveFile out(path);if(!out.open(QIODevice::WriteOnly))return false;if(out.write(QJsonDocument(job).toJson())<0)return false;return out.commit();}
public:
    static QString inbox(){auto custom=qEnvironmentVariable("RYWD_TIMELAPSE_INBOX");if(!custom.isEmpty())return custom;return QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath("Rywd/TimelapseInbox");}
    static bool linked(const QString&id){if(!validId(id))return false;QFile file(QDir(inbox()).filePath("receipts/"+id+".json"));return file.open(QIODevice::ReadOnly)&&QJsonDocument::fromJson(file.readAll()).object().value("status").toString()=="linked";}
    static bool enqueue(const QString&file,const QString&id,const QDateTime&started,QString&error){
        if(!validId(id)||!QFileInfo(file).isFile()||QFileInfo(file).size()<=0){error="视频尚未完整保存，暂未关联 Rywd";return false;}
        QJsonObject job{{"format","rywd.timelapse.v1"},{"id",id},{"date",started.date().toString(Qt::ISODate)},{"name",QFileInfo(file).fileName().left(255)},{"path",QFileInfo(file).absoluteFilePath()},{"bytes",double(QFileInfo(file).size())}};
        if(!write(QDir(local()).filePath(id+".json"),job)){error="无法保存 Rywd 关联队列";return false;}
        if(!linked(id)&&!write(QDir(inbox()).filePath(id+".json"),job))error="视频已保存，Rywd 关联会自动重试";
        return true;
    }
    static int retry(){
        int pending=0,attempts=0;for(const auto&name:QDir(local()).entryList({"*.json"},QDir::Files)){auto id=QFileInfo(name).completeBaseName();if(!validId(id))continue;auto path=QDir(local()).filePath(name);if(linked(id)){QFile::remove(path);continue;}pending++;auto destination=QDir(inbox()).filePath(name);if(QFileInfo::exists(destination)||attempts>=20)continue;QFile file(path);if(!file.open(QIODevice::ReadOnly))continue;auto job=QJsonDocument::fromJson(file.readAll()).object();if(job.value("id").toString()!=id)continue;attempts++;write(destination,job);}return pending;
    }
};
}
