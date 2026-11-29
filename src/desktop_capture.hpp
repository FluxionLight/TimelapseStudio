// Included by capture.cpp inside its private namespace.
class DuplicationCapture {
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> duplication;ComPtr<ID3D11Texture2D> staging;
    DXGI_OUTPUT_DESC description{};QSize stagingSize;QImage latest;
    std::vector<BYTE> pointer;DXGI_OUTDUPL_POINTER_SHAPE_INFO shape{};bool pointerVisible=false;
public:
    explicit DuplicationCapture(const Source&s){
        ComPtr<IDXGIFactory1> factory;winrt::check_hresult(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> chosen;ComPtr<IDXGIOutput> output;
        for(UINT a=0;!output;a++){
            ComPtr<IDXGIAdapter1> adapter;HRESULT adapterStatus=factory->EnumAdapters1(a,&adapter);if(adapterStatus==DXGI_ERROR_NOT_FOUND)break;winrt::check_hresult(adapterStatus);
            for(UINT n=0;;n++){ComPtr<IDXGIOutput> candidate;HRESULT outputStatus=adapter->EnumOutputs(n,&candidate);if(outputStatus==DXGI_ERROR_NOT_FOUND)break;winrt::check_hresult(outputStatus);DXGI_OUTPUT_DESC desc{};if(SUCCEEDED(candidate->GetDesc(&desc))&&desc.AttachedToDesktop&&s.target==QString::fromWCharArray(desc.DeviceName)){chosen=adapter;output=candidate;description=desc;break;}}
        }
        if(!output)throw std::runtime_error("Display is unavailable");
        winrt::check_hresult(D3D11CreateDevice(chosen.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context));
        ComPtr<IDXGIOutput1> output1;winrt::check_hresult(output.As(&output1));
        winrt::check_hresult(output1->DuplicateOutput(device.Get(),&duplication));
    }
    QImage image(bool freshOnly,bool cursor,int wait=100){
        DXGI_OUTDUPL_FRAME_INFO info{};ComPtr<IDXGIResource> resource;
        HRESULT status=duplication->AcquireNextFrame(wait,&info,&resource);
        if(status==DXGI_ERROR_WAIT_TIMEOUT){if(freshOnly)return {};return withCursor(cursor);}
        winrt::check_hresult(status);
        struct Release {IDXGIOutputDuplication*p;~Release(){p->ReleaseFrame();}} release{duplication.Get()};
        if(info.LastMouseUpdateTime.QuadPart)pointerVisible=info.PointerPosition.Visible!=FALSE;
        if(info.PointerShapeBufferSize){pointer.resize(info.PointerShapeBufferSize);UINT actual=0;if(FAILED(duplication->GetFramePointerShape(UINT(pointer.size()),pointer.data(),&actual,&shape)))pointer.clear();}
        ComPtr<ID3D11Texture2D> texture;winrt::check_hresult(resource.As(&texture));D3D11_TEXTURE2D_DESC desc{};texture->GetDesc(&desc);
        if(!staging||stagingSize!=QSize(desc.Width,desc.Height)){desc.BindFlags=0;desc.MiscFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.ArraySize=1;desc.MipLevels=1;staging.Reset();winrt::check_hresult(device->CreateTexture2D(&desc,nullptr,&staging));stagingSize={int(desc.Width),int(desc.Height)};}
        context->CopyResource(staging.Get(),texture.Get());D3D11_MAPPED_SUBRESOURCE map{};winrt::check_hresult(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&map));
        {struct Unmap {ID3D11DeviceContext*c;ID3D11Texture2D*t;~Unmap(){c->Unmap(t,0);}} unmap{context.Get(),staging.Get()};QImage result(stagingSize,QImage::Format_RGB32);if(result.isNull())throw std::bad_alloc();for(int y=0;y<result.height();y++)memcpy(result.scanLine(y),static_cast<const BYTE*>(map.pData)+size_t(y)*map.RowPitch,size_t(result.width())*4);latest=std::move(result);}
        if(description.Rotation==DXGI_MODE_ROTATION_ROTATE90)latest=latest.transformed(QTransform().rotate(90));
        else if(description.Rotation==DXGI_MODE_ROTATION_ROTATE180)latest=latest.transformed(QTransform().rotate(180));
        else if(description.Rotation==DXGI_MODE_ROTATION_ROTATE270)latest=latest.transformed(QTransform().rotate(270));
        return withCursor(cursor);
    }
private:
    QImage withCursor(bool enabled){
        if(!enabled||!pointerVisible||pointer.empty()||latest.isNull())return latest;
        CURSORINFO cursor{sizeof(CURSORINFO)};if(!GetCursorInfo(&cursor)||!(cursor.flags&CURSOR_SHOWING))return latest;
        const int ox=cursor.ptScreenPos.x-description.DesktopCoordinates.left-int(shape.HotSpot.x),oy=cursor.ptScreenPos.y-description.DesktopCoordinates.top-int(shape.HotSpot.y);
        QImage result=latest.copy();int height=int(shape.Height),width=int(shape.Width);
        if(shape.Type==DXGI_OUTDUPL_POINTER_SHAPE_TYPE_COLOR){if(size_t(shape.Pitch)*shape.Height>pointer.size())return latest;QPainter painter(&result);painter.drawImage(QPoint(ox,oy),QImage(pointer.data(),width,height,shape.Pitch,QImage::Format_ARGB32_Premultiplied));return result;}
        if(shape.Type==DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME)height/=2;
        if(size_t(shape.Pitch)*shape.Height>pointer.size())return latest;
        for(int y=0;y<height;y++)for(int x=0;x<width;x++){int dx=ox+x,dy=oy+y;if(dx<0||dy<0||dx>=result.width()||dy>=result.height())continue;QRgb value=result.pixel(dx,dy);
            if(shape.Type==DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME){BYTE bit=BYTE(0x80>>(x%8));bool a=pointer[size_t(y)*shape.Pitch+x/8]&bit,b=pointer[size_t(y+height)*shape.Pitch+x/8]&bit;value=(value&(a?0xffffffff:0xff000000))^(b?0x00ffffff:0);}
            else if(shape.Type==DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MASKED_COLOR){QRgb p;memcpy(&p,pointer.data()+size_t(y)*shape.Pitch+x*4,4);value=(p&0xff000000)?(value^(p&0x00ffffff)):(p|0xff000000);}
            result.setPixel(dx,dy,value|0xff000000);
        }return result;
    }
};

class PrivacyTracker {
public:
    struct View {QMap<quintptr,QRect> regions;quint64 revision=0,lastChange=0;bool reliable=false,stable=true,systemPreview=false;};
private:
    std::vector<PrivateWindow> rules;std::mutex mutex;std::condition_variable readyCondition;QSet<quintptr> knownWindows;
    std::thread thread;DWORD threadId=0;bool ready=false,hooksReady=false;
    std::atomic<quint64> revision{1},lastChange{GetTickCount64()};
    inline static thread_local PrivacyTracker*current=nullptr;
    static bool matches(HWND window,const std::vector<PrivateWindow>&rules){
        DWORD pid=0;GetWindowThreadProcessId(window,&pid);QString path;bool readPath=false;
        for(const auto&r:rules){HWND anchor=reinterpret_cast<HWND>(r.target.toULongLong());bool samePid=pid&&r.pid==pid;bool sameProcess=samePid;
            if(!sameProcess&&!r.process.isEmpty()){if(!readPath){path=processName(window);readPath=true;}sameProcess=path.compare(r.process,Qt::CaseInsensitive)==0;}
            if(r.allWindows&&sameProcess)return true;
            if(window==anchor&&(sameProcess||r.process.isEmpty()||!pid))return true;
            for(HWND owner=GetWindow(window,GW_OWNER);owner;owner=GetWindow(owner,GW_OWNER))if(owner==anchor&&IsWindow(anchor))return true;
            if(!r.allWindows&&sameProcess&&!IsWindow(anchor)&&!r.title.isEmpty()){wchar_t name[2048];GetWindowTextW(window,name,2048);if(QString::fromWCharArray(name)==r.title)return true;}
        }return false;
    }
    static void CALLBACK event(HWINEVENTHOOK,DWORD kind,HWND window,LONG object,LONG,DWORD,DWORD){
        auto self=current;if(!self||!window)return;if(kind>=EVENT_OBJECT_CREATE&&object!=OBJID_WINDOW)return;
        std::lock_guard<std::mutex> lock(self->mutex);if(self->knownWindows.contains(reinterpret_cast<quintptr>(window))||matches(window,self->rules)){self->knownWindows.insert(reinterpret_cast<quintptr>(window));self->lastChange=GetTickCount64();self->revision++;}
    }
public:
    explicit PrivacyTracker(const PrivacyOptions&options):rules(options.windows){
        thread=std::thread([this](){current=this;MSG msg{};PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);std::vector<HWINEVENTHOOK> hooks;
            for(auto range:std::vector<std::pair<DWORD,DWORD>>{{EVENT_OBJECT_CREATE,EVENT_OBJECT_HIDE},{EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE},{EVENT_SYSTEM_MOVESIZESTART,EVENT_SYSTEM_MOVESIZEEND},{EVENT_SYSTEM_MINIMIZESTART,EVENT_SYSTEM_MINIMIZEEND}})hooks.push_back(SetWinEventHook(range.first,range.second,nullptr,event,0,0,WINEVENT_OUTOFCONTEXT));
            {std::lock_guard<std::mutex> lock(mutex);threadId=GetCurrentThreadId();hooksReady=std::all_of(hooks.begin(),hooks.end(),[](auto h){return h!=nullptr;});ready=true;}readyCondition.notify_one();
            while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}for(auto hook:hooks)if(hook)UnhookWinEvent(hook);current=nullptr;
        });std::unique_lock<std::mutex> lock(mutex);readyCondition.wait(lock,[this](){return ready;});
    }
    ~PrivacyTracker(){PostThreadMessageW(threadId,WM_QUIT,0,0);if(thread.joinable())thread.join();}
    View view(){
        View result;result.reliable=hooksReady;quint64 start=revision.load();
        struct Context {std::vector<PrivateWindow>*rules;View*view;};Context context{&rules,&result};
        if(!EnumWindows([](HWND window,LPARAM parameter)->BOOL{auto&c=*reinterpret_cast<Context*>(parameter);if(!IsWindowVisible(window)||IsIconic(window))return TRUE;BOOL cloaked=FALSE;if(SUCCEEDED(DwmGetWindowAttribute(window,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked)return TRUE;wchar_t cls[256];GetClassNameW(window,cls,256);QString className=QString::fromWCharArray(cls);if(className=="TaskListThumbnailWnd"||className=="TaskListOverlayWnd"||className=="MultitaskingViewFrame"||className=="XamlExplorerHostIslandWindow")c.view->systemPreview=true;if(!matches(window,*c.rules))return TRUE;RECT rect{},frame{};if(!GetWindowRect(window,&rect)){c.view->reliable=false;return TRUE;}QRect bounds(rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top);if(SUCCEEDED(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame))))bounds=bounds.united(QRect(frame.left,frame.top,frame.right-frame.left,frame.bottom-frame.top));if(bounds.isValid())c.view->regions.insert(reinterpret_cast<quintptr>(window),bounds.adjusted(-32,-32,32,32));return TRUE;},reinterpret_cast<LPARAM>(&context)))result.reliable=false;
        {std::lock_guard<std::mutex> lock(mutex);for(auto key:result.regions.keys())knownWindows.insert(key);}
        for(const auto&r:rules)if(r.process.isEmpty()&&!IsWindow(reinterpret_cast<HWND>(r.target.toULongLong())))result.reliable=false;
        result.revision=revision.load();result.lastChange=lastChange.load();result.stable=start==result.revision;return result;
    }
    bool protects(HWND window){return matches(window,rules);}
    bool protects(const Source&source){for(const auto&r:rules)if((r.allWindows&&!r.process.isEmpty()&&r.process.compare(source.process,Qt::CaseInsensitive)==0)||r.target==source.target)return true;return protects(reinterpret_cast<HWND>(source.target.toULongLong()));}
};

QRect monitorRect(const QString&target){MonitorSearch search{target};EnumDisplayMonitors(nullptr,nullptr,findMonitor,reinterpret_cast<LPARAM>(&search));if(!search.monitor)return {};MONITORINFO info{sizeof(info)};if(!GetMonitorInfoW(search.monitor,&info))return {};return {info.rcMonitor.left,info.rcMonitor.top,info.rcMonitor.right-info.rcMonitor.left,info.rcMonitor.bottom-info.rcMonitor.top};}
