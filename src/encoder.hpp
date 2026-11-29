#pragma once
#include "model.hpp"
#include <QtCore/QProcess>
#include <QtCore/QElapsedTimer>
#include <QtGui/QImage>
#include <memory>

namespace lapse {
class LiveEncoder {
    std::unique_ptr<QProcess> process;
    QString ffmpeg,tail;
    QSize size;
    qint64 frameCount=0;
    void drain();
public:
    QString chosen,video,error;
    explicit LiveEncoder(QString executable):ffmpeg(std::move(executable)){}
    ~LiveEncoder();
    bool start(const RecordOptions &options,QSize canvas,const QString &file);
    bool write(const QImage &image);
    bool finish();
    qint64 frames()const{return frameCount;}
    qint64 pending()const{return process?process->bytesToWrite():0;}
    qint64 pid()const{return process?process->processId():0;}
    QString diagnostics()const{return tail;}
    void abortForTest();
};
}
