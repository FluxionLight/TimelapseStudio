#pragma once
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QRectF>
#include <QtCore/QUuid>
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtGui/QTransform>
#include <QtGui/QPolygonF>
#include <vector>

namespace lapse {
inline QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
struct Source {
    QString id=newId(), type="screen", name, target, title, process;
    QRectF rect{0,0,1280,720};
    int cropLeft=0,cropTop=0,cropRight=0,cropBottom=0;
    bool visible=true,locked=false,cursor=true,autoSize=false;
    double opacity=1,rotation=0;
    bool mirrorX=false,mirrorY=false;
    QString fit="contain",text="字幕",font="Microsoft YaHei",color="#ffffff",file;
    int fontSize=48;
    bool bold=false;
    QJsonObject json() const {
        return {{"id",id},{"type",type},{"name",name},{"target",target},{"title",title},{"process",process},
            {"x",rect.x()},{"y",rect.y()},{"w",rect.width()},{"h",rect.height()},
            {"cropLeft",cropLeft},{"cropTop",cropTop},{"cropRight",cropRight},{"cropBottom",cropBottom},
            {"visible",visible},{"locked",locked},{"cursor",cursor},{"autoSize",autoSize},{"opacity",opacity},{"fit",fit},
            {"rotation",rotation},{"mirrorX",mirrorX},{"mirrorY",mirrorY},
            {"text",text},{"font",font},{"color",color},{"file",file},{"fontSize",fontSize},{"bold",bold}};
    }
    static Source from(const QJsonObject &o) {
        Source s; s.id=o.value("id").toString(newId()); s.type=o.value("type").toString("screen");
        s.name=o.value("name").toString(); s.target=o.value("target").toString(); s.title=o.value("title").toString();
        s.process=o.value("process").toString();
        s.rect={o.value("x").toDouble(),o.value("y").toDouble(),qMax(8.,o.value("w").toDouble(1280)),qMax(8.,o.value("h").toDouble(720))};
        s.cropLeft=qMax(0,o.value("cropLeft").toInt()); s.cropTop=qMax(0,o.value("cropTop").toInt());
        s.cropRight=qMax(0,o.value("cropRight").toInt()); s.cropBottom=qMax(0,o.value("cropBottom").toInt());
        s.autoSize=o.value("autoSize").toBool(); s.visible=o.value("visible").toBool(true); s.locked=o.value("locked").toBool(); s.cursor=o.value("cursor").toBool(true);
        s.rotation=qBound(-360.,o.value("rotation").toDouble(),360.);s.mirrorX=o.value("mirrorX").toBool();s.mirrorY=o.value("mirrorY").toBool();
        s.opacity=qBound(0.,o.value("opacity").toDouble(1),1.); s.fit=o.value("fit").toString("contain");
        s.text=o.value("text").toString("字幕"); s.font=o.value("font").toString("Microsoft YaHei");
        s.fontSize=qBound(8,o.value("fontSize").toInt(48),512); s.bold=o.value("bold").toBool();
        s.color=o.value("color").toString("#ffffff"); s.file=o.value("file").toString(); return s;
    }
};
// Placement rotates the frame; mirroring affects its pixels without swapping editor handles.
inline QTransform sourcePlacement(const Source&s){QTransform t;auto c=s.rect.center();t.translate(c.x(),c.y());t.rotate(s.rotation);t.translate(-c.x(),-c.y());return t;}
inline QTransform sourceTransform(const Source&s){QTransform t;auto c=s.rect.center();t.translate(c.x(),c.y());t.rotate(s.rotation);t.scale(s.mirrorX?-1.:1.,s.mirrorY?-1.:1.);t.translate(-c.x(),-c.y());return t;}
inline QPolygonF sourcePolygon(const Source&s){return sourcePlacement(s).map(QPolygonF(s.rect));}
inline QRectF sourceBounds(const Source&s){return sourcePolygon(s).boundingRect();}
inline QRectF fitRotatedRect(const QRectF&rect,double angle,const QRectF&space){Source s;s.rect=rect;s.rotation=angle;auto bounds=sourceBounds(s);double scale=qMin(space.width()/bounds.width(),space.height()/bounds.height());QSizeF size=rect.size()*scale;return {space.center()-QPointF(size.width()/2,size.height()/2),size};}
struct Scene {
    QString id=newId(),name="桌面延时";
    QSize canvas{1920,1080};
    QColor background{"#10131a"};
    std::vector<Source> sources;
    QJsonObject json() const {
        QJsonArray list; for(const auto &s:sources) list.append(s.json());
        return {{"id",id},{"name",name},{"width",canvas.width()},{"height",canvas.height()},
                {"background",background.name(QColor::HexArgb)},{"sources",list}};
    }
    static Scene from(const QJsonObject &o) {
        Scene s; s.id=o.value("id").toString(newId()); s.name=o.value("name").toString("未命名场景");
        s.canvas={qBound(160,o.value("width").toInt(1920),8192),qBound(90,o.value("height").toInt(1080),8192)};
        if(qint64(s.canvas.width())*s.canvas.height()>36000000) s.canvas={3840,2160};
        s.background=QColor(o.value("background").toString("#10131a"));
        for(auto v:o.value("sources").toArray()) if(s.sources.size()<32) s.sources.push_back(Source::from(v.toObject()));
        return s;
    }
};
struct PrivateWindow {
    QString target,title,process;quint32 pid=0;bool allWindows=true;
    QJsonObject json()const{return {{"target",target},{"title",title},{"process",process},{"pid",double(pid)},{"allWindows",allWindows}};}
    static PrivateWindow from(const QJsonObject&o){return {o.value("target").toString(),o.value("title").toString(),o.value("process").toString(),quint32(o.value("pid").toDouble()),o.value("allWindows").toBool(true)};}
};
struct PrivacyOptions {
    bool enabled=true;QString color="#10131a";std::vector<PrivateWindow> windows;
    bool active()const{return enabled&&!windows.empty();}
    QJsonObject json()const{QJsonArray list;for(const auto&w:windows)list.append(w.json());return {{"enabled",enabled},{"color",color},{"windows",list}};}
    static PrivacyOptions from(const QJsonObject&o){PrivacyOptions p;p.enabled=o.value("enabled").toBool(true);QColor color(o.value("color").toString("#10131a"));p.color=color.isValid()?color.name():"#10131a";for(auto w:o.value("windows").toArray())if(p.windows.size()<64)p.windows.push_back(PrivateWindow::from(w.toObject()));return p;}
};
struct RecordOptions {
    PrivacyOptions privacy;
    QString output,encoder="auto",quality="balanced";
    double interval=5,maxMinutes=0;
    int fps=30,bitrate=12000,maxFrames=0;
    bool preview=true,animations=true,autoRywd=true;
    int previewFps=24;
    QJsonObject json() const { return {{"output",output},{"encoder",encoder},{"quality",quality},{"interval",interval},
        {"fps",fps},{"bitrate",bitrate},{"maxMinutes",maxMinutes},{"maxFrames",maxFrames},{"preview",preview},{"privacy",privacy.json()},{"previewFps",previewFps},{"animations",animations},{"autoRywd",autoRywd}}; }
    static RecordOptions from(const QJsonObject&o) {
        RecordOptions r;r.privacy=PrivacyOptions::from(o.value("privacy").toObject()); r.output=o.value("output").toString(); r.encoder=o.value("encoder").toString("auto");
        r.quality=o.value("quality").toString("balanced"); r.interval=qBound(0.5,o.value("interval").toDouble(5),86400.);
        r.fps=qBound(1,o.value("fps").toInt(30),120); r.bitrate=qBound(100,o.value("bitrate").toInt(12000),200000);
        r.maxMinutes=qMax(0.,o.value("maxMinutes").toDouble()); r.maxFrames=qMax(0,o.value("maxFrames").toInt());
        r.preview=o.value("preview").toBool(true);r.previewFps=qBound(5,o.value("previewFps").toInt(24),60);r.animations=o.value("animations").toBool(true);r.autoRywd=o.value("autoRywd").toBool(true);return r;
    }
};
inline QString typeName(const QString &t) {
    if(t=="screen")return "屏幕"; if(t=="window")return "应用窗口"; if(t=="camera")return "摄像头";
    if(t=="text")return "字幕 / 时间"; if(t=="image")return "图片"; return "色块";
}
}
