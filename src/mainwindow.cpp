#include "mainwindow.hpp"
#include "capture.hpp"
#include "encoder.hpp"
#include "rywd_bridge.hpp"
#include <QtWidgets/QApplication>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QFontComboBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QSplitter>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QMenu>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QColorDialog>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QStatusBar>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QStandardPaths>
#include <QtGui/QDesktopServices>
#include <QtGui/QCloseEvent>
#include <QtGui/QImageReader>
#include <QtGui/QFontMetrics>
#include <QtGui/QScreen>
#include <QtCore/QUrl>
#include <QtCore/QSignalBlocker>
#include <windows.h>
#include <psapi.h>
#include <cmath>
#include <optional>
#include <algorithm>

namespace lapse {
namespace {
QString appRoot(){return QCoreApplication::applicationDirPath();}
QString encoderPath(){return appRoot()+"/tools/ffmpeg.exe";}
QImage monitorImage(const QImage&image){return image.width()>1280||image.height()>800?image.scaled(1280,800,Qt::KeepAspectRatio,Qt::SmoothTransformation):image;}
QLabel *heading(const QString&text,QWidget*parent){auto l=new QLabel(text,parent);l->setObjectName("heading");return l;}
QPushButton *button(const QString&text,QWidget*parent,std::function<void()>fn){auto b=new QPushButton(text,parent);QObject::connect(b,&QPushButton::clicked,parent,std::move(fn));return b;}
QSpinBox *spin(int min,int max,QWidget*parent){auto s=new QSpinBox(parent);s->setRange(min,max);s->setButtonSymbols(QAbstractSpinBox::PlusMinus);return s;}
QString codecLabel(const QString &id){if(id=="h264_nvenc")return "NVIDIA 硬件编码";if(id=="h264_qsv")return "Intel 硬件编码";if(id=="h264_amf")return "AMD 硬件编码";return "低负载软件编码";}
QString safeName(QString name){for(auto ch:QString("\\/:*?\"<>|"))name.replace(ch,'_');return name.left(40);}
std::optional<Device> chooseDevice(QWidget*parent,const QString&type) {
    QDialog dialog(parent);dialog.setWindowTitle("选择"+typeName(type));dialog.resize(620,420);
    auto layout=new QVBoxLayout(&dialog);auto hint=new QLabel(type=="window"?"选择需要采集的应用窗口。窗口可以被遮挡，但最小化后通常只能保留上一帧。":type=="camera"?"摄像头可能被其他应用占用；如无法连接，请先在其他应用中释放该设备。":"选择需要采集的屏幕。",&dialog);hint->setWordWrap(true);layout->addWidget(hint);
    auto list=new QListWidget(&dialog);layout->addWidget(list,1);std::vector<Device> choices;
    auto refresh=[&](){choices=type=="screen"?screens():type=="window"?windows():cameras();list->clear();for(const auto&d:choices){auto item=new QListWidgetItem(d.name,list);item->setToolTip(d.process.isEmpty()?d.id:QFileInfo(d.process).fileName());}if(!choices.empty())list->setCurrentRow(0);};refresh();
    auto bottom=new QHBoxLayout;bottom->addWidget(button("刷新列表",&dialog,refresh));bottom->addStretch();auto box=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);bottom->addWidget(box);layout->addLayout(bottom);
    box->button(QDialogButtonBox::Ok)->setText("添加来源");box->button(QDialogButtonBox::Cancel)->setText("取消");
    QObject::connect(box,&QDialogButtonBox::accepted,&dialog,[&](){if(list->currentRow()>=0)dialog.accept();});QObject::connect(box,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(list,&QListWidget::itemDoubleClicked,&dialog,[&](){dialog.accept();});
    if(dialog.exec()==QDialog::Accepted&&list->currentRow()>=0&&size_t(list->currentRow())<choices.size())return choices[size_t(list->currentRow())];return {};
}
}
class RenderWorker final:public QObject {
    std::unique_ptr<CaptureManager> capture;
public:
    std::unique_ptr<LiveEncoder> encoder;
    void ensure(){if(!capture)capture=std::make_unique<CaptureManager>();}
    Rendered render(const Scene&s,QSize size={},const PrivacyOptions&privacy={},QSize previewLimit={}){ensure();return capture->render(s,size,privacy,previewLimit);}
    void release(){if(capture)capture->release();}
    void shutdown(){encoder.reset();capture.reset();}
};
MainWindow::MainWindow(QWidget*parent,QString testingFolder):QMainWindow(parent) {
    setObjectName("TimelapseStudioMain");resize(1380,860);setMinimumSize(1060,680);
    projectPath=appRoot()+"/data/project.json";QDir().mkpath(appRoot()+"/data");
    QFile stateFile(appRoot()+"/data/state.json");if(testingFolder.isEmpty()&&stateFile.open(QIODevice::ReadOnly)){auto state=QJsonDocument::fromJson(stateFile.readAll()).object();auto last=state.value("last_project").toString();if(QFileInfo::exists(last))projectPath=last;}
    if(!testingFolder.isEmpty()){testProject=true;QDir().mkpath(testingFolder);projectPath=testingFolder+"/test-project.json";}
    options.output=QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)+"/时序摄影";
    QFile saved(projectPath);if(saved.open(QIODevice::ReadOnly))load(QJsonDocument::fromJson(saved.readAll()).object());
    if(!testProject){QFile protection(appRoot()+"/data/privacy.json");if(protection.open(QIODevice::ReadOnly))options.privacy=PrivacyOptions::from(QJsonDocument::fromJson(protection.readAll()).object());}
    if(scenes.empty()) {
        Scene first;auto devices=screens();if(!devices.empty()){Source s;s.name=devices.front().name;s.target=devices.front().id;s.rect=QRectF(QPointF(),first.canvas);first.sources.push_back(s);}scenes.push_back(first);
        Scene portrait;portrait.name="竖屏布局";portrait.canvas={1080,1920};scenes.push_back(portrait);
    }
    worker=new RenderWorker;worker->moveToThread(&thread);thread.start();uptime.start();
    buildUi();rebuildLists();selectScene(qBound(0,current,int(scenes.size())-1));
    saveTimer.setSingleShot(true);saveTimer.setInterval(700);connect(&saveTimer,&QTimer::timeout,this,[this](){saveProject();});
    canvas->setAnimations(options.animations);
    bridgeTimer.setInterval(3000);connect(&bridgeTimer,&QTimer::timeout,this,[this](){updateBridge();});bridgeTimer.start();updateBridge();
    tick.setInterval(16);connect(&tick,&QTimer::timeout,this,[this](){onTick();});tick.start();
    updateControls();
}
MainWindow::~MainWindow(){tick.stop();saveTimer.stop();if(worker){QMetaObject::invokeMethod(worker,[this](){worker->shutdown();},Qt::BlockingQueuedConnection);QMetaObject::invokeMethod(worker,&QObject::deleteLater,Qt::QueuedConnection);}thread.quit();thread.wait(5000);}
Source *MainWindow::source(){if(scenes.empty())return nullptr;for(auto&s:scene().sources)if(s.id==selected)return &s;return nullptr;}
void MainWindow::buildUi() {
    auto file=menuBar()->addMenu("文件");file->addAction("打开项目…",this,[this](){openProject();},QKeySequence::Open);
    file->addAction("保存项目",this,[this](){saveProject();},QKeySequence::Save);file->addAction("另存为…",this,[this](){saveProject(true);});
    file->addSeparator();file->addAction("导入 OBS 场景…",this,[this](){importObs();});file->addSeparator();file->addAction("退出",this,&QWidget::close);
    auto sceneMenu=menuBar()->addMenu("场景");sceneMenu->addAction("新建场景…",this,[this](){addScene();});sceneMenu->addAction("复制当前场景",this,[this](){duplicateScene();});
    auto help=menuBar()->addMenu("帮助");help->addAction("使用说明",this,[this](){QDesktopServices::openUrl(QUrl::fromLocalFile(appRoot()+"/使用说明.md"));});
    help->addAction("关于时序",this,[this](){QMessageBox::about(this,"时序 · 延时摄影","时序 0.2.0\n独立场景画布 · Windows 原生采集 · 边拍边编码\n\n支持屏幕、应用窗口、摄像头、文字和图片。\n当前输出无声 H.264 / MP4，不包含 OBS 的浏览器源、音频、插件和滤镜系统。");});
    auto root=new QWidget(this);setCentralWidget(root);auto outer=new QVBoxLayout(root);outer->setContentsMargins(16,12,16,12);outer->setSpacing(12);
    auto top=new QHBoxLayout;auto brand=new QLabel("时序",root);brand->setObjectName("brand");top->addWidget(brand);auto subtitle=new QLabel("把漫长的过程，留在一段视频里",root);subtitle->setObjectName("muted");top->addWidget(subtitle);top->addStretch();encoderBadge=new QLabel("边拍边保存 · 无临时照片",root);encoderBadge->setObjectName("badge");top->addWidget(encoderBadge);privacyButton=button("屏幕隐私",root,[this](){privacySettings();});top->addWidget(privacyButton);top->addWidget(button("拍摄设置",root,[this](){settings();}));outer->addLayout(top);
    auto split=new QSplitter(root);outer->addWidget(split,1);
    auto left=new QWidget(split);auto leftLayout=new QVBoxLayout(left);leftLayout->setContentsMargins(0,0,10,0);
    auto sceneHead=new QHBoxLayout;sceneHead->addWidget(heading("场景预设",left));sceneHead->addStretch();sceneHead->addWidget(button("＋",left,[this](){addScene();}));sceneHead->addWidget(button("复制",left,[this](){duplicateScene();}));leftLayout->addLayout(sceneHead);
    sceneList=new QListWidget(left);sceneList->setObjectName("sceneList");sceneList->setMinimumHeight(130);leftLayout->addWidget(sceneList,2);
    connect(sceneList,&QListWidget::currentRowChanged,this,[this](int i){if(!refreshing&&i>=0)selectScene(i);});
    connect(sceneList,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem*){bool ok=false;QString n=QInputDialog::getText(this,"重命名场景","场景名称",QLineEdit::Normal,scene().name,&ok);if(ok&&!n.trimmed().isEmpty()){scene().name=n.trimmed();changed();rebuildLists();}});
    auto sceneButtons=new QHBoxLayout;sceneButtons->addWidget(button("删除场景",left,[this](){removeScene();}));sceneButtons->addStretch();leftLayout->addLayout(sceneButtons);
    auto sourceHead=new QHBoxLayout;sourceHead->addWidget(heading("来源图层",left));sourceHead->addStretch();auto add=button("＋ 添加",left,[](){});auto addMenu=new QMenu(add);
    for(const auto&type:QStringList{"screen","window","camera","text","image","color"})addMenu->addAction(typeName(type),this,[this,type](){addSource(type);});add->setMenu(addMenu);sourceHead->addWidget(add);leftLayout->addLayout(sourceHead);
    sourceList=new QListWidget(left);sourceList->setObjectName("sourceList");leftLayout->addWidget(sourceList,3);
    connect(sourceList,&QListWidget::currentItemChanged,this,[this](QListWidgetItem *item,QListWidgetItem*){if(!refreshing)selectSource(item?item->data(Qt::UserRole).toString():QString());});
    connect(sourceList,&QListWidget::itemChanged,this,[this](QListWidgetItem *item){if(refreshing)return;for(auto&s:scene().sources)if(s.id==item->data(Qt::UserRole).toString())s.visible=item->checkState()==Qt::Checked;changed();});
    auto layers=new QHBoxLayout;layers->addWidget(button("上移",left,[this](){moveSource(1);}));layers->addWidget(button("下移",left,[this](){moveSource(-1);}));layers->addWidget(button("删除",left,[this](){removeSource();}));leftLayout->addLayout(layers);
    auto leftNote=new QLabel("图层列表上方的内容显示在最前面。\n双击场景名称可重命名。",left);leftNote->setObjectName("muted");leftNote->setWordWrap(true);leftLayout->addWidget(leftNote);
    auto middle=new QWidget(split);auto mid=new QVBoxLayout(middle);mid->setContentsMargins(4,0,4,0);auto titleRow=new QHBoxLayout;sceneHint=new QLabel(middle);sceneHint->setObjectName("heading");titleRow->addWidget(sceneHint);titleRow->addStretch();bridgeStatus=new QLabel(middle);bridgeStatus->setObjectName("muted");titleRow->addWidget(bridgeStatus);mid->addLayout(titleRow);
    canvas=new Canvas(middle);canvas->setObjectName("sceneCanvas");mid->addWidget(canvas,1);
    canvas->selectionChanged=[this](QString id){selectSource(id);};canvas->transformed=[this](QString id,QRectF r,bool commit){for(auto&s:scene().sources)if(s.id==id){s.rect=r;s.autoSize=false;}refreshProperties();changed(commit);};
    warnings=new QLabel(middle);warnings->setWordWrap(true);warnings->setObjectName("warning");warnings->setMinimumHeight(24);mid->addWidget(warnings);
    auto rightScroll=new QScrollArea(split);rightScroll->setWidgetResizable(true);rightScroll->setFrameShape(QFrame::NoFrame);rightScroll->setMinimumWidth(330);rightScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);auto right=new QWidget(rightScroll);rightScroll->setWidget(right);auto props=new QVBoxLayout(right);props->setContentsMargins(12,0,0,0);
    props->addWidget(heading("独立画布",right));auto canvasForm=new QFormLayout;canvasW=spin(160,8192,right);canvasH=spin(90,8192,right);canvasForm->addRow("宽度",canvasW);canvasForm->addRow("高度",canvasH);bgButton=button("背景颜色",right,[this](){QColor c=QColorDialog::getColor(scene().background,this,"画布背景");if(c.isValid()){scene().background=c;changed();refreshProperties();}});canvasForm->addRow(bgButton);props->addLayout(canvasForm);
    auto canvasChange=[this](){if(refreshing)return;if(qint64(canvasW->value())*canvasH->value()>36000000){showError("画布总像素请控制在 3600 万以内。");refreshProperties();return;}scene().canvas={canvasW->value(),canvasH->value()};changed();rebuildLists();};connect(canvasW,&QSpinBox::editingFinished,this,canvasChange);connect(canvasH,&QSpinBox::editingFinished,this,canvasChange);
    propertyTitle=heading("来源属性",right);props->addWidget(propertyTitle);sourceProperties=new QWidget(right);auto form=new QFormLayout(sourceProperties);form->setContentsMargins(0,0,0,0);
    sourceName=new QLineEdit(sourceProperties);form->addRow("名称",sourceName);connect(sourceName,&QLineEdit::editingFinished,this,[this](){if(auto s=source();s&&!refreshing){s->name=sourceName->text();changed();rebuildLists();}});
    visibleBox=new QCheckBox("显示",sourceProperties);lockedBox=new QCheckBox("锁定位置",sourceProperties);auto flags=new QHBoxLayout;flags->addWidget(visibleBox);flags->addWidget(lockedBox);form->addRow(flags);
    connect(visibleBox,&QCheckBox::toggled,this,[this](bool v){if(auto s=source();s&&!refreshing){s->visible=v;changed();rebuildLists();}});connect(lockedBox,&QCheckBox::toggled,this,[this](bool v){if(auto s=source();s&&!refreshing){s->locked=v;changed();refreshProperties();}});
    auto pair=[&](QSpinBox*&a,QSpinBox*&b,const QString&label,int minimum){auto row=new QHBoxLayout;a=spin(minimum,16384,sourceProperties);b=spin(minimum,16384,sourceProperties);row->addWidget(a);row->addWidget(new QLabel("×",sourceProperties));row->addWidget(b);form->addRow(label,row);};
    pair(posX,posY,"位置 X / Y",-16384);pair(sourceW,sourceH,"宽度 / 高度",8);
    auto rectChange=[this](){if(auto s=source();s&&!refreshing){s->autoSize=false;s->rect={double(posX->value()),double(posY->value()),double(sourceW->value()),double(sourceH->value())};changed();}};
    for(auto s:{posX,posY,sourceW,sourceH})connect(s,&QSpinBox::valueChanged,this,[rectChange](int){rectChange();});
    transformProperties=new QWidget(sourceProperties);auto transforms=new QFormLayout(transformProperties);transforms->setContentsMargins(0,0,0,0);transforms->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);transforms->setRowWrapPolicy(QFormLayout::WrapLongRows);
    rotationSpin=new QDoubleSpinBox(transformProperties);rotationSpin->setRange(-360,360);rotationSpin->setDecimals(1);rotationSpin->setSingleStep(1);rotationSpin->setSuffix(" °");transforms->addRow("旋转角度",rotationSpin);
    auto mirrors=new QHBoxLayout;mirrorXBox=new QCheckBox("左右镜像",transformProperties);mirrorYBox=new QCheckBox("上下翻转",transformProperties);mirrors->addWidget(mirrorXBox);mirrors->addWidget(mirrorYBox);transforms->addRow(mirrors);
    auto rotate=[this](double delta){if(auto s=source();s&&!s->locked){s->rotation=std::remainder(s->rotation+delta,360.);changed();refreshProperties();}};
    auto quarter=new QHBoxLayout;quarter->addWidget(button("左转 90°",transformProperties,[rotate](){rotate(-90);}));quarter->addWidget(button("右转 90°",transformProperties,[rotate](){rotate(90);}));transforms->addRow(quarter);
    auto reset=new QHBoxLayout;reset->addWidget(button("旋转 180°",transformProperties,[rotate](){rotate(180);}));reset->addWidget(button("还原变换",transformProperties,[this](){if(auto s=source();s&&!s->locked){s->rotation=0;s->mirrorX=false;s->mirrorY=false;changed();refreshProperties();}}));transforms->addRow(reset);form->addRow(transformProperties);
    auto transformChange=[this](){if(auto s=source();s&&!refreshing){s->rotation=rotationSpin->value();s->mirrorX=mirrorXBox->isChecked();s->mirrorY=mirrorYBox->isChecked();changed();}};
    connect(rotationSpin,&QDoubleSpinBox::valueChanged,this,[transformChange](double){transformChange();});connect(mirrorXBox,&QCheckBox::toggled,this,[transformChange](bool){transformChange();});connect(mirrorYBox,&QCheckBox::toggled,this,[transformChange](bool){transformChange();});
    fitBox=new QComboBox(sourceProperties);fitBox->addItem("完整显示 / 等比","contain");fitBox->addItem("填满 / 裁边","cover");fitBox->addItem("拉伸","stretch");form->addRow("缩放方式",fitBox);connect(fitBox,&QComboBox::currentIndexChanged,this,[this](int){if(auto s=source();s&&!refreshing){s->fit=fitBox->currentData().toString();changed();}});
    auto fit=button("适配整个画布",sourceProperties,[this](){if(auto s=source()){s->rect=QRectF(QPointF(),scene().canvas);s->autoSize=s->type!="text"&&s->type!="color";if(!s->autoSize)s->rect=fitRotatedRect(s->rect,s->rotation,QRectF(QPointF(),scene().canvas));changed();refreshProperties();}});form->addRow(fit);
    opacity=new QDoubleSpinBox(sourceProperties);opacity->setRange(0,1);opacity->setSingleStep(.1);form->addRow("不透明度",opacity);connect(opacity,&QDoubleSpinBox::valueChanged,this,[this](double v){if(auto s=source();s&&!refreshing){s->opacity=v;changed();}});
    auto crop1=new QHBoxLayout;cropL=spin(0,8192,sourceProperties);cropT=spin(0,8192,sourceProperties);crop1->addWidget(cropL);crop1->addWidget(cropT);form->addRow("裁剪 左 / 上",crop1);
    auto crop2=new QHBoxLayout;cropR=spin(0,8192,sourceProperties);cropB=spin(0,8192,sourceProperties);crop2->addWidget(cropR);crop2->addWidget(cropB);form->addRow("裁剪 右 / 下",crop2);
    auto cropChange=[this](){if(auto s=source();s&&!refreshing){s->cropLeft=cropL->value();s->cropTop=cropT->value();s->cropRight=cropR->value();s->cropBottom=cropB->value();changed();}};for(auto s:{cropL,cropT,cropR,cropB})connect(s,&QSpinBox::valueChanged,this,[cropChange](int){cropChange();});
    form->addRow(button("重新选择来源…",sourceProperties,[this](){auto s=source();if(!s)return;if(s->type=="screen"||s->type=="window"||s->type=="camera"){auto d=chooseDevice(this,s->type);if(d){s->target=d->id;s->title=d->title;s->process=d->process;s->autoSize=true;changed();}}else if(s->type=="image"){QString path=QFileDialog::getOpenFileName(this,"选择图片",s->file,"图片 (*.png *.jpg *.jpeg *.bmp *.webp)");if(!path.isEmpty()){s->file=path;s->autoSize=true;changed();}}}));
    colorButton=button("文字 / 色块颜色",sourceProperties,[this](){if(auto s=source()){QColor c=QColorDialog::getColor(QColor(s->color),this,"来源颜色",QColorDialog::ShowAlphaChannel);if(c.isValid()){s->color=c.name(QColor::HexArgb);changed();refreshProperties();}}});form->addRow(colorButton);
    textProperties=new QWidget(sourceProperties);auto textForm=new QFormLayout(textProperties);textForm->setContentsMargins(0,0,0,0);textEdit=new QPlainTextEdit(textProperties);textEdit->setMaximumHeight(120);textForm->addRow("内容",textEdit);fontBox=new QFontComboBox(textProperties);textForm->addRow("字体",fontBox);fontSize=spin(8,512,textProperties);textForm->addRow("字号",fontSize);boldBox=new QCheckBox("粗体",textProperties);textForm->addRow(boldBox);sourceFile=new QLineEdit(textProperties);textForm->addRow("文字文件",sourceFile);
    textForm->addRow(button("选择 UTF-8 文字文件…",textProperties,[this](){if(auto s=source()){auto file=QFileDialog::getOpenFileName(this,"字幕文件",s->file,"文字文件 (*.txt);;所有文件 (*)");if(!file.isEmpty()){s->file=file;changed();refreshProperties();}}}));
    auto tokenHint=new QLabel("支持 {date}、{time}；文字文件会在采样时重新读取。",textProperties);tokenHint->setWordWrap(true);tokenHint->setObjectName("muted");textForm->addRow(tokenHint);form->addRow(textProperties);
    auto textChange=[this](){if(auto s=source();s&&!refreshing){s->text=textEdit->toPlainText();s->font=fontBox->currentFont().family();s->fontSize=fontSize->value();s->bold=boldBox->isChecked();s->file=sourceFile->text();changed();}};
    connect(textEdit,&QPlainTextEdit::textChanged,this,textChange);connect(fontBox,&QFontComboBox::currentFontChanged,this,[textChange](const QFont&){textChange();});connect(fontSize,&QSpinBox::valueChanged,this,[textChange](int){textChange();});connect(boldBox,&QCheckBox::toggled,this,[textChange](bool){textChange();});connect(sourceFile,&QLineEdit::editingFinished,this,textChange);
    // Font names must not force the property panel wider than its viewport.
    fontBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);fontBox->setMinimumContentsLength(10);
    fitBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);fitBox->setMinimumContentsLength(10);
    for(auto f:{form,textForm,canvasForm}){f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);f->setRowWrapPolicy(QFormLayout::WrapLongRows);}
    props->addWidget(sourceProperties);props->addStretch();split->setSizes({230,780,340});
    auto controls=new QFrame(root);controls->setObjectName("recordBar");auto bar=new QHBoxLayout(controls);bar->setContentsMargins(18,14,18,14);auto statusColumn=new QVBoxLayout;captureStatus=new QLabel("就绪",controls);captureStatus->setObjectName("heading");stats=new QLabel("选择场景后，点击开始延时",controls);stats->setObjectName("muted");statusColumn->addWidget(captureStatus);statusColumn->addWidget(stats);bar->addLayout(statusColumn,1);
    startButton=button("●  开始延时",controls,[this](){start();});startButton->setObjectName("recordButton");pauseButton=button("暂停",controls,[this](){pause();});stopButton=button("结束并保存",controls,[this](){stop();});
    bar->addWidget(startButton);bar->addWidget(pauseButton);bar->addWidget(stopButton);bar->addWidget(button("打开文件夹",controls,[this](){QDesktopServices::openUrl(QUrl::fromLocalFile(lastVideo.isEmpty()?options.output:QFileInfo(lastVideo).absolutePath()));}));outer->addWidget(controls);
    statusBar()->showMessage("每个场景有独立画布；拍摄时只写入 MP4，不保存照片序列。");
}
void MainWindow::rebuildLists(){bool old=refreshing;refreshing=true;sceneList->clear();for(const auto&s:scenes){auto i=new QListWidgetItem(s.name+QString("\n%1 × %2").arg(s.canvas.width()).arg(s.canvas.height()),sceneList);i->setData(Qt::UserRole,s.id);i->setSizeHint(QSize(180,56));}sceneList->setCurrentRow(current);sourceList->clear();for(auto it=scene().sources.rbegin();it!=scene().sources.rend();++it){auto item=new QListWidgetItem(it->name+"\n"+typeName(it->type),sourceList);item->setData(Qt::UserRole,it->id);item->setFlags(item->flags()|Qt::ItemIsUserCheckable);item->setCheckState(it->visible?Qt::Checked:Qt::Unchecked);item->setSizeHint(QSize(180,48));if(it->id==selected)sourceList->setCurrentItem(item);}refreshing=old;}
void MainWindow::selectScene(int index){if(index<0||size_t(index)>=scenes.size())return;current=index;selected.clear();rebuildLists();refreshProperties();changed(false);}
void MainWindow::selectSource(const QString&id){selected=id;bool old=refreshing;refreshing=true;for(int i=0;i<sourceList->count();i++)if(sourceList->item(i)->data(Qt::UserRole).toString()==id)sourceList->setCurrentRow(i);refreshing=old;refreshProperties();canvas->setModel(scene(),selected);}
void MainWindow::refreshProperties(){refreshing=true;canvasW->setValue(scene().canvas.width());canvasH->setValue(scene().canvas.height());canvasW->setEnabled(!recording&&!starting);canvasH->setEnabled(!recording&&!starting);bgButton->setStyleSheet("background:"+scene().background.name()+";");sceneHint->setText(scene().name+QString("  ·  %1 × %2").arg(scene().canvas.width()).arg(scene().canvas.height()));auto s=source();sourceProperties->setVisible(s!=nullptr);propertyTitle->setText(s?typeName(s->type)+" · 属性":"选择一个来源编辑");if(s){sourceName->setText(s->name);visibleBox->setChecked(s->visible);lockedBox->setChecked(s->locked);posX->setValue(qRound(s->rect.x()));posY->setValue(qRound(s->rect.y()));sourceW->setValue(qRound(s->rect.width()));sourceH->setValue(qRound(s->rect.height()));for(auto control:{posX,posY,sourceW,sourceH})control->setEnabled(!s->locked);opacity->setValue(s->opacity);rotationSpin->setValue(s->rotation);mirrorXBox->setChecked(s->mirrorX);mirrorYBox->setChecked(s->mirrorY);transformProperties->setEnabled(!s->locked);fitBox->setCurrentIndex(qMax(0,fitBox->findData(s->fit)));cropL->setValue(s->cropLeft);cropT->setValue(s->cropTop);cropR->setValue(s->cropRight);cropB->setValue(s->cropBottom);textProperties->setVisible(s->type=="text");textEdit->setPlainText(s->text);fontBox->setCurrentFont(QFont(s->font));fontSize->setValue(s->fontSize);boldBox->setChecked(s->bold);sourceFile->setText(s->file);colorButton->setStyleSheet("border-left:6px solid "+QColor(s->color).name()+";");}refreshing=false;canvas->setModel(scene(),selected);}
void MainWindow::changed(bool save){previewNeeded=true;canvas->setModel(scene(),selected);if(save){dirtyFlag=true;saveTimer.start();}setWindowTitle(QString("时序 · 延时摄影%1").arg(dirtyFlag?" *":""));}
QJsonObject MainWindow::project()const{QJsonArray a;for(const auto&s:scenes)a.append(s.json());return {{"format","timelapse-studio"},{"version",1},{"current",current},{"options",options.json()},{"scenes",a}};}
void MainWindow::load(const QJsonObject&root){if(root.value("format").toString()!="timelapse-studio")return;std::vector<Scene>loaded;for(auto v:root.value("scenes").toArray())if(loaded.size()<100)loaded.push_back(Scene::from(v.toObject()));if(!loaded.empty())scenes=std::move(loaded);options=RecordOptions::from(root.value("options").toObject());current=qBound(0,root.value("current").toInt(),qMax(0,int(scenes.size())-1));}
void MainWindow::saveProject(bool choose){if(choose){QString path=QFileDialog::getSaveFileName(this,"保存场景项目",projectPath,"时序项目 (*.lapse.json)");if(path.isEmpty())return;projectPath=path;}QSaveFile file(projectPath);if(file.open(QIODevice::WriteOnly)){file.write(QJsonDocument(project()).toJson());if(file.commit()){if(!testProject){QSaveFile state(appRoot()+"/data/state.json");if(state.open(QIODevice::WriteOnly)){state.write(QJsonDocument(QJsonObject{{"last_project",projectPath}}).toJson());state.commit();}}dirtyFlag=false;setWindowTitle("时序 · 延时摄影");return;}}statusBar()->showMessage("场景暂未保存："+file.errorString());}
void MainWindow::openProject(){if(recording||starting||finishing){showError("请先结束当前拍摄，再打开其他项目。");return;}auto path=QFileDialog::getOpenFileName(this,"打开场景项目",{},"时序项目 (*.json)");if(path.isEmpty())return;QFile file(path);if(!file.open(QIODevice::ReadOnly)){showError("无法打开项目。");return;}auto data=QJsonDocument::fromJson(file.readAll()).object();if(data.value("format").toString()!="timelapse-studio"||data.value("scenes").toArray().isEmpty()){showError("这不是有效的时序场景项目。");return;}auto protection=options.privacy;load(data);options.privacy=protection;projectPath=path;rebuildLists();selectScene(current);dirtyFlag=false;updateControls();}
void MainWindow::showError(const QString&message){QMessageBox::warning(this,"时序 · 延时摄影",message);}
void MainWindow::addScene(){if(scenes.size()>=100){showError("每个项目最多保存 100 个场景，可另存为其他项目继续使用。");return;}bool ok=false;QString name=QInputDialog::getText(this,"新建独立画布","场景名称",QLineEdit::Normal,"新场景",&ok);if(!ok||name.trimmed().isEmpty())return;Scene s;s.name=name.trimmed();s.canvas=scene().canvas;scenes.push_back(s);current=int(scenes.size())-1;rebuildLists();selectScene(current);changed();}
void MainWindow::duplicateScene(){if(scenes.size()>=100){showError("每个项目最多保存 100 个场景。");return;}Scene copy=scene();copy.id=newId();copy.name+=" · 副本";for(auto&s:copy.sources)s.id=newId();scenes.push_back(copy);current=int(scenes.size())-1;rebuildLists();selectScene(current);changed();}
void MainWindow::removeScene(){if(scenes.size()<=1){showError("至少保留一个场景。");return;}if(QMessageBox::question(this,"删除场景","删除“"+scene().name+"”？其他场景不受影响。")!=QMessageBox::Yes)return;scenes.erase(scenes.begin()+current);current=qMin(current,int(scenes.size())-1);rebuildLists();selectScene(current);changed();}
void MainWindow::addSource(const QString&type){
    if(scene().sources.size()>=32){showError("每个场景最多添加 32 个来源。");return;}
    Source s;s.type=type;s.name=typeName(type)+" "+QString::number(scene().sources.size()+1);s.rect=QRectF(QPointF(),scene().canvas);
    auto nativeSize=[&](QSize size){if(!size.isValid())return;QSizeF fitted=size;double scale=qMin(1.,qMin(scene().canvas.width()/fitted.width(),scene().canvas.height()/fitted.height()));fitted*=scale;s.rect.setSize(fitted);};
    if(type=="screen"||type=="window"||type=="camera"){
        auto d=chooseDevice(this,type);if(!d)return;s.name=d->name;s.target=d->id;s.title=d->title;s.process=d->process;s.autoSize=true;
        if(type=="camera")s.rect=QRectF(scene().canvas.width()*.65,scene().canvas.height()*.58,scene().canvas.width()*.32,scene().canvas.height()*.38);else nativeSize(d->size);
    }else if(type=="image"){
        s.file=QFileDialog::getOpenFileName(this,"添加图片",{},"图片 (*.png *.jpg *.jpeg *.bmp *.webp)");if(s.file.isEmpty())return;s.name=QFileInfo(s.file).fileName();QImageReader reader(s.file);nativeSize(reader.size());s.autoSize=true;
    }else if(type=="text"){
        s.text="记录 {date}  {time}";s.fontSize=qMax(24,scene().canvas.height()/22);QFont font(s.font);font.setPixelSize(s.fontSize);QFontMetrics metrics(font);auto now=QDateTime::currentDateTime();QString actual=s.text;actual.replace("{date}",now.toString("yyyy-MM-dd")).replace("{time}",now.toString("HH:mm:ss"));QRect bounds=metrics.boundingRect(QRect(0,0,qMax(8,scene().canvas.width()-80),10000),Qt::TextWordWrap,actual);s.rect={40.,double(qMax(0,scene().canvas.height()-140)),double(qMax(8,bounds.width()+4)),double(qMax(8,bounds.height()+4))};
    }else{s.color="#2c9d90";s.rect={80,80,double(scene().canvas.width()/3),double(scene().canvas.height()/3)};}
    selected=s.id;scene().sources.push_back(s);rebuildLists();refreshProperties();changed();
}
void MainWindow::removeSource(){if(selected.isEmpty())return;auto&list=scene().sources;list.erase(std::remove_if(list.begin(),list.end(),[this](const Source&s){return s.id==selected;}),list.end());selected.clear();rebuildLists();refreshProperties();changed();}
void MainWindow::moveSource(int direction){auto&list=scene().sources;for(size_t i=0;i<list.size();i++)if(list[i].id==selected){int j=int(i)+direction;if(j>=0&&size_t(j)<list.size())std::swap(list[i],list[size_t(j)]);break;}rebuildLists();changed();}
void MainWindow::requestFrame(bool record,bool checkpoint){
    if(busy)return;busy=true;previewNeeded=false;lastPreview=uptime.elapsed();Scene snapshot=scene();QSize output=(record||recording)?recordSize:QSize();QSize limit;
    if(!record){limit=canvas->size()*canvas->devicePixelRatioF();limit=limit.boundedTo(QSize(1280,800)).expandedTo(QSize(160,90));}
    QPointer<MainWindow>self(this);auto*w=worker;auto privacy=options.privacy;auto generation=privacyGeneration;auto expected=generation->load();auto serial=pauseSerial;
    QMetaObject::invokeMethod(w,[w,self,snapshot,output,limit,record,checkpoint,serial,privacy,generation,expected](){
        Rendered result;QString error;bool written=false;qint64 n=0;try{result=w->render(snapshot,output,privacy,limit);if(record&&w->encoder&&!result.awaitingCapture&&generation->load()==expected){written=w->encoder->write(result.image);n=w->encoder->frames();if(!written)error=w->encoder->error;}}catch(const std::exception&e){error=QString::fromUtf8(e.what());}catch(...){error="采集来源时出现错误。";}
        QImage preview=monitorImage(result.image);QStringList messages=result.warnings;
        if(self)QMetaObject::invokeMethod(self,[self,generation,expected,sceneId=snapshot.id,preview=std::move(preview),fittedRects=std::move(result.fittedRects),messages,error,written,n,record,checkpoint,serial](){
            if(!self)return;self->busy=false;bool current=generation->load()==expected;
            if(current&&self->scene().id==sceneId){bool adjusted=false;for(auto &s:self->scene().sources)if(s.autoSize&&fittedRects.contains(s.id)){s.rect=fittedRects.value(s.id);s.autoSize=false;adjusted=true;}if(adjusted){self->refreshProperties();self->changed();}if(!preview.isNull())self->canvas->setFrame(preview);self->warnings->setText(messages.mid(0,2).join("\n"));}
            if(record&&written){self->frames=n;if(current)self->lastRecordedFrame=preview;}
            if(checkpoint&&current&&serial==self->pauseSerial&&self->recording&&self->paused&&!self->finishing){QImage held=!preview.isNull()?preview:self->lastRecordedFrame;self->canvas->parkFrame(held);}
            if(!error.isEmpty()){self->warnings->setText(error);if(record){self->stop();self->showError(error);}}self->updateControls();
        },Qt::QueuedConnection);
    },Qt::QueuedConnection);
}
void MainWindow::onTick(){
    if(privacyEditing)return;
    if(recording&&!paused&&!finishing){qint64 active=elapsed.elapsed()-pauseTotal;if(options.maxMinutes>0&&active>=options.maxMinutes*60000){stop();return;}if(options.maxFrames>0&&frames>=options.maxFrames){stop();return;}if(active>=nextDue&&!busy){qint64 interval=qMax<qint64>(500,qRound64(options.interval*1000));qint64 missed=qMax<qint64>(0,(active-nextDue)/interval);skipped+=missed;nextDue+=(missed+1)*interval;requestFrame(true);}}
    if(recording&&paused&&pauseCheckpointPending&&!busy&&!finishing){pauseCheckpointPending=false;if(options.maxFrames==0||frames<options.maxFrames)requestFrame(true,true);else canvas->parkFrame(lastRecordedFrame.isNull()?canvas->currentFrame():lastRecordedFrame);}
    if(!starting&&!finishing&&!busy&&options.preview&&!isMinimized()&&uptime.elapsed()-lastPreview>=qMax(16,1000/options.previewFps))requestFrame(false);
    if(recording||finishing)updateControls();
}
void MainWindow::updateBridge(){
    int pending=testProject?0:RywdBridge::retry();if(!bridgeStatus)return;
    if(!testProject&&!recordId.isEmpty()&&RywdBridge::linked(recordId))bridgeStatus->setText("Rywd：已关联拍摄日期");
    else if(pending)bridgeStatus->setText(QString("Rywd：%1 段等待关联").arg(pending));
    else bridgeStatus->setText(options.autoRywd?"Rywd：自动关联":"Rywd：自动关联已关闭");
}
void MainWindow::start(){if(recording||starting||finishing)return;canvas->clearSnapshot();lastRecordedFrame=QImage();pauseCheckpointPending=false;++pauseSerial;if(options.output.trimmed().isEmpty()){settings();if(options.output.trimmed().isEmpty())return;}if(!QDir().mkpath(options.output)){showError("无法创建保存文件夹。");return;}
    recordId=newId();recordStarted=QDateTime::currentDateTime();
    recordSize={(scene().canvas.width()+1)&~1,(scene().canvas.height()+1)&~1};QString prefix="timelapse_"+QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")+"_"+safeName(scene().name);QString video=QDir(options.output).filePath(prefix+".mp4");int i=1;while(QFileInfo::exists(video))video=QDir(options.output).filePath(prefix+"_"+QString::number(i++)+".mp4");lastVideo=video;starting=true;frames=0;skipped=0;warnings->clear();updateControls();auto opts=options;QSize size=recordSize;QPointer<MainWindow>self(this);auto*w=worker;
    QMetaObject::invokeMethod(w,[w,self,opts,size,video](){QString error,chosen;try{w->ensure();w->encoder=std::make_unique<LiveEncoder>(encoderPath());if(!w->encoder->start(opts,size,video))error=w->encoder->error;else chosen=w->encoder->chosen;}catch(const std::exception&e){error=QString::fromUtf8(e.what());}catch(...){error="初始化采集或编码器失败。";}if(self)QMetaObject::invokeMethod(self,[self,error,chosen](){if(!self)return;self->starting=false;if(!error.isEmpty()){self->showError(error);self->updateControls();return;}self->recording=true;self->paused=false;self->pauseTotal=0;self->nextDue=0;self->elapsed.restart();self->encoderBadge->setText(codecLabel(chosen));self->updateControls();self->refreshProperties();},Qt::QueuedConnection);},Qt::QueuedConnection);
}
void MainWindow::pause(){
    if(!recording||finishing)return;++pauseSerial;
    if(paused){pauseCheckpointPending=false;pauseTotal+=elapsed.elapsed()-pauseStart;paused=false;nextDue=elapsed.elapsed()-pauseTotal;canvas->restoreFrame();}
    else{pauseStart=elapsed.elapsed();paused=true;pauseCheckpointPending=true;}
    updateControls();
}
void MainWindow::stop(){
    if(!recording||finishing||starting)return;bool wasPaused=paused;finishing=true;paused=false;pauseCheckpointPending=false;++pauseSerial;updateControls();
    QPointer<MainWindow>self(this);auto*w=worker;auto snapshot=scene();auto size=recordSize;auto privacy=options.privacy;auto generation=privacyGeneration;auto expected=generation->load();auto maxFrames=options.maxFrames;
    QMetaObject::invokeMethod(w,[w,self,snapshot,size,privacy,generation,expected,maxFrames,wasPaused](){
        QImage ending;QString captureError;
        if(w->encoder&&!wasPaused&&(maxFrames==0||w->encoder->frames()<maxFrames))try{auto result=w->render(snapshot,size,privacy);if(!result.awaitingCapture&&generation->load()==expected&&w->encoder->write(result.image))ending=monitorImage(result.image);}catch(const std::exception&e){captureError=QString::fromUtf8(e.what());}catch(...){captureError="最后一帧采集失败";}
        bool ok=w->encoder&&w->encoder->finish();QString error=w->encoder?w->encoder->error:"编码器未启动";qint64 count=w->encoder?w->encoder->frames():0;w->encoder.reset();
        if(self)QMetaObject::invokeMethod(self,[self,ok,error,count,ending=std::move(ending),captureError](){
            if(!self)return;self->recording=false;self->finishing=false;self->frames=count;if(!ending.isNull())self->lastRecordedFrame=ending;self->updateControls();self->refreshProperties();self->captureStatus->setText(ok?"已保存 MP4":"拍摄已结束");self->statusBar()->showMessage(ok?"已保存："+self->lastVideo:error);
            if(ok){QImage image=self->lastRecordedFrame.isNull()?self->canvas->currentFrame():self->lastRecordedFrame;self->canvas->archiveFrame(image);if(self->options.autoRywd&&!self->testProject){QString message;if(!RywdBridge::enqueue(self->lastVideo,self->recordId,self->recordStarted,message)||!message.isEmpty())self->warnings->setText(message);}self->updateBridge();if(!captureError.isEmpty())self->warnings->setText(captureError);}
            else self->warnings->setText(error);if(self->closeAfterStop)self->close();
        },Qt::QueuedConnection);
    },Qt::QueuedConnection);
}
void MainWindow::updateControls(){if(privacyButton)privacyButton->setText(options.privacy.active()?QString("隐私保护 · %1 项").arg(options.privacy.windows.size()):"屏幕隐私");startButton->setVisible(!recording&&!finishing);startButton->setEnabled(!starting);startButton->setText(starting?"正在准备编码器…":"●  开始延时");pauseButton->setVisible(recording&&!finishing);pauseButton->setText(paused?"继续":"暂停");stopButton->setVisible(recording||finishing);stopButton->setEnabled(!finishing);stopButton->setText(finishing?"正在保存…":"完成并保存");if(starting)captureStatus->setText("准备拍摄");else if(finishing)captureStatus->setText("刷新最后的编码缓冲…");else if(recording)captureStatus->setText(paused?"已暂停":"正在拍摄 · MP4 实时写入");
    if(recording||finishing||frames>0){double seconds=recording?(elapsed.elapsed()-pauseTotal-(paused?elapsed.elapsed()-pauseStart:0))/1000.:0;double mb=QFileInfo(lastVideo).size()/1000000.;stats->setText(QString("%1 张 · 成片 %2 秒 · 文件 %3 MB%4").arg(frames).arg(frames/double(options.fps),0,'f',1).arg(mb,0,'f',1).arg(recording?QString(" · 已拍 %1 分钟 · 跳过 %2 个间隔").arg(seconds/60.,0,'f',1).arg(skipped):""));}}
void MainWindow::privacySettings(){
    if(starting||finishing){showError("请等待当前准备或保存完成。");return;}
    bool resume=recording&&!paused;if(resume)pause();pauseCheckpointPending=false;++pauseSerial;canvas->clearSnapshot();lastRecordedFrame=QImage();privacyEditing=true;++*privacyGeneration;
    QImage hidden(scene().canvas,QImage::Format_ARGB32);hidden.fill(QColor("#10131a"));canvas->setFrame(hidden);warnings->setText("正在设置隐私保护，采样与预览已暂停");
    PrivacyOptions edited=options.privacy;QDialog dialog(this);dialog.setWindowTitle("屏幕隐私 · 排除窗口");dialog.resize(700,520);auto layout=new QVBoxLayout(&dialog);
    auto note=new QLabel("在拍摄前选好需要保护的窗口，再打开私人内容。选定区域会用不透明纯色遮盖，视频继续拍摄；窗口移动、切换或状态无法确认时，会临时整屏遮盖。\n名单对本应用的所有场景和项目生效。默认同时保护同一应用的其他窗口和弹窗，避免文件名变化后漏出。",&dialog);note->setWordWrap(true);layout->addWidget(note);
    auto enabled=new QCheckBox("启用隐私遮盖",&dialog);enabled->setChecked(edited.enabled);layout->addWidget(enabled);auto list=new QListWidget(&dialog);layout->addWidget(list,1);
    auto rebuild=[&](){int current=list->currentRow();list->clear();for(const auto&rule:edited.windows){auto name=rule.process.isEmpty()?rule.title:QFileInfo(rule.process).fileName();auto item=new QListWidgetItem(name+" · "+(rule.allWindows?"全部窗口与弹窗":"仅选中窗口")+"\n"+rule.title,list);item->setToolTip(rule.process);}if(!edited.windows.empty())list->setCurrentRow(qBound(0,current,int(edited.windows.size())-1));};rebuild();
    auto scope=new QCheckBox("同时保护该应用的全部窗口与弹窗（推荐）",&dialog);layout->addWidget(scope);connect(list,&QListWidget::currentRowChanged,&dialog,[&](int row){QSignalBlocker block(scope);scope->setEnabled(row>=0);scope->setChecked(row>=0&&edited.windows[size_t(row)].allWindows);});connect(scope,&QCheckBox::toggled,&dialog,[&](bool all){int row=list->currentRow();if(row>=0){edited.windows[size_t(row)].allWindows=all;rebuild();}});if(list->currentRow()>=0)scope->setChecked(edited.windows[size_t(list->currentRow())].allWindows);else scope->setEnabled(false);
    auto actions=new QHBoxLayout;actions->addWidget(button("＋ 选择保护窗口…",&dialog,[&](){if(edited.windows.size()>=64)return;auto device=chooseDevice(&dialog,"window");if(!device)return;for(const auto&rule:edited.windows)if(rule.target==device->id){return;}DWORD pid=0;GetWindowThreadProcessId(reinterpret_cast<HWND>(device->id.toULongLong()),&pid);edited.windows.push_back({device->id,device->title,device->process,pid,true});rebuild();list->setCurrentRow(int(edited.windows.size())-1);}));actions->addWidget(button("移除",&dialog,[&](){int row=list->currentRow();if(row<0)return;edited.windows.erase(edited.windows.begin()+row);rebuild();}));actions->addStretch();auto color=button("遮盖颜色",&dialog,[&](){auto selected=QColorDialog::getColor(QColor(edited.color),&dialog,"不透明遮盖颜色");if(selected.isValid())edited.color=selected.name();});actions->addWidget(color);layout->addLayout(actions);
    auto box=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel,&dialog);box->button(QDialogButtonBox::Save)->setText("保存并应用");box->button(QDialogButtonBox::Cancel)->setText("取消");layout->addWidget(box);connect(box,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(box,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()==QDialog::Accepted){edited.enabled=enabled->isChecked();options.privacy=std::move(edited);if(!testProject){QSaveFile protection(appRoot()+"/data/privacy.json");if(protection.open(QIODevice::WriteOnly)){protection.write(QJsonDocument(options.privacy.json()).toJson());if(!protection.commit())showError("隐私设置已应用，但暂时无法保存到磁盘。");}else showError("隐私设置已应用，但暂时无法保存到磁盘。");}changed();saveProject();}
    ++*privacyGeneration;privacyEditing=false;warnings->setText(options.privacy.active()?"隐私保护已启用":"");if(resume&&recording&&paused)pause();lastPreview=0;
}
void MainWindow::settings(){if(starting||recording||finishing){showError("拍摄设置在开始时锁定，请先结束当前拍摄。");return;}QDialog dialog(this);dialog.setObjectName("RecordSettings");dialog.setWindowTitle("延时拍摄设置");dialog.resize(680,qMin(780,QGuiApplication::primaryScreen()->availableGeometry().height()-80));auto outer=new QVBoxLayout(&dialog);auto scroll=new QScrollArea(&dialog);scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);auto body=new QWidget(scroll);scroll->setWidget(body);outer->addWidget(scroll,1);auto layout=new QVBoxLayout(body);auto form=new QFormLayout;auto path=new QLineEdit(options.output,&dialog);auto folder=new QHBoxLayout;folder->addWidget(path,1);folder->addWidget(button("浏览…",&dialog,[&](){QString d=QFileDialog::getExistingDirectory(&dialog,"MP4 保存文件夹",path->text());if(!d.isEmpty())path->setText(d);}));form->addRow("MP4 保存文件夹",folder);
    auto interval=new QDoubleSpinBox(&dialog);interval->setRange(.5,86400);interval->setDecimals(1);interval->setSingleStep(.5);interval->setSuffix(" 秒 / 张");interval->setValue(options.interval);form->addRow("拍摄间隔",interval);auto fps=spin(1,120,&dialog);fps->setValue(options.fps);fps->setSuffix(" FPS");form->addRow("成片帧率",fps);auto bitrate=spin(100,200000,&dialog);bitrate->setValue(options.bitrate);bitrate->setSingleStep(100);bitrate->setSuffix(" kbps");form->addRow("目标码率",bitrate);
    auto encoder=new QComboBox(&dialog);encoder->addItem("自动 · 优先显卡，失败回退软件","auto");encoder->addItem("NVIDIA NVENC","h264_nvenc");encoder->addItem("Intel QSV","h264_qsv");encoder->addItem("AMD AMF","h264_amf");encoder->addItem("低负载软件编码 · 限制为 2 线程","libx264");encoder->setCurrentIndex(qMax(0,encoder->findData(options.encoder)));form->addRow("编码方式",encoder);
    auto quality=new QComboBox(&dialog);quality->addItem("轻负载 / 快速","balanced");quality->addItem("更充分压缩 / 稍高负载","small");quality->setCurrentIndex(qMax(0,quality->findData(options.quality)));form->addRow("编码取舍",quality);
    auto minutes=new QDoubleSpinBox(&dialog);minutes->setRange(0,525600);minutes->setSpecialValueText("不限时长");minutes->setSuffix(" 分钟");minutes->setValue(options.maxMinutes);form->addRow("自动停止时长",minutes);auto maxFrames=spin(0,10000000,&dialog);maxFrames->setSpecialValueText("不限数量");maxFrames->setValue(options.maxFrames);form->addRow("自动停止照片数",maxFrames);
    auto preview=new QCheckBox("实时预览（拍摄和暂停时持续刷新）",&dialog);preview->setChecked(options.preview);form->addRow(preview);
    auto previewFps=spin(5,60,&dialog);previewFps->setValue(options.previewFps);previewFps->setSuffix(" FPS");form->addRow("监视刷新率",previewFps);
    auto animations=new QCheckBox("暂停挂起、继续回位和保存归档动效",&dialog);animations->setChecked(options.animations);form->addRow(animations);
    auto rywd=new QCheckBox("保存成功后，自动关联到 Rywd 的拍摄日期",&dialog);rywd->setChecked(options.autoRywd);form->addRow(rywd);auto bridgeHint=new QLabel("需 Rywd 1.7 或更新版本；未启动时先排队。跨午夜按开始拍摄的日期关联，视频原文件不重复复制。",&dialog);bridgeHint->setWordWrap(true);form->addRow(bridgeHint);layout->addLayout(form);
    auto estimate=new QLabel(&dialog);estimate->setObjectName("estimate");estimate->setWordWrap(true);auto calculate=[=](){double duration=3600/interval->value()/fps->value();estimate->setText(QString("每拍摄 1 小时，约得到 %1 秒成片。\n按目标码率估计约 %2 MB，实际大小随画面复杂度变化。\n\n视频直接写入 MP4，不生成照片序列；停止时不再重新合成。\n各场景的画布尺寸在右侧分别设置。拍摄中切换场景会等比适配本次录制画布。").arg(duration,0,'f',1).arg(duration*bitrate->value()/8000.,0,'f',1));};calculate();connect(interval,&QDoubleSpinBox::valueChanged,&dialog,[calculate](double){calculate();});connect(fps,&QSpinBox::valueChanged,&dialog,[calculate](int){calculate();});connect(bitrate,&QSpinBox::valueChanged,&dialog,[calculate](int){calculate();});layout->addWidget(estimate,1);
    auto box=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel,&dialog);box->button(QDialogButtonBox::Save)->setText("保存设置");box->button(QDialogButtonBox::Cancel)->setText("取消");outer->addWidget(box);connect(box,&QDialogButtonBox::accepted,&dialog,[&](){if(!QFileInfo(path->text()).isAbsolute()){QMessageBox::warning(&dialog,"保存文件夹","请选择完整的文件夹路径。");return;}dialog.accept();});connect(box,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()==QDialog::Accepted){options.output=path->text();options.interval=interval->value();options.fps=fps->value();options.bitrate=bitrate->value();options.encoder=encoder->currentData().toString();options.quality=quality->currentData().toString();options.maxMinutes=minutes->value();options.maxFrames=maxFrames->value();options.preview=preview->isChecked();options.previewFps=previewFps->value();options.animations=animations->isChecked();options.autoRywd=rywd->isChecked();canvas->setAnimations(options.animations);updateBridge();changed();saveProject();if(!options.preview&&!busy)QMetaObject::invokeMethod(worker,[w=worker](){w->release();},Qt::QueuedConnection);}
}
void MainWindow::importObs(){if(recording||starting||finishing){showError("请先结束当前拍摄。");return;}auto path=QFileDialog::getOpenFileName(this,"导入 OBS 场景集合",QStandardPaths::writableLocation(QStandardPaths::AppDataLocation),"OBS 场景集合 (*.json)");if(path.isEmpty())return;QFile f(path);if(!f.open(QIODevice::ReadOnly))return;auto root=QJsonDocument::fromJson(f.readAll()).object();auto list=root.value("sources").toArray();if(list.isEmpty()){showError("没有找到 OBS 来源。");return;}
    QMap<QString,QJsonObject> lookup;for(auto v:list){auto o=v.toObject();lookup[o.value("name").toString()]=o;}auto monitors=screens(),cams=cameras(),wins=windows();int skippedCount=0,added=0;
    for(auto v:list){auto o=v.toObject();if(o.value("id").toString()!="scene")continue;if(scenes.size()>=100){skippedCount++;continue;}Scene imported;imported.name=o.value("name").toString();imported.canvas=scene().canvas;
        for(auto iv:o.value("settings").toObject().value("items").toArray()){if(imported.sources.size()>=32){skippedCount++;continue;}auto item=iv.toObject(),original=lookup.value(item.value("name").toString()),settings=original.value("settings").toObject();QString id=original.value("id").toString();Source s;s.name=original.value("name").toString();QSize native{1920,1080};
            if(id=="monitor_capture"&&!monitors.empty()){s.type="screen";int i=qBound(0,settings.value("monitor").toInt(),int(monitors.size())-1);s.target=monitors[size_t(i)].id;native=monitors[size_t(i)].size;}
            else if(id=="window_capture"){s.type="window";QString spec=settings.value("window").toString();s.title=spec.section(':',0,0);for(auto&w:wins)if(w.title==s.title){s.target=w.id;s.process=w.process;native=w.size;break;}}
            else if(id=="dshow_input"){s.type="camera";QString device=settings.value("video_device_id").toString();for(auto&c:cams)if(device.contains(c.name,Qt::CaseInsensitive)||device.contains(c.id,Qt::CaseInsensitive)){s.target=c.id;break;}}
            else if(id.startsWith("text_")){s.type="text";s.text=settings.value("text").toString();auto font=settings.value("font").toObject();s.font=font.value("face").toString("Microsoft YaHei");s.fontSize=font.value("size").toInt(48);s.bold=font.value("flags").toInt()&1;native={1000,160};}
            else if(id=="image_source"){s.type="image";s.file=settings.value("file").toString();native=QImage(s.file).size();}
            else{skippedCount++;continue;}
            auto pos=item.value("pos").toObject(),scale=item.value("scale").toObject();s.cropLeft=item.value("crop_left").toInt();s.cropTop=item.value("crop_top").toInt();s.cropRight=item.value("crop_right").toInt();s.cropBottom=item.value("crop_bottom").toInt();double w=qMax(8,native.width()-s.cropLeft-s.cropRight)*scale.value("x").toDouble(1),h=qMax(8,native.height()-s.cropTop-s.cropBottom)*scale.value("y").toDouble(1);int align=item.value("align").toInt(5);double x=pos.value("x").toDouble(),y=pos.value("y").toDouble();if(!(align&1))x-=(align&2)?w:w/2;if(!(align&4))y-=(align&8)?h:h/2;s.rect={x,y,qMax(8.,w),qMax(8.,h)};s.visible=item.value("visible").toBool(true);s.locked=item.value("locked").toBool();imported.sources.push_back(s);
        }scenes.push_back(imported);added++;
    }if(!added){showError("没有可导入的场景。");return;}current=int(scenes.size())-added;rebuildLists();selectScene(current);changed();QMessageBox::information(this,"导入完成",QString("已导入 %1 个场景。\n请分别调整画布并检查来源选择与位置。\n%2 个浏览器、嵌套场景或不支持的来源未转换；OBS 滤镜和复杂变换不导入。").arg(added).arg(skippedCount));}
void MainWindow::closeEvent(QCloseEvent*event){if(starting){event->ignore();return;}if(recording||finishing){if(!finishing&&QMessageBox::question(this,"结束拍摄并退出","先结束并保存当前视频，再退出？")!=QMessageBox::Yes){event->ignore();return;}closeAfterStop=true;if(!finishing)stop();event->ignore();return;}saveProject();event->accept();}
int runUiSelfTests(const QString&folder,QApplication&app) {
    QDir().mkpath(folder);auto window=new MainWindow(nullptr,folder);
    Scene wide;wide.name="学习记录 · 横屏";wide.canvas={1280,720};wide.background=QColor("#152330");
    Source card;card.type="color";card.name="背景色块";card.color="#20463f";card.rect={50,50,1180,620};wide.sources.push_back(card);
    Source text;text.type="text";text.name="时间字幕";text.text="时序 · 延时摄影\n{date}  {time}";text.fontSize=52;text.rect={105,115,1060,180};wide.sources.push_back(text);
    Scene portrait=wide;portrait.id=newId();portrait.name="竖屏记录";portrait.canvas={720,1280};for(auto&s:portrait.sources)s.id=newId();
    window->scenes={wide,portrait};window->current=0;window->options.output=folder+"/recordings";window->options.interval=.5;window->options.maxFrames=8;window->options.maxMinutes=0;window->options.fps=30;window->options.bitrate=2500;
    window->rebuildLists();window->selectScene(0);window->show();ShowWindow(reinterpret_cast<HWND>(window->winId()),SW_SHOWNORMAL);
    auto state=std::make_shared<int>(0);auto timer=new QTimer(window);timer->setInterval(100);auto elapsed=std::make_shared<QElapsedTimer>();elapsed->start();auto pauseAt=std::make_shared<qint64>(0);auto pausedFrames=std::make_shared<qint64>(0);auto finishAt=std::make_shared<qint64>(0);
    auto checks=std::make_shared<QJsonArray>();auto report=std::make_shared<QJsonObject>();auto done=std::make_shared<bool>(false);
    auto fail=[&,window,report,checks,done](QString message){if(*done)return;*done=true;report->insert("passed",false);report->insert("error",message);report->insert("checks",*checks);QFile f(folder+"/ui-self-test.json");if(f.open(QIODevice::WriteOnly))f.write(QJsonDocument(*report).toJson());app.exit(1);};
    QObject::connect(timer,&QTimer::timeout,window,[&,window,state,elapsed,pauseAt,pausedFrames,finishAt,checks,report,done,fail](){
        if(*done)return;if(elapsed->elapsed()>45000){fail("UI workflow timeout");return;}
        if(*state==0&&elapsed->elapsed()>1200){
            report->insert("win32_visible",bool(IsWindowVisible(reinterpret_cast<HWND>(window->winId()))));report->insert("qt_visible",window->isVisible());
            if(window->canvasW->value()!=1280||window->canvasH->value()!=720){fail("Initial scene canvas controls mismatch");return;}
            window->sceneList->setCurrentRow(1);window->canvasW->setValue(1080);window->canvasH->setValue(1920);QMetaObject::invokeMethod(window->canvasW,"editingFinished",Qt::DirectConnection);
            if(window->scenes[0].canvas!=QSize(1280,720)||window->scenes[1].canvas!=QSize(1080,1920)){fail("Scene canvas dimensions were not independent");return;}
            checks->append("scene selection and independent canvas editing");window->sceneList->setCurrentRow(0);window->addSource("text");window->textEdit->setPlainText("一帧一帧，留住时间");window->fontSize->setValue(44);window->posX->setValue(100);window->posY->setValue(450);window->sourceW->setValue(1000);window->sourceH->setValue(110);
            if(!window->source()||window->source()->text!="一帧一帧，留住时间"||window->source()->rect.x()!=100){fail("Text layer controls did not update the model");return;}
            checks->append("text layer addition and property controls");window->saveProject();QFile project(window->projectPath);if(!project.open(QIODevice::ReadOnly)){fail("Project save failed");return;}auto document=QJsonDocument::fromJson(project.readAll()).object();if(document.value("scenes").toArray().size()!=2){fail("Scene presets were not saved");return;}checks->append("scene preset persistence");*state=1;
        } else if(*state==1&&elapsed->elapsed()>2600){for(auto scroll:window->findChildren<QScrollArea*>())if(scroll->widget()->width()>scroll->viewport()->width()){fail("Property panel exceeds its viewport");return;}checks->append("property controls fit the visible panel");window->grab().save(folder+"/application-ui.png");window->startButton->click();*state=2;}
        else if(*state==2&&window->recording&&window->frames>=2){window->pauseButton->click();if(!window->paused){fail("Pause button did not pause");return;}*pauseAt=elapsed->elapsed();*pausedFrames=window->frames;checks->append("native start and pause buttons");window->grab().save(folder+"/application-recording.png");*state=3;}
        else if(*state==3&&elapsed->elapsed()-*pauseAt>1200){if(window->frames>*pausedFrames+1){fail("Recording continued during pause");return;}window->pauseButton->click();if(window->paused){fail("Resume failed");return;}checks->append("resume preserves the same recording");*state=4;}
        else if(*state==4){if(window->finishing&&!*finishAt)*finishAt=elapsed->elapsed();if(!window->recording&&!window->finishing&&!window->starting&&window->frames>=8){
            if(!QFileInfo::exists(window->lastVideo)){fail("Recorded MP4 missing");return;}auto files=QDir(window->options.output).entryList(QDir::Files);if(files.size()!=1||!files[0].endsWith(".mp4")){fail("Output contains unexpected files");return;}
            checks->append("frame-limit stop saves a single MP4 without photo sequence");report->insert("passed",true);report->insert("frames",double(window->frames));report->insert("video",window->lastVideo);report->insert("checks",*checks);report->insert("observed_stop_milliseconds",*finishAt?double(elapsed->elapsed()-*finishAt):0);QFile f(folder+"/ui-self-test.json");if(f.open(QIODevice::WriteOnly))f.write(QJsonDocument(*report).toJson());*done=true;window->close();app.exit(0);
        }}
    });timer->start();int result=app.exec();if(window->recording)window->closeAfterStop=false;delete window;return result;
}
int runMonitorSelfTests(const QString&folder,QApplication&app){
    QDir().mkpath(folder);auto window=new MainWindow(nullptr,folder);Scene sample;sample.name="Monitor fixture";sample.canvas={1280,720};Source color;color.type="color";color.name="Animated color";color.color="#26966c";color.rect={0,0,1280,720};sample.sources.push_back(color);Source patch;patch.type="color";patch.name="Transformed patch";patch.color="#e84545";patch.rect={1000,500,120,120};patch.rotation=37;patch.mirrorY=true;sample.sources.push_back(patch);window->scenes={sample};window->current=0;window->options.preview=true;window->options.previewFps=24;window->options.animations=true;window->options.autoRywd=false;window->options.output=folder+"/recordings";window->options.interval=2;window->options.maxFrames=0;window->options.maxMinutes=0;window->rebuildLists();window->selectScene(0);window->show();ShowWindow(reinterpret_cast<HWND>(window->winId()),SW_SHOWNORMAL);
    QTimer colors;colors.setInterval(100);int flip=0;QObject::connect(&colors,&QTimer::timeout,window,[&](){window->scene().sources[0].color=(++flip%2)?"#26966c":"#305baf";});colors.start();QTimer timer;timer.setInterval(40);QElapsedTimer elapsed;elapsed.start();int stage=0;quint64 beforePreview=0;qint64 mark=0,count=0;QImage frozen;QJsonArray checks;QJsonObject report;bool done=false;
    auto fail=[&](QString error){if(done)return;done=true;report.insert("passed",false);report.insert("error",error);report.insert("checks",checks);QFile file(folder+"/monitor-check.json");if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(report).toJson());app.exit(1);};
    QObject::connect(&timer,&QTimer::timeout,window,[&](){if(done)return;if(elapsed.elapsed()>30000){fail("monitor workflow timed out");return;}
        if(stage==0&&elapsed.elapsed()>1600){if(window->canvas->previewFrameCount()<15){fail("idle preview does not refresh continuously");return;}auto image=window->canvas->currentFrame();auto patchColor=image.pixelColor(qRound(1060./1280*image.width()),qRound(560./720*image.height()));report.insert("preview_width",image.width());report.insert("preview_height",image.height());report.insert("patch_color",patchColor.name());if(image.width()>1280||image.height()>800||patchColor.red()<150){window->grab().save(folder+"/monitor-failure.png");fail("scaled preview lost the transformed layer");return;}checks.append("continuous scaled preview keeps transformed layers aligned");report.insert("idle_preview_frames",double(window->canvas->previewFrameCount()));window->startButton->click();stage=1;}
        else if(stage==1&&window->recording&&window->frames>=1){beforePreview=window->canvas->previewFrameCount();mark=elapsed.elapsed();count=window->frames;stage=2;}
        else if(stage==2&&elapsed.elapsed()-mark>750){if(window->frames!=count||window->canvas->previewFrameCount()-beforePreview<8){fail("live previews changed the timelapse sample count");return;}checks.append("recording preview is independent of the two-second sampling interval");window->pauseButton->click();stage=3;}
        else if(stage==3&&window->paused&&window->canvas->snapshotParked()){frozen=window->canvas->pausedFrame();count=window->frames;beforePreview=window->canvas->previewFrameCount();mark=elapsed.elapsed();QTimer::singleShot(180,window,[=](){window->grab().save(folder+"/pause-flight.png");});stage=4;}
        else if(stage==4&&elapsed.elapsed()-mark>900){if(window->frames!=count||window->canvas->previewFrameCount()-beforePreview<8||window->canvas->pausedFrame()!=frozen){fail("paused thumbnail did not stay frozen while live monitoring continued");return;}checks.append("pause captures a checkpoint and keeps its parked image frozen above live preview");window->grab().save(folder+"/paused-monitor.png");window->pauseButton->click();QTimer::singleShot(180,window,[=](){window->grab().save(folder+"/resume-flight.png");});mark=elapsed.elapsed();stage=5;}
        else if(stage==5&&elapsed.elapsed()-mark>650&&!window->paused&&window->frames>count){if(window->canvas->snapshotParked()){fail("continue did not return the paused frame");return;}checks.append("continue returns the suspended frame and resumes sampling");window->stopButton->click();stage=6;}
        else if(stage==6&&!window->recording&&!window->finishing&&window->frames>0){if(!window->canvas->animationActive()){fail("successful save did not start the folder animation");return;}QTimer::singleShot(300,window,[=](){window->grab().save(folder+"/save-flight.png");});mark=elapsed.elapsed();stage=7;}
        else if(stage==7&&elapsed.elapsed()-mark>1150){if(window->canvas->animationActive()||window->canvas->snapshotParked()){fail("archive overlay did not clear");return;}checks.append("successful save folds the last frame into a temporary folder then clears it");QString error;QString id=newId();if(!RywdBridge::enqueue(window->lastVideo,id,QDateTime::currentDateTime(),error)){fail(error);return;}checks.append("saved MP4 is queued for Rywd without copying video bytes");report.insert("passed",true);report.insert("video",window->lastVideo);report.insert("id",id);report.insert("date",QDate::currentDate().toString(Qt::ISODate));report.insert("recorded_frames",double(window->frames));report.insert("preview_frames",double(window->canvas->previewFrameCount()));report.insert("inbox",RywdBridge::inbox());report.insert("checks",checks);QFile file(folder+"/monitor-check.json");if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(report).toJson());window->grab().save(folder+"/live-monitor.png");done=true;window->close();app.exit(0);}
    });timer.start();int result=app.exec();delete window;return result;
}

}
