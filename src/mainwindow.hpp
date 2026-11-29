#pragma once
#include "model.hpp"
#include "canvas.hpp"
#include <QtWidgets/QMainWindow>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <functional>
#include <atomic>
#include <QtCore/QDateTime>

class QListWidget;class QListWidgetItem;class QLabel;class QPushButton;class QSpinBox;class QDoubleSpinBox;
class QLineEdit;class QPlainTextEdit;class QComboBox;class QCheckBox;class QFontComboBox;
class QApplication;
namespace lapse {
class RenderWorker;
int runUiSelfTests(const QString&,QApplication&);
int runMonitorSelfTests(const QString&,QApplication&);
class MainWindow final:public QMainWindow {
    friend int runUiSelfTests(const QString&,QApplication&);
    friend int runMonitorSelfTests(const QString&,QApplication&);
    std::vector<Scene> scenes;
    RecordOptions options;
    int current=0;
    QString selected,projectPath,lastVideo;
    bool refreshing=false,dirtyFlag=false,busy=false,starting=false,recording=false,paused=false,finishing=false,closeAfterStop=false;
    bool previewNeeded=true;
    bool testProject=false;
    bool privacyEditing=false,pauseCheckpointPending=false;
    quint64 pauseSerial=0;QImage lastRecordedFrame;QDateTime recordStarted;QString recordId;
    std::shared_ptr<std::atomic<quint64>> privacyGeneration=std::make_shared<std::atomic<quint64>>(0);
    qint64 frames=0,skipped=0,nextDue=0,pauseStart=0,pauseTotal=0,lastPreview=0;
    QSize recordSize;
    QElapsedTimer elapsed,uptime;
    QThread thread;
    RenderWorker *worker=nullptr;
    QTimer tick,saveTimer,bridgeTimer;
    Canvas *canvas=nullptr;
    QListWidget *sceneList=nullptr,*sourceList=nullptr;
    QLabel *sceneHint=nullptr,*captureStatus=nullptr,*stats=nullptr,*warnings=nullptr,*encoderBadge=nullptr,*propertyTitle=nullptr,*bridgeStatus=nullptr;
    QPushButton *startButton=nullptr,*pauseButton=nullptr,*stopButton=nullptr,*bgButton=nullptr,*colorButton=nullptr,*privacyButton=nullptr;
    QSpinBox *canvasW=nullptr,*canvasH=nullptr,*posX=nullptr,*posY=nullptr,*sourceW=nullptr,*sourceH=nullptr,*fontSize=nullptr;
    QSpinBox *cropL=nullptr,*cropT=nullptr,*cropR=nullptr,*cropB=nullptr;
    QDoubleSpinBox *opacity=nullptr,*rotationSpin=nullptr;
    QLineEdit *sourceName=nullptr,*sourceFile=nullptr;
    QPlainTextEdit *textEdit=nullptr;
    QFontComboBox *fontBox=nullptr;
    QComboBox *fitBox=nullptr;
    QCheckBox *visibleBox=nullptr,*lockedBox=nullptr,*boldBox=nullptr,*mirrorXBox=nullptr,*mirrorYBox=nullptr;
    QWidget *sourceProperties=nullptr,*textProperties=nullptr,*transformProperties=nullptr;
    Source *source();
    Scene &scene(){return scenes.at(size_t(current));}
    void buildUi();
    void rebuildLists();
    void selectScene(int index);
    void selectSource(const QString&id);
    void refreshProperties();
    void changed(bool save=true);
    void requestFrame(bool record,bool checkpoint=false);
    void updateBridge();
    void onTick();
    void start();void stop();void pause();
    void settings();void privacySettings();void addScene();void duplicateScene();void removeScene();
    void addSource(const QString&type);void removeSource();void moveSource(int direction);
    void saveProject(bool choose=false);void openProject();void importObs();
    void load(const QJsonObject&root);QJsonObject project()const;
    void showError(const QString&message);
    void updateControls();
protected:
    void closeEvent(QCloseEvent*)override;
public:
    explicit MainWindow(QWidget*parent=nullptr,QString testingFolder={});
    ~MainWindow()override;
};
int runSelfTests(const QString&folder,QApplication &application);
}
