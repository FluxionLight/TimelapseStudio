#include "capture.hpp"
#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QSet>
#include <QtGui/QPainter>
#include <QtGui/QFontMetrics>
#include <windows.h>
#include <dwmapi.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <mutex>
#include <map>
#include <set>
#include <atomic>
#include <cmath>
#include <thread>
#include <condition_variable>
#include <algorithm>
#include <QtGui/QTransform>

using Microsoft::WRL::ComPtr;
namespace WGC=winrt::Windows::Graphics::Capture;
namespace DX=winrt::Windows::Graphics::DirectX;
namespace D3D=winrt::Windows::Graphics::DirectX::Direct3D11;
namespace lapse {
namespace {
QString processName(HWND window) {
    DWORD pid=0; GetWindowThreadProcessId(window,&pid);
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    wchar_t path[32768]; DWORD size=32768;
    QString result;
    if(process) { if(QueryFullProcessImageNameW(process,0,path,&size)) result=QString::fromWCharArray(path,size); CloseHandle(process); }
    return result;
}
BOOL CALLBACK enumMonitor(HMONITOR monitor,HDC,LPRECT,std::intptr_t data) {
    auto &result=*reinterpret_cast<std::vector<Device>*>(data);
    MONITORINFOEXW info{}; info.cbSize=sizeof(info); GetMonitorInfoW(monitor,&info);
    QSize size(info.rcMonitor.right-info.rcMonitor.left,info.rcMonitor.bottom-info.rcMonitor.top);
    result.push_back({QString::fromWCharArray(info.szDevice),QString("屏幕 %1 · %2 × %3%4").arg(result.size()+1).arg(size.width()).arg(size.height()).arg((info.dwFlags&MONITORINFOF_PRIMARY)?" · 主屏":""),{}, {},size});
    return TRUE;
}
BOOL CALLBACK enumWindow(HWND window,LPARAM data) {
    if(!IsWindowVisible(window)||GetWindow(window,GW_OWNER)) return TRUE;
    DWORD pid=0; GetWindowThreadProcessId(window,&pid); if(pid==GetCurrentProcessId()) return TRUE;
    BOOL cloaked=FALSE; DwmGetWindowAttribute(window,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)); if(cloaked)return TRUE;
    wchar_t title[1024]; if(!GetWindowTextW(window,title,1024))return TRUE;
    RECT rect{}; GetWindowRect(window,&rect); if(rect.right-rect.left<40||rect.bottom-rect.top<40)return TRUE;
    auto &result=*reinterpret_cast<std::vector<Device>*>(data);
    QString name=QString::fromWCharArray(title),process=processName(window);
    result.push_back({QString::number(reinterpret_cast<quintptr>(window)),name,name,process,{rect.right-rect.left,rect.bottom-rect.top}});
    return TRUE;
}
struct MonitorSearch { QString target; HMONITOR monitor=nullptr; };
BOOL CALLBACK findMonitor(HMONITOR monitor,HDC,LPRECT,std::intptr_t data) {
    auto &s=*reinterpret_cast<MonitorSearch*>(data); MONITORINFOEXW info{}; info.cbSize=sizeof(info); GetMonitorInfoW(monitor,&info);
    if(s.target==QString::fromWCharArray(info.szDevice)) {s.monitor=monitor;return FALSE;}return TRUE;
}
struct Graphics {
    ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context; D3D::IDirect3DDevice winrtDevice{nullptr};
    Graphics() {
        UINT flags=D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        winrt::check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,flags,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context));
        ComPtr<ID3D11Multithread> multithread;winrt::check_hresult(context.As(&multithread));multithread->SetMultithreadProtected(TRUE);
        ComPtr<IDXGIDevice> dxgi; winrt::check_hresult(device.As(&dxgi));
        winrt::com_ptr<IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(),inspectable.put()));
        winrtDevice=inspectable.as<D3D::IDirect3DDevice>();
    }
};
#include "desktop_capture.hpp"
class DesktopCapture:public std::enable_shared_from_this<DesktopCapture> {
    std::shared_ptr<Graphics> graphics;
    WGC::GraphicsCaptureItem item{nullptr}; WGC::Direct3D11CaptureFramePool pool{nullptr};
    WGC::GraphicsCaptureSession session{nullptr}; WGC::Direct3D11CaptureFrame latest{nullptr};
    winrt::event_token arrival{}; std::mutex mutex;
    ComPtr<ID3D11Texture2D> staging; QSize stagingSize; winrt::Windows::Graphics::SizeInt32 poolSize{};
    bool stopped=false,recreating=false; HWND hwnd=nullptr;
    static void closeFrame(WGC::Direct3D11CaptureFrame &frame) noexcept {try{if(frame)frame.Close();}catch(...){}frame=nullptr;}
public:
    static std::shared_ptr<DesktopCapture> create(std::shared_ptr<Graphics> g,const Source&s) {
        auto capture=std::shared_ptr<DesktopCapture>(new DesktopCapture);
        capture->graphics=g;
        if(!WGC::GraphicsCaptureSession::IsSupported())throw std::runtime_error("Windows Graphics Capture unavailable");
        auto factory=winrt::get_activation_factory<WGC::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
        if(s.type=="window") {
            HWND window=reinterpret_cast<HWND>(s.target.toULongLong());
            bool identityMatches=IsWindow(window);
            if(identityMatches&&!s.process.isEmpty())identityMatches=processName(window).compare(s.process,Qt::CaseInsensitive)==0;
            else if(identityMatches&&!s.title.isEmpty()){wchar_t title[1024];GetWindowTextW(window,title,1024);identityMatches=QString::fromWCharArray(title)==s.title;}
            if(!identityMatches) {
                window=nullptr;
                for(const auto&w:windows()) if(w.title==s.title&&(s.process.isEmpty()||w.process.compare(s.process,Qt::CaseInsensitive)==0)) {window=reinterpret_cast<HWND>(w.id.toULongLong());break;}
            }
            if(!window)throw std::runtime_error("Window not found");
            capture->hwnd=window;
            winrt::check_hresult(factory->CreateForWindow(window,winrt::guid_of<WGC::GraphicsCaptureItem>(),winrt::put_abi(capture->item)));
        } else {
            MonitorSearch search{s.target}; EnumDisplayMonitors(nullptr,nullptr,findMonitor,reinterpret_cast<LPARAM>(&search));
            if(!search.monitor)throw std::runtime_error("Monitor not found");
            winrt::check_hresult(factory->CreateForMonitor(search.monitor,winrt::guid_of<WGC::GraphicsCaptureItem>(),winrt::put_abi(capture->item)));
        }
        capture->poolSize=capture->item.Size();
        capture->pool=WGC::Direct3D11CaptureFramePool::CreateFreeThreaded(g->winrtDevice,DX::DirectXPixelFormat::B8G8R8A8UIntNormalized,3,capture->poolSize);
        std::weak_ptr<DesktopCapture> weak=capture;
        capture->arrival=capture->pool.FrameArrived([weak](auto const&sender,auto const&) {
            auto self=weak.lock(); if(!self)return;
            try {
                auto frame=sender.TryGetNextFrame(); if(!frame)return;
                WGC::Direct3D11CaptureFrame old{nullptr};
                {
                    std::lock_guard<std::mutex> guard(self->mutex);
                    if(self->stopped||self->recreating)old=std::move(frame);
                    else {old=std::move(self->latest);self->latest=std::move(frame);}
                }
                // Capture callbacks can hold a D3D lock. Never call WinRT/D3D while holding our mutex.
                closeFrame(old);
            }catch(...){}
        });
        capture->session=capture->pool.CreateCaptureSession(capture->item);
        try {
            if(winrt::Windows::Foundation::Metadata::ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession",L"IsBorderRequired")) {
                static const bool requested=[](){try{WGC::GraphicsCaptureAccess::RequestAccessAsync(WGC::GraphicsCaptureAccessKind::Borderless).get();}catch(...){}return true;}();
                (void)requested;capture->session.IsBorderRequired(false);
            }
        }catch(...){}
        try{capture->session.IsCursorCaptureEnabled(s.cursor);}catch(...){}
        capture->session.StartCapture(); return capture;
    }
    void stop() noexcept {
        WGC::Direct3D11CaptureFrame old{nullptr};
        {std::lock_guard<std::mutex> guard(mutex);if(stopped)return;stopped=true;old=std::move(latest);}
        try{if(pool)pool.FrameArrived(arrival);}catch(...){}
        closeFrame(old);
        try{if(session)session.Close();}catch(...){}
        try{if(pool)pool.Close();}catch(...){}
    }
    ~DesktopCapture(){stop();}
    QImage image(QString &warning) {
        if(hwnd&&!IsWindow(hwnd))throw std::runtime_error("Window closed");
        if(hwnd&&IsIconic(hwnd))warning="窗口已最小化，使用最近一帧";
        WGC::Direct3D11CaptureFrame frame{nullptr};
        {std::lock_guard<std::mutex> guard(mutex);if(stopped)return {};frame=std::move(latest);}
        if(!frame)return {};
        struct Lease {WGC::Direct3D11CaptureFrame &frame;~Lease(){closeFrame(frame);}} lease{frame};
        try {
            auto access=frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            ComPtr<ID3D11Texture2D> texture; winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(&texture)));
            D3D11_TEXTURE2D_DESC desc{}; texture->GetDesc(&desc);
            auto content=frame.ContentSize(); int w=qMin(int(desc.Width),content.Width),h=qMin(int(desc.Height),content.Height);
            if(w<=0||h<=0)return {};
            if(!staging||stagingSize!=QSize(desc.Width,desc.Height)) {
                desc.BindFlags=0;desc.MiscFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.ArraySize=1;desc.MipLevels=1;
                staging.Reset(); winrt::check_hresult(graphics->device->CreateTexture2D(&desc,nullptr,&staging)); stagingSize={int(desc.Width),int(desc.Height)};
            }
            graphics->context->CopyResource(staging.Get(),texture.Get());
            D3D11_MAPPED_SUBRESOURCE map{}; winrt::check_hresult(graphics->context->Map(staging.Get(),0,D3D11_MAP_READ,0,&map));
            QImage result(w,h,QImage::Format_ARGB32);
            for(int y=0;y<h;y++)memcpy(result.scanLine(y),static_cast<const uchar*>(map.pData)+y*map.RowPitch,size_t(w)*4);
            graphics->context->Unmap(staging.Get(),0);
            if(content.Width>0&&content.Height>0&&(content.Width!=poolSize.Width||content.Height!=poolSize.Height)) {
                closeFrame(frame);WGC::Direct3D11CaptureFrame old{nullptr};
                {std::lock_guard<std::mutex> guard(mutex);recreating=true;old=std::move(latest);}
                closeFrame(old);
                try {pool.Recreate(graphics->winrtDevice,DX::DirectXPixelFormat::B8G8R8A8UIntNormalized,3,content);poolSize=content;}
                catch(...){std::lock_guard<std::mutex> guard(mutex);recreating=false;throw;}
                {std::lock_guard<std::mutex> guard(mutex);recreating=false;}
            }
            return result;
        } catch(...) {warning="窗口已关闭或采集暂不可用";return {};}
    }
};
struct CameraState {
    std::mutex mutex; ComPtr<IMFSourceReader> reader; ComPtr<IMFMediaSource> source; ComPtr<IMFSample> sample;
    GUID subtype{}; UINT32 width=0,height=0; LONG stride=0; bool stopped=false; HRESULT error=S_OK;
    ~CameraState(){if(source)source->Shutdown();}
};
class CameraCallback final:public IMFSourceReaderCallback {
    std::atomic<ULONG> refs{1}; std::weak_ptr<CameraState> weak;
public:
    explicit CameraCallback(std::weak_ptr<CameraState> s):weak(std::move(s)){}
    STDMETHODIMP QueryInterface(REFIID iid,void**out)override { if(!out)return E_POINTER;*out=nullptr;if(iid==__uuidof(IUnknown)||iid==__uuidof(IMFSourceReaderCallback)){*out=static_cast<IMFSourceReaderCallback*>(this);AddRef();return S_OK;}return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef()override{return ++refs;}
    STDMETHODIMP_(ULONG) Release()override{ULONG n=--refs;if(!n)delete this;return n;}
    STDMETHODIMP OnReadSample(HRESULT status,DWORD,DWORD flags,LONGLONG,IMFSample *sample)override {
        auto s=weak.lock();if(!s)return S_OK;ComPtr<IMFSourceReader> reader;
        {std::lock_guard<std::mutex>lock(s->mutex);if(s->stopped)return S_OK;s->error=status;if(sample)s->sample=sample;if(SUCCEEDED(status)&&!(flags&MF_SOURCE_READERF_ENDOFSTREAM))reader=s->reader;}
        if(reader)reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,nullptr,nullptr,nullptr,nullptr);
        return S_OK;
    }
    STDMETHODIMP OnEvent(DWORD,IMFMediaEvent*)override{return S_OK;}
    STDMETHODIMP OnFlush(DWORD)override{return S_OK;}
};
inline int clampColor(int v){return qBound(0,v,255);}
inline QRgb yuv(int y,int u,int v){int c=qMax(0,y-16),d=u-128,e=v-128;return qRgb(clampColor((298*c+409*e+128)>>8),clampColor((298*c-100*d-208*e+128)>>8),clampColor((298*c+516*d+128)>>8));}
class CameraCapture {
    std::shared_ptr<CameraState> state=std::make_shared<CameraState>();
public:
    explicit CameraCapture(const Source &s) {
        ComPtr<IMFAttributes> attributes;winrt::check_hresult(MFCreateAttributes(&attributes,3));
        attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
        attributes->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,reinterpret_cast<LPCWSTR>(s.target.utf16()));
        winrt::check_hresult(MFCreateDeviceSource(attributes.Get(),&state->source));
        ComPtr<IMFAttributes> options;MFCreateAttributes(&options,3);
        auto callback=new CameraCallback(state);options->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK,callback);callback->Release();
        options->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS,TRUE);
        winrt::check_hresult(MFCreateSourceReaderFromMediaSource(state->source.Get(),options.Get(),&state->reader));
        ComPtr<IMFMediaType> best;long long bestScore=-1;
        for(DWORD i=0;;i++) {
            ComPtr<IMFMediaType> type;if(FAILED(state->reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,i,&type)))break;
            GUID subtype;UINT32 w=0,h=0,n=0,d=1;type->GetGUID(MF_MT_SUBTYPE,&subtype);MFGetAttributeSize(type.Get(),MF_MT_FRAME_SIZE,&w,&h);MFGetAttributeRatio(type.Get(),MF_MT_FRAME_RATE,&n,&d);
            int rank=subtype==MFVideoFormat_MJPG?4:subtype==MFVideoFormat_YUY2?3:subtype==MFVideoFormat_NV12?2:subtype==MFVideoFormat_RGB32?1:0;
            if(!rank||!w||!h||w>1920||h>1080)continue;
            long long score=rank*100000000LL+qint64(w)*h-(d&&n/d>30?5000000:0);
            if(score>bestScore){best=type;bestScore=score;}
        }
        if(!best)throw std::runtime_error("No compatible camera format");
        winrt::check_hresult(state->reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,nullptr,best.Get()));
        best->GetGUID(MF_MT_SUBTYPE,&state->subtype);MFGetAttributeSize(best.Get(),MF_MT_FRAME_SIZE,&state->width,&state->height);
        UINT32 stride=0;if(SUCCEEDED(best->GetUINT32(MF_MT_DEFAULT_STRIDE,&stride)))state->stride=LONG(stride);
        if(!state->stride)MFGetStrideForBitmapInfoHeader(state->subtype.Data1,state->width,&state->stride);
        winrt::check_hresult(state->reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,nullptr,nullptr,nullptr,nullptr));
    }
    ~CameraCapture() {
        {std::lock_guard<std::mutex>lock(state->mutex);state->stopped=true;}
        if(state->reader)state->reader->Flush(MF_SOURCE_READER_ALL_STREAMS);
        if(state->source)state->source->Shutdown();state->reader.Reset();state->source.Reset();
    }
    QImage image(QString &warning) {
        ComPtr<IMFSample> sample;{std::lock_guard<std::mutex>lock(state->mutex);sample=state->sample;if(FAILED(state->error))warning="摄像头读取失败或被其他应用占用";}
        if(!sample)return {};
        ComPtr<IMFMediaBuffer> buffer;if(FAILED(sample->ConvertToContiguousBuffer(&buffer)))return {};
        BYTE *data=nullptr;DWORD length=0;if(FAILED(buffer->Lock(&data,nullptr,&length)))return {};
        QImage result;const int w=state->width,h=state->height;const auto type=state->subtype;
        if(type==MFVideoFormat_MJPG)result=QImage::fromData(data,int(length),"JPG").convertToFormat(QImage::Format_ARGB32);
        else {
            int stride=std::abs(state->stride);if(!stride)stride=(type==MFVideoFormat_YUY2?w*2:type==MFVideoFormat_NV12?w:w*4);
            const size_t required=type==MFVideoFormat_NV12?size_t(stride)*h*3/2:size_t(stride)*h;
            if(length>=required) {
                result=QImage(w,h,QImage::Format_ARGB32);
                for(int y=0;y<h;y++) {
                    auto dest=reinterpret_cast<QRgb*>(result.scanLine(y));const BYTE *row=data+size_t(y)*stride;
                    if(type==MFVideoFormat_RGB32){if(state->stride<0)row=data+size_t(h-1-y)*stride;memcpy(dest,row,w*4);for(int x=0;x<w;x++)dest[x]|=0xff000000;}
                    else if(type==MFVideoFormat_YUY2)for(int x=0;x+1<w;x+=2){int i=x*2;dest[x]=yuv(row[i],row[i+1],row[i+3]);dest[x+1]=yuv(row[i+2],row[i+1],row[i+3]);}
                    else if(type==MFVideoFormat_NV12){const BYTE*uv=data+size_t(stride)*h+size_t(y/2)*stride;for(int x=0;x<w;x++)dest[x]=yuv(row[x],uv[x&~1],uv[(x&~1)+1]);}
                }
            }
        }
        buffer->Unlock();return result;
    }
};
}
std::vector<Device> screens(){std::vector<Device>r;EnumDisplayMonitors(nullptr,nullptr,enumMonitor,reinterpret_cast<LPARAM>(&r));return r;}
std::vector<Device> windows(){std::vector<Device>r;EnumWindows(enumWindow,reinterpret_cast<LPARAM>(&r));return r;}
std::vector<Device> cameras() {
    std::vector<Device> result;ComPtr<IMFAttributes>a;MFCreateAttributes(&a,1);a->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    IMFActivate **devices=nullptr;UINT32 count=0;if(FAILED(MFEnumDeviceSources(a.Get(),&devices,&count)))return result;
    for(UINT32 i=0;i<count;i++) {
        wchar_t *name=nullptr,*link=nullptr;UINT32 n=0,l=0;
        devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME,&name,&n);devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,&link,&l);
        if(name&&link)result.push_back({QString::fromWCharArray(link,l),QString::fromWCharArray(name,n),{},{},{}});
        CoTaskMemFree(name);CoTaskMemFree(link);devices[i]->Release();
    }
    CoTaskMemFree(devices);return result;
}
struct CaptureManager::Impl {
    std::shared_ptr<Graphics> graphics;
    std::map<QString,std::unique_ptr<DuplicationCapture>> screens;
    std::set<QString> refreshScreens;
    std::unique_ptr<PrivacyTracker> privacy;QByteArray privacySignature;
    std::map<QString,std::shared_ptr<DesktopCapture>> desktop;
    std::map<QString,std::unique_ptr<CameraCapture>> camera;
    std::map<QString,QImage> last;
    std::map<QString,qint64> failed;
    std::map<QString,std::pair<qint64,QImage>> images;
    bool apartment=false;
    Impl(){winrt::init_apartment(winrt::apartment_type::multi_threaded);apartment=true;}
    void clearDesktop(){for(auto &[key,capture]:desktop)capture->stop();desktop.clear();}
    void removeDesktop(const QString&key){auto it=desktop.find(key);if(it!=desktop.end()){it->second->stop();desktop.erase(it);}}
    ~Impl(){privacy.reset();screens.clear();camera.clear();clearDesktop();graphics.reset();if(apartment)winrt::uninit_apartment();}
    QImage get(const Source &s,QString &warning,bool secure=false,bool preview=false) {
        QString key=s.type+"|"+s.target+"|"+QString::number(s.cursor);
        if(s.type=="image") {
            QFileInfo f(s.file);qint64 stamp=f.lastModified().toMSecsSinceEpoch();auto &entry=images[s.id];
            if(stamp!=entry.first||entry.second.isNull()){entry={stamp,QImage(s.file)};}
            if(entry.second.isNull())warning="图片不存在或无法读取";return entry.second;
        }
        QImage image;const qint64 now=QDateTime::currentMSecsSinceEpoch();
        if(failed.count(key)&&now-failed[key]<5000){warning="来源暂不可用，稍后自动重试";return secure?QImage():last[key];}
        try {
            if(s.type=="camera") {if(!camera.count(key))camera[key]=std::make_unique<CameraCapture>(s);image=camera[key]->image(warning);}
            else if(s.type=="screen"){if(!screens.count(key))screens[key]=std::make_unique<DuplicationCapture>(s);image=screens[key]->image(secure,s.cursor,preview?0:100);}
            else {
                if(!graphics)graphics=std::make_shared<Graphics>();
                if(!desktop.count(key))desktop[key]=DesktopCapture::create(graphics,s);
                image=desktop[key]->image(warning);
            }
        }catch(const winrt::hresult_error &e){warning="来源暂不可用（"+QString::number(quint32(e.code()),16)+"），请检查窗口或摄像头";failed[key]=now;camera.erase(key);screens.erase(key);removeDesktop(key);}
        catch(...){warning=s.type=="camera"?"摄像头无法打开，可能被占用或不支持当前格式":"未找到窗口或屏幕，请重新选择";failed[key]=now;camera.erase(key);screens.erase(key);removeDesktop(key);}
        if(!image.isNull()){if(!secure)last[key]=image;}
        else {if(!secure)image=last[key];if(warning.isEmpty()&&image.isNull())warning="正在连接来源…";}
        return image;
    }
};
CaptureManager::CaptureManager():d(std::make_unique<Impl>()){}
CaptureManager::~CaptureManager()=default;
void CaptureManager::release(){d->camera.clear();d->screens.clear();d->refreshScreens.clear();d->privacy.reset();d->privacySignature.clear();d->clearDesktop();d->last.clear();d->failed.clear();d->images.clear();}
Rendered CaptureManager::render(const Scene &scene,QSize output,const PrivacyOptions&privacy,QSize previewLimit) {
    auto signature=QJsonDocument(privacy.json()).toJson(QJsonDocument::Compact);
    if(signature!=d->privacySignature){d->screens.clear();d->refreshScreens.clear();d->clearDesktop();d->last.clear();d->failed.clear();d->privacy.reset();if(privacy.active())d->privacy=std::make_unique<PrivacyTracker>(privacy);d->privacySignature=signature;}
    Rendered result;QSize size=scene.canvas;if(size.isEmpty())size={1920,1080};
    QSize finalSize=output.isValid()?output:size;QSize target=finalSize;if(previewLimit.isValid())target.scale(previewLimit,Qt::KeepAspectRatio);double scale=previewLimit.isValid()?qMin(1.,qMin(double(target.width())/finalSize.width(),double(target.height())/finalSize.height())):1.;QSize paintSize(qMax(1,qRound(size.width()*scale)),qMax(1,qRound(size.height()*scale)));
    result.image=QImage(paintSize,QImage::Format_ARGB32);result.image.fill(scene.background);
    QTransform base;base.scale(double(paintSize.width())/size.width(),double(paintSize.height())/size.height());
    QPainter painter(&result.image);painter.setWorldTransform(base);painter.setRenderHint(QPainter::SmoothPixmapTransform);painter.setRenderHint(QPainter::TextAntialiasing);
    std::set<QString> active,imageIds;int captureSources=0,readySources=0;
    for(auto s:scene.sources) {
        if(!s.visible)continue;
        painter.save();painter.setOpacity(s.opacity);
        auto place=[&](){painter.setWorldTransform(sourceTransform(s)*base);painter.setClipRect(s.rect);};
        if(s.type=="text") {
            place();QString text=s.text;
            if(!s.file.isEmpty()){QFile file(s.file);if(file.open(QIODevice::ReadOnly))text=QString::fromUtf8(file.read(1024*1024));else result.warnings<<s.name+"：字幕文件无法读取";}
            const auto now=QDateTime::currentDateTime();text.replace("{time}",now.toString("HH:mm:ss")).replace("{date}",now.toString("yyyy-MM-dd"));
            QFont font(s.font);font.setPixelSize(s.fontSize);font.setBold(s.bold);painter.setFont(font);
            painter.setPen(QColor(0,0,0,180));painter.drawText(s.rect.translated(2,2),Qt::AlignLeft|Qt::AlignTop|Qt::TextWordWrap,text);
            painter.setPen(QColor(s.color));painter.drawText(s.rect,Qt::AlignLeft|Qt::AlignTop|Qt::TextWordWrap,text);
        } else if(s.type=="color"){place();painter.fillRect(s.rect,QColor(s.color));}
        else {
            if(s.type=="image")imageIds.insert(s.id);else captureSources++;
            QString key=s.type+"|"+s.target+"|"+QString::number(s.cursor);active.insert(key);QString warning;
            bool secure=d->privacy&&(s.type=="screen"||s.type=="window");PrivacyTracker::View before;if(secure){before=d->privacy->view();DwmFlush();if(s.type=="screen"&&d->refreshScreens.count(key)&&before.reliable&&before.stable&&!before.systemPreview&&GetTickCount64()-before.lastChange>=500){d->screens.erase(key);d->failed.erase(key);d->refreshScreens.erase(key);}}
            QImage image=d->get(s,warning,secure,previewLimit.isValid());
            if(secure){
                std::this_thread::sleep_for(std::chrono::milliseconds(20));auto after=d->privacy->view();
                bool uncertain=!before.reliable||!after.reliable;bool transition=!before.stable||!after.stable||before.revision!=after.revision||before.regions!=after.regions||GetTickCount64()-after.lastChange<500;
                QRect display=s.type=="screen"?monitorRect(s.target):QRect();
                if(image.isNull()){image=d->last[key];if(image.isNull()){QSize fallback=display.isValid()?display.size():s.rect.size().toSize();image=QImage(fallback.expandedTo(QSize(8,8)),QImage::Format_ARGB32);image.fill(QColor(privacy.color));}}
                QColor color(privacy.color);if(!color.isValid())color=QColor("#10131a");color.setAlpha(255);int covered=0;QPainter cover(&image);
                if(s.type=="screen"){
                    if(uncertain||transition||before.systemPreview||after.systemPreview||!display.isValid()){cover.fillRect(image.rect(),color);d->refreshScreens.insert(key);result.warnings<<"隐私保护：窗口切换或状态待确认，已整屏遮盖";}
                    else for(auto bounds:after.regions){if(!bounds.intersects(display))continue;QRect clipped=bounds.intersected(display);QRectF target((clipped.x()-display.x())*double(image.width())/display.width(),(clipped.y()-display.y())*double(image.height())/display.height(),clipped.width()*double(image.width())/display.width(),clipped.height()*double(image.height())/display.height());cover.fillRect(target.toAlignedRect(),color);covered++;}
                }else if(uncertain||d->privacy->protects(s)){cover.fillRect(image.rect(),color);covered++;}
                cover.end();d->last[key]=image;if(covered)result.warnings<<QString("隐私保护：已纯色遮盖 %1 个窗口区域").arg(covered);
                if(warning=="正在连接来源…")warning.clear();
            }
            if(!warning.isEmpty())result.warnings<<s.name+"："+warning;
            if(!image.isNull()) {
                if(s.type!="image")readySources++;
                QRect crop(s.cropLeft,s.cropTop,image.width()-s.cropLeft-s.cropRight,image.height()-s.cropTop-s.cropBottom);crop=crop.intersected(image.rect());
                if(crop.width()>0&&crop.height()>0) {
                    if(s.autoSize){s.rect=fitRotatedRect(QRectF(QPointF(),crop.size()),s.rotation,s.rect);result.fittedRects.insert(s.id,s.rect);}
                    place();
                    QRectF target=s.rect;
                    if(s.fit!="stretch") {
                        QSizeF scaled=crop.size();scaled.scale(s.rect.size(),s.fit=="cover"?Qt::KeepAspectRatioByExpanding:Qt::KeepAspectRatio);
                        target=QRectF(s.rect.center()-QPointF(scaled.width()/2,scaled.height()/2),scaled);
                    }
                    painter.drawImage(target,image,crop);
                }
            } else {
                place();painter.fillRect(s.rect,QColor("#202834"));painter.setPen(QColor("#8d9caf"));
                QFont font("Microsoft YaHei");font.setPixelSize(qMax(14,qMin(36,int(s.rect.height()/10))));painter.setFont(font);
                painter.drawText(s.rect.adjusted(12,12,-12,-12),Qt::AlignCenter|Qt::TextWordWrap,s.name+"\n"+warning);
            }
        }
        painter.restore();
    }
    painter.end();
    result.awaitingCapture=captureSources>0&&readySources==0;
    for(auto it=d->desktop.begin();it!=d->desktop.end();)if(!active.count(it->first)){d->last.erase(it->first);it->second->stop();it=d->desktop.erase(it);}else ++it;
    for(auto it=d->screens.begin();it!=d->screens.end();)if(!active.count(it->first)){d->last.erase(it->first);it=d->screens.erase(it);}else ++it;
    for(auto it=d->camera.begin();it!=d->camera.end();)if(!active.count(it->first)){d->last.erase(it->first);it=d->camera.erase(it);}else ++it;
    for(auto it=d->images.begin();it!=d->images.end();)if(!imageIds.count(it->first))it=d->images.erase(it);else ++it;
    QSize destination(qMax(1,qRound(finalSize.width()*scale)),qMax(1,qRound(finalSize.height()*scale)));
    if(destination!=result.image.size()) {
        QImage scaled(destination,QImage::Format_ARGB32);scaled.fill(Qt::black);QPainter p(&scaled);p.setRenderHint(QPainter::SmoothPixmapTransform);
        QSize fit=result.image.size();fit.scale(destination,Qt::KeepAspectRatio);p.drawImage(QRect(QPoint((destination.width()-fit.width())/2,(destination.height()-fit.height())/2),fit),result.image);
        result.image=std::move(scaled);
    }
    result.warnings.removeDuplicates();return result;
}
}
