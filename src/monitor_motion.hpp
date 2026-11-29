#pragma once
#include <QtWidgets/QWidget>
#include <QtCore/QVariantAnimation>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <cmath>

namespace lapse {
class MonitorMotion {
    enum class Action { None,Park,Return,Archive } action=Action::None;
    QVariantAnimation *animation;QImage frame;bool enabled=true,parked=false,fromDock=false;double progress=0;
    QRectF dock(const QRectF&area)const{return {area.right()-184,area.top()+14,168,104};}
    QRectF folder(const QRectF&area)const{return {area.right()-66,area.top()+20,46,34};}
    static QRectF lerp(QRectF a,QRectF b,double t){return {a.topLeft()+(b.topLeft()-a.topLeft())*t,a.size()+(b.size()-a.size())*t};}
    static void picture(QPainter&p,const QImage&image,QRectF rect,double opacity=1){
        p.save();p.setOpacity(opacity);QPainterPath clip;clip.addRoundedRect(rect,7,7);p.setClipPath(clip);p.fillRect(rect,QColor("#111923"));QSizeF fit=image.size();fit.scale(rect.size(),Qt::KeepAspectRatio);p.drawImage(QRectF(rect.center()-QPointF(fit.width()/2,fit.height()/2),fit),image);p.setClipping(false);p.setPen(QPen(QColor("#70ddc7"),1.5));p.setBrush(Qt::NoBrush);p.drawRoundedRect(rect,7,7);p.restore();
    }
    void start(Action next,QImage image){animation->stop();frame=std::move(image);fromDock=parked||action==Action::Park;action=next;parked=false;progress=0;if(!enabled||frame.isNull()){parked=next==Action::Park;action=Action::None;return;}animation->setDuration(next==Action::Archive?950:480);animation->setStartValue(0.);animation->setEndValue(1.);animation->start();}
public:
    explicit MonitorMotion(QWidget*owner):animation(new QVariantAnimation(owner)){
        animation->setEasingCurve(QEasingCurve::InOutCubic);QObject::connect(animation,&QVariantAnimation::valueChanged,owner,[this,owner](const QVariant&v){progress=v.toDouble();owner->update();});QObject::connect(animation,&QVariantAnimation::finished,owner,[this,owner](){parked=action==Action::Park;action=Action::None;if(!parked)frame=QImage();owner->update();});
    }
    void setEnabled(bool value){enabled=value;}
    void park(QImage image){start(Action::Park,std::move(image));}
    void restore(){if(parked||action==Action::Park)start(Action::Return,frame);}
    void archive(QImage image){start(Action::Archive,std::move(image));}
    void clear(){animation->stop();action=Action::None;parked=false;frame=QImage();}
    bool isParked()const{return parked||action==Action::Park;}
    QImage frozenFrame()const{return frame;}
    bool active()const{return action!=Action::None;}
    bool contains(QPointF point,QRectF area)const{return isParked()&&dock(area).contains(point);}
    void paint(QPainter&p,const QRectF&view,const QRectF&area){
        if(frame.isNull())return;p.save();p.setRenderHint(QPainter::SmoothPixmapTransform);p.setRenderHint(QPainter::Antialiasing);
        auto card=dock(area);if(parked){picture(p,frame,card);p.fillRect(card.adjusted(1,card.height()-24,-1,-1),QColor(19,29,39,230));p.setPen(QColor("#c1eee5"));p.drawText(card.adjusted(8,card.height()-25,-8,-1),Qt::AlignVCenter|Qt::AlignLeft,"Ⅱ  已暂停 · 最后一帧");}
        if(action==Action::Park)picture(p,frame,lerp(view,card,progress));
        else if(action==Action::Return){double alpha=progress>.82?(1.-progress)/.18:1.;picture(p,frame,lerp(card,view,progress),alpha);}
        else if(action==Action::Archive){
            auto target=folder(area);double t=qMin(1.,progress/.82);QRectF destination(target.center()-QPointF(9,6),QSizeF(18,12));auto flying=lerp(fromDock?card:view,destination,t);flying.translate(0,-std::sin(t*3.141592653589793)*qMin(90.,view.height()*.2));
            double folderAlpha=progress<.12?progress/.12:progress>.86?(1.-progress)/.14:1.;p.save();p.setOpacity(folderAlpha);p.setPen(QPen(QColor("#edc777"),2));p.setBrush(QColor("#624b28"));QPainterPath path;path.moveTo(target.left(),target.bottom());path.lineTo(target.left(),target.top()+5);path.lineTo(target.left()+17,target.top()+5);path.lineTo(target.left()+22,target.top()+10);path.lineTo(target.right(),target.top()+10);path.lineTo(target.right(),target.bottom());path.closeSubpath();p.drawPath(path);p.restore();
            if(progress<.88){p.save();p.translate(flying.center());p.rotate(-7*std::sin(t*3.141592653589793));p.translate(-flying.center());picture(p,frame,flying,progress>.78?1-(progress-.78)/.1:1.);p.restore();}
        }p.restore();
    }
};
}
