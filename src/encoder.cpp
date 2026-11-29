#include "encoder.hpp"
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <windows.h>

namespace lapse {
namespace {
void hidden(QProcess &process) {
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a){a->flags|=CREATE_NO_WINDOW;});
    process.setProcessChannelMode(QProcess::SeparateChannels);
}
QStringList codecOptions(const QString&codec,const RecordOptions&o) {
    QStringList args{"-c:v",codec,"-b:v",QString::number(o.bitrate)+"k","-maxrate",QString::number(o.bitrate*2)+"k",
        "-bufsize",QString::number(o.bitrate*2)+"k","-g",QString::number(o.fps*10),"-bf","0","-pix_fmt","yuv420p"};
    if(codec=="h264_nvenc")args<<"-preset"<<(o.quality=="small"?"p5":"p2")<<"-tune"<<"ll"<<"-rc"<<"vbr"<<"-delay"<<"0"<<"-rc-lookahead"<<"0"<<"-zerolatency"<<"1";
    else if(codec=="h264_qsv")args<<"-preset"<<"veryfast"<<"-look_ahead"<<"0"<<"-async_depth"<<"1";
    else if(codec=="h264_amf")args<<"-quality"<<"speed"<<"-usage"<<"lowlatency";
    else args<<"-preset"<<(o.quality=="small"?"veryfast":"ultrafast")<<"-tune"<<"zerolatency"<<"-threads"<<"2";
    return args;
}
}
LiveEncoder::~LiveEncoder(){if(process&&process->state()!=QProcess::NotRunning){process->closeWriteChannel();if(!process->waitForFinished(3000)){process->kill();process->waitForFinished(1000);}}}
void LiveEncoder::drain(){if(process){tail+=QString::fromUtf8(process->readAllStandardError());if(tail.size()>24000)tail=tail.right(24000);}}
bool LiveEncoder::start(const RecordOptions&o,QSize canvas,const QString&file) {
    video=file;size=canvas;frameCount=0;error.clear();tail.clear();chosen.clear();
    if(!QFileInfo::exists(ffmpeg)){error="缺少编码器程序，请保持应用文件夹完整。";return false;}
    if(QFileInfo::exists(video)){error="输出文件已存在，不能覆盖。";return false;}
    QStringList candidates=o.encoder=="auto"?QStringList{"h264_nvenc","h264_qsv","h264_amf","libx264"}:QStringList{o.encoder};
    for(const QString&codec:candidates) {
        QProcess probe;hidden(probe);
        QStringList args{"-hide_banner","-loglevel","error","-f","lavfi","-i",QString("color=c=black:s=%1x%2:r=%3").arg(size.width()).arg(size.height()).arg(o.fps),"-frames:v","2"};
        args<<codecOptions(codec,o)<<"-f"<<"null"<<"-";
        probe.start(ffmpeg,args);
        if(!probe.waitForStarted(3000))continue;
        if(!probe.waitForFinished(8000)){probe.kill();probe.waitForFinished();continue;}
        if(probe.exitCode()==0){chosen=codec;break;}
        tail+=codec+": "+QString::fromUtf8(probe.readAllStandardError()).right(1000)+"\n";
    }
    if(chosen.isEmpty()){error="所选编码器无法处理当前画布。请选择自动编码，或减小画布尺寸。\n"+tail.right(1200);return false;}
    process=std::make_unique<QProcess>();hidden(*process);
    QStringList args{"-hide_banner","-loglevel","warning","-nostdin","-n","-f","rawvideo","-pixel_format","bgra",
        "-video_size",QString("%1x%2").arg(size.width()).arg(size.height()),"-framerate",QString::number(o.fps),"-probesize","32","-analyzeduration","0","-i","pipe:0","-an"};
    args<<codecOptions(chosen,o)<<"-movflags"<<"+frag_every_frame+empty_moov+default_base_moof"<<"-flush_packets"<<"1"<<"-f"<<"mp4"<<video;
    process->start(ffmpeg,args);
    if(!process->waitForStarted(5000)){error="编码进程无法启动："+process->errorString();return false;}
    return true;
}
bool LiveEncoder::write(const QImage&input) {
    if(!process||process->state()!=QProcess::Running){drain();error="编码进程已退出。\n"+tail.right(1500);return false;}
    QImage image=input.convertToFormat(QImage::Format_ARGB32);
    if(image.size()!=size){error="帧尺寸与录制画布不一致。";return false;}
    const qint64 total=qint64(image.width())*image.height()*4;
    if(image.bytesPerLine()!=image.width()*4){error="不支持的图像行对齐。";return false;}
    if(process->write(reinterpret_cast<const char*>(image.constBits()),total)!=total){drain();error="无法向编码器写入画面。\n"+tail.right(1200);return false;}
    QElapsedTimer timeout;timeout.start();
    while(process->bytesToWrite()>0) {
        if(!process->waitForBytesWritten(250)){drain();if(process->state()!=QProcess::Running||timeout.elapsed()>15000){error="编码器没有及时接收画面，已保留写入的视频。\n"+tail.right(1200);return false;}}
        drain();
    }
    drain();frameCount++;return true;
}
bool LiveEncoder::finish() {
    if(!process)return false;
    process->closeWriteChannel();
    if(!process->waitForFinished(10000)){process->kill();process->waitForFinished(1000);drain();error="编码器未正常关闭，已写入的 MP4 仍保留。";return false;}
    drain();bool ok=process->exitStatus()==QProcess::NormalExit&&process->exitCode()==0&&frameCount>0;
    if(!ok)error=frameCount?"编码未正常完成。\n"+tail.right(1800):"没有采集到有效画面。";
    if(!frameCount&&QFileInfo(video).size()<4096)QFile::remove(video);
    return ok;
}
void LiveEncoder::abortForTest(){if(process){process->kill();process->waitForFinished(2000);drain();}}
}
