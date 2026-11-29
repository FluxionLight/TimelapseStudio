#include "mainwindow.hpp"
#include <QtWidgets/QApplication>
#include <QtWidgets/QStyleFactory>
#include <QtCore/QFile>
#include <QtCore/QDir>
#include <QtCore/QDateTime>
#include <QtGui/QPainter>
#include <QtGui/QIcon>
#include <QtGui/QScreen>
#include <windows.h>
#include <shellapi.h>
#include <mfapi.h>
#include <cstdio>
#include <vector>

namespace {
void logHandler(QtMsgType type,const QMessageLogContext&,const QString&message){
    if(type==QtDebugMsg)return;
    QFile f(QCoreApplication::applicationDirPath()+"/data/app.log");
    if(f.size()>512000){f.remove();}
    if(f.open(QIODevice::Append|QIODevice::Text))f.write((QDateTime::currentDateTime().toString(Qt::ISODate)+" "+message+"\n").toUtf8());
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);MFStartup(MF_VERSION);
    int argumentCount=0;auto wideArguments=CommandLineToArgvW(GetCommandLineW(),&argumentCount);
    std::vector<QByteArray> encoded;encoded.reserve(argumentCount);
    for(int i=0;i<argumentCount;i++)encoded.push_back(QString::fromWCharArray(wideArguments[i]).toUtf8());
    LocalFree(wideArguments);std::vector<char*> arguments;for(auto &a:encoded)arguments.push_back(a.data());arguments.push_back(nullptr);
    QApplication app(argumentCount,arguments.data());app.setApplicationName("TimelapseStudio");app.setOrganizationName("TimelapseStudio");
    app.setApplicationVersion("0.2.0");app.setStyle(QStyleFactory::create("Fusion"));
    QFont font("Microsoft YaHei UI",10);app.setFont(font);
    app.setStyleSheet(R"(
        QWidget { background:#19212d; color:#dce5ef; font-size:13px; }
        QMainWindow, QMenuBar, QStatusBar { background:#151c26; }
        QMenuBar::item { padding:7px 14px; background:transparent; }
        QMenuBar::item:selected, QMenu::item:selected { background:#2c3a4c; }
        QMenu { background:#222d3b; border:1px solid #3d4b5e; padding:5px; }
        QMenu::item { padding:7px 28px; }
        QLabel#brand {font-size:27px; font-weight:700; color:#69d8c5; padding-right:14px;}
        QLabel#heading {font-size:14px; font-weight:600; padding:4px 0;}
        QLabel#muted {color:#8d9db1;font-size:12px;}
        QLabel#badge {background:#203a3a;color:#8fe3d4;padding:7px 12px;border-radius:6px;font-size:12px;}
        QLabel#warning {color:#d7b682;font-size:12px;}
        QLabel#estimate {background:#202f3a;color:#b8d7d5;padding:14px;border-radius:8px;}
        QPushButton {background:#2a3647;border:1px solid #39485e;border-radius:6px;padding:7px 12px;min-height:20px;}
        QPushButton:hover {background:#34465b;border-color:#5a7491;}
        QPushButton:pressed {background:#203046;}
        QPushButton:disabled {background:#242c36;color:#627084;border-color:#303b48;}
        QPushButton#recordButton {background:#2fbaa4;color:#071e1b;border:0;font-weight:700;padding:10px 22px;}
        QPushButton#recordButton:hover {background:#5bd1bd;}
        QLineEdit, QPlainTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {background:#111923;border:1px solid #344458;border-radius:5px;padding:6px;selection-background-color:#257e78;}
        QLineEdit:focus, QPlainTextEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus {border-color:#55c6b3;}
        QComboBox QAbstractItemView {background:#202d3c;selection-background-color:#2b6462;}
        QListWidget {background:#151d28;border:1px solid #2c394c;border-radius:7px;outline:none;padding:4px;}
        QListWidget::item {border-radius:5px;padding:5px;}
        QListWidget::item:selected {background:#244d4c;color:#d8fff7;}
        QListWidget::item:hover {background:#233247;}
        QScrollArea {border:0;}
        QScrollBar:vertical {background:#18212d;width:9px;margin:0;}
        QScrollBar::handle:vertical {background:#405168;border-radius:4px;min-height:25px;}
        QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
        QSplitter::handle {background:#111923;width:3px;}
        QFrame#recordBar {background:#202d3b;border:1px solid #34465a;border-radius:10px;}
        QFrame#recordBar QLabel {background:transparent;}
        QToolTip {background:#243344;color:#e2eef7;border:1px solid #51677f;padding:6px;}
        QStatusBar {color:#8393a8;font-size:12px;}
        QCheckBox {spacing:7px;}
    )");
    QPixmap icon(64,64);icon.fill(Qt::transparent);{QPainter p(&icon);p.setRenderHint(QPainter::Antialiasing);p.setBrush(QColor("#2fbaa4"));p.setPen(Qt::NoPen);p.drawRoundedRect(QRectF(1,1,62,62),15,15);p.setPen(QPen(QColor("#092b29"),5,Qt::SolidLine,Qt::RoundCap));p.drawEllipse(QPointF(32,32),19,19);p.drawLine(QPointF(32,32),QPointF(32,20));p.drawLine(QPointF(32,32),QPointF(43,36));}app.setWindowIcon(QIcon(icon));
    QDir().mkpath(QCoreApplication::applicationDirPath()+"/data");qInstallMessageHandler(logHandler);
    int result;
    if(app.arguments().contains("--monitor-self-test")){int index=app.arguments().indexOf("--monitor-self-test");QString folder=index+1<app.arguments().size()?app.arguments()[index+1]:QCoreApplication::applicationDirPath()+"/qa/monitor";result=lapse::runMonitorSelfTests(folder,app);}
    else if(app.arguments().contains("--ui-self-test")){int index=app.arguments().indexOf("--ui-self-test");QString folder=index+1<app.arguments().size()?app.arguments()[index+1]:QCoreApplication::applicationDirPath()+"/qa/ui-run";result=lapse::runUiSelfTests(folder,app);}
    else if(app.arguments().contains("--self-test")){int index=app.arguments().indexOf("--self-test");QString folder=index+1<app.arguments().size()?app.arguments()[index+1]:QCoreApplication::applicationDirPath()+"/qa/run";result=lapse::runSelfTests(folder,app);}
    else {lapse::MainWindow window;if(auto screen=QGuiApplication::primaryScreen()){auto available=screen->availableGeometry();window.resize(qMin(1380,available.width()-60),qMin(860,available.height()-60));}window.show();ShowWindow(reinterpret_cast<HWND>(window.winId()),SW_SHOWNORMAL);result=app.exec();}
    MFShutdown();CoUninitialize();return result;
}
