#pragma once
#include "model.hpp"
#include "monitor_motion.hpp"
#include <QtWidgets/QWidget>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <functional>
#include <optional>
#include <cmath>

namespace lapse {
class Canvas final:public QWidget {
    QImage image;
    Scene model;
    QString selected;
    QRectF viewRect;
    QRectF modelRect;
    bool moving=false,resizing=false;
    QPointF startMouse;
    QRectF startRect;
    double startAngle=0;
    MonitorMotion motion{this};quint64 frameSerial=0;
    std::optional<double> guideX,guideY;
    struct Snap {double delta=0;std::optional<double> guide;};
    Snap snap(const std::vector<double>&edges,bool horizontal)const {
        const double extent=horizontal?model.canvas.width():model.canvas.height();
        const double preview=horizontal?modelRect.width():modelRect.height();
        double best=8.*extent/qMax(1.,preview);Snap result;
        std::vector<double> targets{0.,extent/2.,extent};
        for(const auto&s:model.sources)if(s.visible&&s.id!=selected){auto bounds=sourceBounds(s);if(horizontal){targets.push_back(bounds.left());targets.push_back(bounds.center().x());targets.push_back(bounds.right());}else{targets.push_back(bounds.top());targets.push_back(bounds.center().y());targets.push_back(bounds.bottom());}}
        for(double target:targets)for(double edge:edges){double delta=target-edge;if(std::abs(delta)<best){best=std::abs(delta);result={delta,target};}}
        return result;
    }
    Source*source(){for(auto&s:model.sources)if(s.id==selected)return &s;return nullptr;}
    QPointF toCanvas(QPointF p)const{return {(p.x()-modelRect.x())/modelRect.width()*model.canvas.width(),(p.y()-modelRect.y())/modelRect.height()*model.canvas.height()};}
    QPointF toPreview(QPointF p)const{return {modelRect.x()+p.x()/model.canvas.width()*modelRect.width(),modelRect.y()+p.y()/model.canvas.height()*modelRect.height()};}
public:
    std::function<void(QString)> selectionChanged;
    std::function<void(QString,QRectF,bool)> transformed;
    explicit Canvas(QWidget*p=nullptr):QWidget(p){setMinimumSize(420,280);setFocusPolicy(Qt::StrongFocus);setMouseTracking(true);}
    void setModel(const Scene&s,const QString&id){if(s.id!=model.id)image=QImage();model=s;selected=id;update();}
    void setFrame(QImage frame){image=std::move(frame);frameSerial++;update();}
    QImage currentFrame()const{return image;}
    quint64 previewFrameCount()const{return frameSerial;}
    void setAnimations(bool enabled){motion.setEnabled(enabled);}
    void parkFrame(QImage frame){motion.park(std::move(frame));update();}
    void restoreFrame(){motion.restore();update();}
    void archiveFrame(QImage frame){motion.archive(std::move(frame));update();}
    void clearSnapshot(){motion.clear();update();}
    bool snapshotParked()const{return motion.isParked();}
    QImage pausedFrame()const{return motion.frozenFrame();}
    bool animationActive()const{return motion.active();}
protected:
    void paintEvent(QPaintEvent*)override {
        QPainter p(this);p.fillRect(rect(),QColor("#111720"));p.setRenderHint(QPainter::SmoothPixmapTransform);
        QSizeF size=image.isNull()?QSizeF(model.canvas):QSizeF(image.size());size.scale(QSizeF(qMax(1,width()-48),qMax(1,height()-64)),Qt::KeepAspectRatio);
        viewRect=QRectF(QPointF((width()-size.width())/2,(height()-size.height())/2),size);
        QSizeF content=model.canvas;content.scale(viewRect.size(),Qt::KeepAspectRatio);modelRect=QRectF(viewRect.center()-QPointF(content.width()/2,content.height()/2),content);
        p.fillRect(viewRect,model.background);
        if(!image.isNull())p.drawImage(viewRect,image);
        p.setPen(QColor("#3b475a"));p.drawRect(viewRect);
        if(moving){p.save();p.setClipRect(viewRect);p.setPen(QPen(QColor("#f3c777"),1,Qt::DashLine));if(guideX){double x=modelRect.x()+*guideX/model.canvas.width()*modelRect.width();p.drawLine(QPointF(x,modelRect.top()),QPointF(x,modelRect.bottom()));}if(guideY){double y=modelRect.y()+*guideY/model.canvas.height()*modelRect.height();p.drawLine(QPointF(modelRect.left(),y),QPointF(modelRect.right(),y));}p.restore();}
        if(auto s=source()) {
            QPolygonF polygon;for(auto point:sourcePolygon(*s))polygon<<toPreview(point);
            p.setPen(QPen(s->locked?QColor("#7c8797"):QColor("#55d6c4"),2));p.setBrush(Qt::NoBrush);p.drawPolygon(polygon);
            if(!s->locked){QPointF corner=toPreview(sourcePlacement(*s).map(s->rect.bottomRight()));p.setBrush(QColor("#55d6c4"));p.drawRect(QRectF(corner-QPointF(5,5),QSizeF(10,10)));}
        }
        p.setPen(QColor("#7e8da2"));p.drawText(QRect(16,height()-24,width()-32,20),Qt::AlignCenter,QString("%1 × %2   ·   自动吸附 · Alt 自由拖动 · Shift 保持比例").arg(model.canvas.width()).arg(model.canvas.height()));
        motion.paint(p,viewRect,rect());
    }
    void mousePressEvent(QMouseEvent*e)override {
        if(e->button()!=Qt::LeftButton)return;
        if(motion.contains(e->position(),rect()))return;
        const QPointF position=toCanvas(e->position());
        if(auto s=source()) {
            QPointF corner=toPreview(sourcePlacement(*s).map(s->rect.bottomRight()));
            if(!s->locked&&QLineF(corner,e->position()).length()<14){moving=true;resizing=true;startMouse=position;startRect=s->rect;startAngle=s->rotation;return;}
        }
        if(!viewRect.contains(e->position()))return;
        QString hit;
        for(auto it=model.sources.rbegin();it!=model.sources.rend();++it)if(it->visible&&it->rect.contains(sourcePlacement(*it).inverted().map(position))){hit=it->id;break;}
        selected=hit;if(selectionChanged)selectionChanged(hit);
        if(auto s=source();s&&!s->locked){moving=true;resizing=false;startMouse=position;startRect=s->rect;startAngle=s->rotation;}
        update();
    }
    void mouseMoveEvent(QMouseEvent*e)override {
        if(!moving)return;
        auto s=source();if(!s)return;QPointF delta=toCanvas(e->position())-startMouse;
        guideX.reset();guideY.reset();const bool free=e->modifiers()&Qt::AltModifier;
        if(resizing){
            QTransform turn;turn.rotate(startAngle);auto inverse=turn.inverted();QPointF local=inverse.map(delta);double w=qMax(8.,startRect.width()+local.x()),h=qMax(8.,startRect.height()+local.y());const bool aspect=e->modifiers()&Qt::ShiftModifier;double ratio=startRect.width()/startRect.height();if(aspect){w=qMax(w,8.*ratio);h=w/ratio;}
            Source initial=*s;initial.rect=startRect;initial.rotation=startAngle;QPointF anchor=sourcePlacement(initial).map(startRect.topLeft());
            if(!free){auto corner=anchor+turn.map(QPointF(w,h));auto x=snap({corner.x()},true),y=snap({corner.y()},false);
                if(aspect){auto direction=turn.map(QPointF(1.,1./ratio));std::optional<double> wx,wy;if(x.guide&&std::abs(direction.x())>1e-8)wx=w+x.delta/direction.x();if(y.guide&&std::abs(direction.y())>1e-8)wy=w+y.delta/direction.y();if(wx&&(*wx<8||*wx/ratio<8))wx.reset();if(wy&&(*wy<8||*wy/ratio<8))wy.reset();double dx=std::abs(x.delta)*modelRect.width()/model.canvas.width(),dy=std::abs(y.delta)*modelRect.height()/model.canvas.height();if(wx&&(!wy||dx<=dy)){w=*wx;h=w/ratio;guideX=x.guide;}else if(wy){w=*wy;h=w/ratio;guideY=y.guide;}}
                else {auto adjustment=inverse.map(QPointF(x.delta,y.delta));if(w+adjustment.x()>=8&&h+adjustment.y()>=8){w+=adjustment.x();h+=adjustment.y();guideX=x.guide;guideY=y.guide;}}
            }
            QPointF center=anchor+turn.map(QPointF(w/2,h/2));s->rect=QRectF(center-QPointF(w/2,h/2),QSizeF(w,h));
        }else {QRectF r=startRect.translated(delta);if(!free){Source moved=*s;moved.rect=r;auto bounds=sourceBounds(moved);auto x=snap({bounds.left(),bounds.center().x(),bounds.right()},true),y=snap({bounds.top(),bounds.center().y(),bounds.bottom()},false);r.translate(x.delta,y.delta);guideX=x.guide;guideY=y.guide;}s->rect=r;}
        if(transformed)transformed(s->id,s->rect,false);update();
    }
    void mouseReleaseEvent(QMouseEvent*)override {if(moving){moving=false;guideX.reset();guideY.reset();if(auto s=source();s&&transformed)transformed(s->id,s->rect,true);update();}}
};
}
