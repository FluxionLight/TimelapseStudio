#include "mainwindow.hpp"
#include "capture.hpp"
#include "encoder.hpp"
#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>
#include <QtCore/QTimer>
#include <QtCore/QJsonDocument>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QProcess>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <windows.h>
#include <psapi.h>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <QtCore/QElapsedTimer>

namespace lapse {
static quint64 cpuTime(HANDLE process){FILETIME c,e,k,u;if(!GetProcessTimes(process,&c,&e,&k,&u))return 0;ULARGE_INTEGER kernel{},user{};kernel.LowPart=k.dwLowDateTime;kernel.HighPart=k.dwHighDateTime;user.LowPart=u.dwLowDateTime;user.HighPart=u.dwHighDateTime;return kernel.QuadPart+user.QuadPart;}
int runSelfTests(const QString&folder,QApplication&app) {
    QDir().mkpath(folder);auto target=new QLabel;target->setObjectName("CaptureTestTarget");target->setWindowTitle("时序 · 原生采集测试画面");
    QImage pattern(640,360,QImage::Format_ARGB32);pattern.fill(QColor("#182737"));{QPainter p(&pattern);p.fillRect(20,20,270,140,QColor("#e84545"));p.fillRect(350,20,270,140,QColor("#38cd83"));p.fillRect(20,210,270,130,QColor("#4083ed"));p.fillRect(350,210,270,130,Qt::white);p.setPen(Qt::white);p.drawText(QRect(0,165,640,40),Qt::AlignCenter,"Timelapse Studio / Capture Check");}
    target->setPixmap(QPixmap::fromImage(pattern));target->resize(640,360);target->show();quintptr handle=target->winId();
    ShowWindow(reinterpret_cast<HWND>(handle),SW_SHOWNORMAL);
    auto cover=new QLabel("测试窗口遮挡",nullptr);cover->resize(680,420);cover->setStyleSheet("background:black;color:white;");
    auto thread=std::make_shared<std::thread>();
    QTimer::singleShot(800,&app,[&,thread,target,cover,handle,pattern,folder](){
        *thread=std::thread([&,target,cover,handle,pattern,folder](){
            QJsonObject report{{"passed",false}};QString failure;QJsonArray checks;
            auto check=[&](bool valid,const QString&name){if(!valid)throw std::runtime_error(name.toUtf8().constData());checks.append(name);QFile progress(folder+"/progress.json");if(progress.open(QIODevice::WriteOnly))progress.write(QJsonDocument(QJsonObject{{"checks",checks}}).toJson());};
            try {
                Scene wide;wide.name="宽画布";wide.canvas={1280,720};Source color;color.type="color";color.name="背景色块";color.color="#229c85";color.rect={0,0,1280,720};wide.sources.push_back(color);
                Source text;text.type="text";text.name="时间字幕";text.text="{date} {time}";text.rect={40,40,1100,100};wide.sources.push_back(text);
                Scene portrait=wide;portrait.id=newId();portrait.canvas={720,1280};portrait.name="竖画布";
                check(Scene::from(wide.json()).canvas==QSize(1280,720)&&Scene::from(portrait.json()).canvas==QSize(720,1280),"independent scene canvas roundtrip");
                CaptureManager manager;auto rendered=manager.render(wide);check(rendered.image.size()==wide.canvas,"compositor dimensions");check(rendered.image.pixelColor(600,500).green()>100,"color layer composition");
                auto letterbox=manager.render(portrait,{1280,720});check(letterbox.image.size()==QSize(1280,720)&&letterbox.image.pixelColor(10,360)==QColor(Qt::black)&&letterbox.image.pixelColor(640,360).green()>100,"portrait scene fits the fixed recording canvas without distortion");
                rendered.image.save(folder+"/composition.png");
                Scene window;window.canvas={640,360};Source src;src.type="window";src.name="测试窗口";src.target=QString::number(handle);src.rect={0,0,640,360};window.sources.push_back(src);
                QImage captured;QString windowStatus;
                for(int attempt=0;attempt<65;attempt++){auto frame=manager.render(window);windowStatus=frame.warnings.join("; ");if(!frame.awaitingCapture){captured=frame.image;break;}std::this_thread::sleep_for(std::chrono::milliseconds(100));}
                check(!captured.isNull(),"Windows Graphics Capture window frames: "+windowStatus);
                int red=0,green=0;for(int y=0;y<captured.height();y+=3)for(int x=0;x<captured.width();x+=3){auto c=captured.pixelColor(x,y);if(c.red()>150&&c.green()<120)red++;if(c.green()>140&&c.red()<120)green++;}
                check(red>1000&&green>1000,"captured expected window pixels");captured.save(folder+"/window-capture.png");
                QMetaObject::invokeMethod(&app,[=](){cover->move(target->pos());cover->show();cover->raise();},Qt::BlockingQueuedConnection);
                std::this_thread::sleep_for(std::chrono::milliseconds(500));auto occluded=manager.render(window);red=0;for(int y=0;y<360;y+=4)for(int x=0;x<640;x+=4){auto c=occluded.image.pixelColor(x,y);if(c.red()>150&&c.green()<120)red++;}
                check(red>800,"occluded window capture preserves target rather than foreground window");
                auto displays=screens();check(!displays.empty(),"monitor enumeration");Scene screen;screen.canvas={640,360};Source monitor;monitor.type="screen";monitor.name="屏幕";monitor.target=displays.front().id;monitor.rect={0,0,640,360};screen.sources.push_back(monitor);
                bool screenReady=false;for(int i=0;i<30;i++){auto frame=manager.render(screen);if(!frame.awaitingCapture){screenReady=true;break;}std::this_thread::sleep_for(std::chrono::milliseconds(100));}check(screenReady,"monitor capture frame available");
                auto devices=cameras();report.insert("camera_devices",int(devices.size()));QJsonArray cameraResults;bool anyCamera=false;
                for(const auto&device:devices){Scene camera;camera.canvas={640,360};Source c;c.type="camera";c.name=device.name;c.target=device.id;c.rect={0,0,640,360};camera.sources.push_back(c);bool ready=false;QString status;for(int i=0;i<50;i++){auto f=manager.render(camera);status=f.warnings.join("; ");if(!f.awaitingCapture){ready=true;break;}std::this_thread::sleep_for(std::chrono::milliseconds(100));}cameraResults.append(QJsonObject{{"name",device.name},{"decoded",ready},{"status",status}});anyCamera|=ready;manager.release();}
                report.insert("camera_results",cameraResults);report.insert("camera_frame_verified",anyCamera);if(anyCamera)checks.append("camera frame decoded on demand");
                manager.release();
                RecordOptions options;options.encoder="auto";options.fps=30;options.bitrate=2500;
                LiveEncoder encoder(QCoreApplication::applicationDirPath()+"/tools/ffmpeg.exe");QString output=folder+"/realtime.mp4";check(encoder.start(options,{640,360},output),"encoder start: "+encoder.error);
                report.insert("encoder",encoder.chosen);qint64 sizeDuring=0;
                for(int i=0;i<24;i++){QImage image=pattern.copy();QPainter p(&image);p.setPen(Qt::black);p.setBrush(QColor::fromHsv(i*15,200,220));p.drawRect(300,100,40,120);p.end();check(encoder.write(image),"stream frame "+QString::number(i)+": "+encoder.error);if(i==10)sizeDuring=QFileInfo(output).size();std::this_thread::sleep_for(std::chrono::milliseconds(80));}
                check(sizeDuring>1000,"MP4 bytes flushed while recording, without photo files");QElapsedTimer closeTime;closeTime.start();check(encoder.finish(),"normal encoder close: "+encoder.error);report.insert("stop_milliseconds",double(closeTime.elapsed()));check(closeTime.elapsed()<5000,"stop does not re-encode a photo sequence");
                int benchmarkSeconds=qEnvironmentVariableIntValue("TIMELAPSE_STUDIO_BENCHMARK_SECONDS");
                if(benchmarkSeconds>0){
                    QMetaObject::invokeMethod(&app,[target,pattern](){auto animation=new QTimer(target);QObject::connect(animation,&QTimer::timeout,target,[target,pattern,count=0]()mutable{QImage frame=pattern.copy();QPainter p(&frame);p.setPen(Qt::yellow);p.setFont(QFont("Arial",25));p.drawText(QRect(200,150,250,60),Qt::AlignCenter,QString::number(++count));p.end();target->setPixmap(QPixmap::fromImage(frame));if(count%30==0)target->resize(count%60?800:640,count%60?450:360);});animation->start(100);},Qt::BlockingQueuedConnection);
                    Scene benchmark=window;benchmark.canvas={1920,1080};benchmark.sources[0].rect={0,0,1920,1080};Source caption;caption.type="text";caption.name="动态时间";caption.text="实时写入 {time}";caption.rect={70,900,1700,120};caption.fontSize=62;benchmark.sources.push_back(caption);
                    LiveEncoder live(QCoreApplication::applicationDirPath()+"/tools/ffmpeg.exe");check(live.start(options,{1920,1080},folder+"/benchmark-1080p.mp4"),"1080p benchmark encoder");
                    HANDLE child=OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,DWORD(live.pid()));quint64 before=cpuTime(GetCurrentProcess())+(child?cpuTime(child):0);QElapsedTimer wall;wall.start();qint64 next=0;int count=0;
                    while(wall.elapsed()<benchmarkSeconds*1000){if(wall.elapsed()>=next){auto frame=manager.render(benchmark);if(!frame.awaitingCapture){check(live.write(frame.image),"1080p capture and real-time encode");count++;next=wall.elapsed()+2000;}else next=wall.elapsed()+100;}std::this_thread::sleep_for(std::chrono::milliseconds(20));}
                    quint64 used=cpuTime(GetCurrentProcess())+(child?cpuTime(child):0)-before;double oneCore=used/10000000./(wall.elapsed()/1000.)*100.;report.insert("benchmark_capture_seconds",wall.elapsed()/1000.);report.insert("benchmark_frames",count);report.insert("combined_cpu_percent_one_core",oneCore);report.insert("combined_cpu_percent_system",oneCore/qMax<DWORD>(1,GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
                    PROCESS_MEMORY_COUNTERS childMemory{};if(child){GetProcessMemoryInfo(child,&childMemory,sizeof(childMemory));CloseHandle(child);}report.insert("encoder_peak_working_set_mb",childMemory.PeakWorkingSetSize/1048576.);
                    QElapsedTimer ending;ending.start();check(live.finish(),"1080p benchmark close");report.insert("benchmark_stop_milliseconds",double(ending.elapsed()));report.insert("benchmark_video_bytes",double(QFileInfo(folder+"/benchmark-1080p.mp4").size()));manager.release();
                }
                LiveEncoder interrupted(QCoreApplication::applicationDirPath()+"/tools/ffmpeg.exe");check(interrupted.start(options,{640,360},folder+"/interrupted.mp4"),"fragmented MP4 recovery encoder");for(int i=0;i<8;i++)check(interrupted.write(pattern),"recovery test write");std::this_thread::sleep_for(std::chrono::milliseconds(300));interrupted.abortForTest();
                PROCESS_MEMORY_COUNTERS memory{};GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory));report.insert("peak_working_set_mb",memory.PeakWorkingSetSize/1048576.);
                report.insert("passed",true);
            }catch(const std::exception&e){failure=QString::fromUtf8(e.what());report.insert("error",failure);}catch(...){failure="Unexpected test failure";report.insert("error",failure);}
            report.insert("checks",checks);QFile file(folder+"/self-test.json");if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(report).toJson());
            QMetaObject::invokeMethod(&app,[&,target,cover,failure](){cover->close();target->close();app.exit(failure.isEmpty()?0:1);},Qt::QueuedConnection);
        });
    });
    int result=app.exec();if(thread->joinable())thread->join();delete cover;delete target;return result;
}
}
