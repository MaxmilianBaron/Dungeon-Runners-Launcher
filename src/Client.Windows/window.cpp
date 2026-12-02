#include "launcher.h"
#include "application_control_help.h"
#include "windows_media_setup.h"
#include <commctrl.h>
#include <gdiplus.h>
#include <chrono>
#include <cmath>
#include <optional>
#include <tuple>

namespace dr {
static HWND window=nullptr,primary=nullptr,update=nullptr,repair=nullptr,folder=nullptr,browse=nullptr,cancel=nullptr,quit=nullptr,addons=nullptr,addonClose=nullptr,addonList=nullptr,website=nullptr,armory=nullptr,discord=nullptr,leaderboard=nullptr,desync=nullptr,gameMonitor=nullptr,monitorLabel=nullptr,verifyRepository=nullptr,verifyCommunity=nullptr,graphicsBackend=nullptr,graphicsLabel=nullptr,graphicsHint=nullptr;
static std::vector<GameMonitor> monitors;
static HFONT font=nullptr;
static std::unique_ptr<Gdiplus::PrivateFontCollection> fontCollection;
static std::unique_ptr<Gdiplus::Font> compactFont,buttonFont,bodyFont,titleFont;
static int dpi=96;
static int pixels(int value) { return MulDiv(value,dpi,96); }
static int logical(int value) { return MulDiv(value,96,dpi); }
struct ButtonInk {
    std::unique_ptr<Gdiplus::Bitmap> image;
    Gdiplus::Rect bounds;
};
static std::map<std::tuple<Path,bool,bool>,ButtonInk> buttonLabels;
static HBRUSH fieldBrush=nullptr;
struct AddonRow {
    std::string id;
    Path name,description;
    HWND action;
    bool installed=false;
    int top=0,height=0,descriptionHeight=0;
};
static std::vector<AddonRow> addonRows;
static constexpr int firstAddonAction=100;
static int addonScroll=0,addonExtent=0,addonWheelDelta=0;
static bool busy=false,closing=false,installed=false,addonsOpen=false;
static Path root;
static std::string activeAddon;
static GraphicsMode requestedGraphics=GraphicsMode::Auto;
static std::wstring status=L"Checking for updates",detail=L"Connecting to the release service...";
static HWND mediaHelp=nullptr;
static HWND addonInstallAll=nullptr,addonRemoveAll=nullptr;
static HWND createShortcut=nullptr,monitorHint=nullptr;
static HWND slideshow=nullptr;
static bool desktopShortcut=true;
static const char* mediaHelpUrl=nullptr;
static bool statusVisible() { return busy||!detail.empty(); }
static int guideExtra() { return mediaHelpUrl?90:detail==wide(ApplicationControlHelp)?76:0; }
static int settings_space() { return statusVisible()?275+guideExtra():186; }
static RECT status_bounds(const RECT& client,int extra) {
    const int left=std::max(pixels(18),static_cast<int>(client.right/8));
    const int top=client.bottom-pixels(139+extra);
    return {left,top,client.right-left,top+pixels(80+extra)};
}
static void invalidate_status(HWND hwnd) {
    RECT client{};
    GetClientRect(hwnd,&client);
    RECT dirty=status_bounds(client,guideExtra());
    const int edge=pixels(1);
    dirty.left-=edge;
    dirty.top-=edge;
    dirty.right+=edge;
    dirty.bottom+=edge;
    InvalidateRect(hwnd,&dirty,FALSE);
}
static void layout(HWND hwnd);
static void layout_artwork(const RECT& client);
static void layout_addon_rows();
static void set_caption(HWND control,const wchar_t* caption) {
    wchar_t current[128]{};
    GetWindowTextW(control,current,static_cast<int>(sizeof current/sizeof current[0]));
    if(wcscmp(current,caption)!=0)SetWindowTextW(control,caption);
}
static void show_control(HWND control,bool visible) {
    const bool shown=(GetWindowLongW(control,GWL_STYLE)&WS_VISIBLE)!=0;
    if(shown!=visible)ShowWindow(control,visible?SW_SHOWNA:SW_HIDE);
}
static void set_action_available(HWND control,bool available) {
    // Keep availability separate from the temporary input lock during an operation.
    const bool previous=GetWindowLongPtrW(control,GWLP_USERDATA)!=0;
    if(previous!=available)SetWindowLongPtrW(control,GWLP_USERDATA,available?1:0);
    const bool enabled=available&&!busy;
    if((IsWindowEnabled(control)!=0)!=enabled)EnableWindow(control,enabled);
    else if(previous!=available)InvalidateRect(control,nullptr,FALSE);
}
static void move_control(HWND control,HWND parent,int x,int y,int width,int height) {
    RECT current{};
    if(GetWindowRect(control,&current)) {
        MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&current),2);
        if(current.left==x&&current.top==y&&current.right==x+width&&current.bottom==y+height)return;
    }
    MoveWindow(control,x,y,width,height,TRUE);
}
static void monitor_choices(){
    monitors=game_monitors();std::string saved=selected_monitor();int selected=0;SendMessageW(gameMonitor,CB_RESETCONTENT,0,0);SendMessageW(gameMonitor,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"Use game settings"));
    for(size_t i=0;i<monitors.size();i++){
        const auto& monitor=monitors[i];
        Path name=monitor.id;
        const auto begin=name.find_first_not_of(L"\\.");
        if(begin!=Path::npos)name.erase(0,begin);
        if(name.compare(0,7,L"DISPLAY")==0)name.replace(0,7,L"Display ");
        const Path label=name+L" - "+std::to_wstring(monitor.bounds.right-monitor.bounds.left)+L" × "+
            std::to_wstring(monitor.bounds.bottom-monitor.bounds.top)+(monitor.primary?L" (primary)":L"");
        SendMessageW(gameMonitor,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        if(utf8(monitor.id)==saved)selected=static_cast<int>(i+1);
    }
    if(!saved.empty()&&!selected)for(size_t i=0;i<monitors.size();i++)if(monitors[i].primary)selected=static_cast<int>(i+1);
    SendMessageW(gameMonitor,CB_SETCURSEL,selected,0);
}
static uint64_t completed=0,total=0;
static std::unique_ptr<Gdiplus::Bitmap> background,logo;
static constexpr int firstArtwork=301,artworkCount=24,artworkTop=102;
static constexpr int artworkWidth=1024,artworkSourceTop=224,artworkHeight=548;
static constexpr auto fadeDuration=std::chrono::milliseconds(450);
static constexpr UINT_PTR artworkTimer=1,fadeTimer=2,updateTimer=3;
static int artworkIndex=0,nextArtworkIndex=1;
static std::chrono::steady_clock::time_point fadeStart;
static Path checkedRoot;
struct Updates {
    std::optional<std::string> game,addons,launcher;
    bool available() const {
        return (game&&!game->empty())||(addons&&!addons->empty())||(launcher&&!launcher->empty());
    }
    std::wstring description() const {
        std::wstring result;
        auto append=[&](const wchar_t* name,const std::optional<std::string>& version){
            if(!version||version->empty())return;
            if(!result.empty())result+=L" \u00b7 ";
            result+=name+wide(*version);
        };
        append(L"Launcher ",launcher);append(L"Client ",game);append(L"Addons ",addons);
        return result;
    }
};
static Updates updates;
static const UINT status_message=WM_APP+1,done_message=WM_APP+2;
struct State { std::string text;uint64_t done,size; };
struct Done {
    std::string error;
    bool close;
    const char* mediaTitle;
    const char* mediaUrl;
    Updates checked;
    bool checkedReleases;
};
static std::unique_ptr<Gdiplus::Bitmap> bitmap(int id) {
    auto data=resource(id);HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,data.size());require(memory!=nullptr,"Cannot load artwork.");void* target=GlobalLock(memory);memcpy(target,data.data(),data.size());GlobalUnlock(memory);IStream* stream=nullptr;require(SUCCEEDED(CreateStreamOnHGlobal(memory,TRUE,&stream)),"Cannot load artwork stream.");
    std::unique_ptr<Gdiplus::Bitmap> copy;
    {
        Gdiplus::Bitmap image(stream);
        copy.reset(image.Clone(0,0,image.GetWidth(),image.GetHeight(),PixelFormat32bppARGB));
    }
    stream->Release();
    require(copy&&copy->GetLastStatus()==Gdiplus::Ok,"Cannot decode launcher artwork.");
    return copy;
}
struct ArtworkImage {
    explicit ArtworkImage(int index):source(bitmap(firstArtwork+index)){}
    ~ArtworkImage(){if(scaled)DeleteObject(scaled);}
    std::unique_ptr<Gdiplus::Bitmap> source;
    HBITMAP scaled=nullptr;
    int scaledWidth=0,scaledHeight=0;

    bool prepare(int width,int height) {
        using namespace Gdiplus;
        if(scaled&&scaledWidth==width&&scaledHeight==height)return true;
        Bitmap resized(width,height,PixelFormat32bppPARGB);
        {
            Graphics graphics(&resized);
            graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            if(graphics.DrawImage(source.get(),Rect(0,0,width,height),0,artworkSourceTop,
                artworkWidth,artworkHeight,UnitPixel)!=Ok)return false;
            const int edge=pixels(2);
            const Pen frame(Color(0xff9e793e),static_cast<REAL>(edge));
            graphics.DrawRectangle(&frame,edge/2,edge/2,width-edge,height-edge);
        }
        HBITMAP ready=nullptr;
        if(resized.GetHBITMAP(Color(0xff100e0c),&ready)!=Ok||!ready)return false;
        if(scaled)DeleteObject(scaled);
        scaled=ready;
        scaledWidth=width;
        scaledHeight=height;
        return true;
    }
};
struct ArtworkCanvas {
    HDC source=nullptr,blend=nullptr;
    HBITMAP surface=nullptr;
    HGDIOBJ original=nullptr;
    int width=0,height=0;

    bool prepare(HDC output,int w,int h) {
        if(!source)source=CreateCompatibleDC(output);
        if(!blend)blend=CreateCompatibleDC(output);
        if(!source||!blend)return false;
        if(surface&&width==w&&height==h)return true;
        HBITMAP next=CreateCompatibleBitmap(output,w,h);
        if(!next)return false;
        const HGDIOBJ previous=SelectObject(blend,next);
        if(!previous) {DeleteObject(next);return false;}
        if(surface)DeleteObject(surface);
        else original=previous;
        surface=next;
        width=w;
        height=h;
        return true;
    }
    void clear() {
        if(surface) {
            SelectObject(blend,original);
            DeleteObject(surface);
        }
        if(blend)DeleteDC(blend);
        if(source)DeleteDC(source);
    }
};
static ArtworkCanvas artworkCanvas;
static std::unique_ptr<ArtworkImage> artwork,previousArtwork;
struct ArtworkLoad {
    int index,width,height;
    std::unique_ptr<ArtworkImage> image;
};
static ArtworkLoad nextArtwork{};
static HANDLE artworkLoader=nullptr;
static DWORD WINAPI load_artwork(void* data) {
    auto& pending=*static_cast<ArtworkLoad*>(data);
    try {
        auto image=std::make_unique<ArtworkImage>(pending.index);
        if(pending.width>0&&pending.height>0&&!image->prepare(pending.width,pending.height))return 0;
        pending.image=std::move(image);
    } catch(const std::exception&) {}
    return 0;
}
static void prepare_next_artwork() {
    if(artworkLoader)return;
    RECT visible{};
    GetClientRect(slideshow,&visible);
    nextArtwork={nextArtworkIndex,static_cast<int>(visible.right),static_cast<int>(visible.bottom),{}};
    artworkLoader=CreateThread(nullptr,0,load_artwork,&nextArtwork,0,nullptr);
    if(artworkLoader)nextArtworkIndex=(nextArtworkIndex+1)%artworkCount;
}
static void check_updates(Done& result) {
    result.checkedReleases=true;
    auto check=[&](std::optional<std::string>& destination,auto query) {
        try { destination=query(); }
        catch(const std::exception&) {
            result.error="Could not check all releases. Select Update to retry.";
        }
    };
    check(result.checked.game,[]{return game_update_version(root,manifest(download(feed,131072)));});
    check(result.checked.addons,[]{return addon_update_version(root);});
    check(result.checked.launcher,[]{return launcher_update_version(root);});
}
static void refresh_update_caption() {
    set_caption(update,updates.available()?L"Update \u25CF":L"Update");
}
static void refresh() {
    installed=exists(under(root,"DungeonRunners.exe"));set_caption(primary,installed?L"Play":L"Install game");
    bool graphicsValid=true;
    try {auto mode=graphics_supported()?graphics_mode(root):GraphicsMode::Standard;if(SendMessageW(graphicsBackend,CB_GETCURSEL,0,0)!=static_cast<int>(mode))SendMessageW(graphicsBackend,CB_SETCURSEL,static_cast<int>(mode),0);set_caption(graphicsHint,mode==GraphicsMode::Auto?L"Automatically selects graphics for this PC.":mode==GraphicsMode::DgVoodoo?L"Compatibility renderer. Addons and settings are kept.":L"Standard graphics. Updates keep your choice.");}catch(const std::exception& error){graphicsValid=false;status=L"Could not read graphics settings";detail=wide(error.what());}
    EnableWindow(graphicsBackend,!busy&&graphicsValid&&graphics_supported());
    for(HWND item:{graphicsBackend,graphicsLabel,graphicsHint})show_control(item,!addonsOpen&&graphics_supported());
    const bool policy=detail==wide(ApplicationControlHelp);
    show_control(verifyRepository,policy);show_control(verifyCommunity,policy);show_control(mediaHelp,mediaHelpUrl!=nullptr);
    for(auto& row:addonRows) {
        row.installed=addon_installed(root,row.id);
        set_caption(row.action,row.installed?L"Uninstall":L"Install");
        set_action_available(row.action,installed||row.installed);
    }
    for(HWND item:{primary,update,browse,addons})set_action_available(item,true);
    for(HWND item:{folder,gameMonitor,createShortcut})EnableWindow(item,!busy);
    set_action_available(repair,installed);
    show_control(cancel,busy);
    show_control(addonClose,addonsOpen);
    const bool installedRuntime=exists(under(root,"Addons/Runtime/Addons.dll"));
    show_control(addonInstallAll,addonsOpen);show_control(addonRemoveAll,addonsOpen&&installedRuntime);
    set_action_available(addonInstallAll,installed);
    set_action_available(addonRemoveAll,installedRuntime);
    for(HWND item:{gameMonitor,monitorLabel,folder,browse,createShortcut,monitorHint})show_control(item,!addonsOpen);
    show_control(addonList,addonsOpen);
    const bool explicitMonitor=SendMessageW(gameMonitor,CB_GETCURSEL,0,0)>0;
    set_caption(monitorHint,explicitMonitor?L"Windowed mode. Fits the game to this monitor.":L"Uses the game's saved display settings.");
    layout(window);
}
static DWORD WINAPI work(void* parameter) {
    int action=static_cast<int>(reinterpret_cast<intptr_t>(parameter));Done result{};
    DWORD last=0;
    State previous{};
    auto progress=[&](const std::string& phase,uint64_t done,uint64_t size){
        if(phase==previous.text&&done==previous.done&&size==previous.size)return;
        const DWORD now=GetTickCount();
        if(phase==previous.text&&size==previous.size&&size&&done<size&&now-last<100)return;
        last=now;
        previous={phase,done,size};
        auto state=new State(previous);
        if(!PostMessageW(window,status_message,0,reinterpret_cast<LPARAM>(state)))delete state;
    };
    try {
        if(action==0){check_updates(result);}
        else if(action==4){install_addons(root,progress,activeAddon);result.checked.addons=std::string{};}
        else if(action==5){remove_addon(root,progress,activeAddon);}
        else if(action==6){set_graphics(root,requestedGraphics,progress);}
        else if(action==7){install_addons(root,progress,"",true);result.checked.addons=std::string{};}
        else if(action==8){remove_addons(root,progress);result.checked.addons=std::string{};}
        else if(action==1&&installed){play(root,progress);}
        else {
            auto signed_bytes=download(feed,131072);
            install(root,signed_bytes,progress);
            result.checked.game=std::string{};
            entry_points(root,desktopShortcut);requirements(root,progress);ensure_arm_emulation(root,progress);ensure_graphics(root,progress);
            if(action==1)windows_media(progress);
            if(exists(under(root,"Addons/Runtime/Addons.dll")))install_addons(root,progress);
            result.checked.addons=std::string{};
            if(action==2) {
                result.close=update_launcher(root,progress);
                result.checked.launcher=std::string{};
                result.checkedReleases=true;
            }
        }
    }catch(const WindowsMediaError& error){result.error=error.what();result.mediaTitle=error.title;result.mediaUrl=error.help;}
    catch(const std::exception& error){result.error=error.what();}
    auto done=new Done(result);if(!PostMessageW(window,done_message,0,reinterpret_cast<LPARAM>(done)))delete done;return 0;
}
static void run(int action) {
    if(busy)return;
    wchar_t selected[MAX_PATH];
    GetWindowTextW(folder,selected,MAX_PATH);
    try {root=game_root(selected);}
    catch(const std::exception& error){detail=wide(error.what());layout(window);return;}
    installed=exists(under(root,"DungeonRunners.exe"));
    if(_wcsicmp(root.c_str(),checkedRoot.c_str())!=0){
        checkedRoot=root;
        updates={};
        refresh_update_caption();
    }
    desktopShortcut=SendMessageW(createShortcut,BM_GETCHECK,0,0)==BST_CHECKED;
    EnableWindow(cancel,TRUE);
    busy=true;mediaHelpUrl=nullptr;InterlockedExchange(&cancelled,0);completed=total=0;status=action==6?L"Changing graphics":action>=4?L"Checking addons":action==1&&installed?L"Preparing game":L"Checking for updates";detail=L"Connecting to the release service...";refresh();
    HANDLE thread=CreateThread(nullptr,0,work,reinterpret_cast<void*>(static_cast<intptr_t>(action)),0,nullptr);if(thread)CloseHandle(thread);else{busy=false;status=L"Could not finish";detail=L"Cannot start the operation.";refresh();}
}
static void toggle_addons() {
    if(!addonsOpen) {
        wchar_t selected[MAX_PATH];
        GetWindowTextW(folder,selected,MAX_PATH);
        try {root=game_root(selected);}
        catch(const std::exception& error) {
            status=L"Could not open Addons";
            detail=wide(error.what());
            layout(window);
            return;
        }
        addonScroll=0;
        addonWheelDelta=0;
    }
    addonsOpen=!addonsOpen;
    refresh();
}
static void layout(HWND hwnd) {
    RECT r;GetClientRect(hwnd,&r);int width=logical(r.right),height=logical(r.bottom);
    const int left=std::max(18,width/8),content=width-left*2,extra=guideExtra();
    const int settingsTop=height-settings_space();
    auto move=[hwnd](HWND child,int x,int y,int w,int h){
        move_control(child,hwnd,pixels(x),pixels(y),pixels(w),pixels(h));
    };
    move(folder,left,settingsTop,content-86,28);
    move(browse,left+content-78,settingsTop,78,28);
    move(createShortcut,left,settingsTop+34,220,22);
    const bool graphics=graphics_supported();
    const int monitorWidth=graphics?content*2/3-8:content;
    const int graphicsLeft=left+monitorWidth+12;
    move(monitorLabel,left,settingsTop+60,monitorWidth,19);
    move(gameMonitor,left,settingsTop+81,monitorWidth,200);
    move(monitorHint,left,settingsTop+113,monitorWidth,17);
    move(graphicsLabel,graphicsLeft,settingsTop+60,content-monitorWidth-12,19);
    move(graphicsBackend,graphicsLeft,settingsTop+81,content-monitorWidth-12,200);
    move(graphicsHint,graphicsLeft,settingsTop+113,content-monitorWidth-12,17);
    const int middle=width/2;
    move(primary,middle-264,height-50,124,34);
    move(update,middle-130,height-50,104,34);
    move(addons,middle-16,height-50,104,34);
    move(repair,middle+106,height-47,64,28);
    move(quit,middle+188,height-50,76,34);
    move(cancel,left+content-92,height-130-extra,80,25);
    move(verifyRepository,left+12,height-91,158,26);
    move(verifyCommunity,left+178,height-91,164,26);
    move(mediaHelp,left+12,height-91,132,26);
    const int addonBottom=height-(statusVisible()?151+extra:61);
    move(addonClose,left+content-112,artworkTop+9,90,30);
    move(addonList,left+22,artworkTop+69,content-44,std::max(0,addonBottom-artworkTop-117));
    move(addonInstallAll,left+22,addonBottom-38,96,28);
    move(addonRemoveAll,left+128,addonBottom-38,110,28);
    if(addonsOpen)layout_addon_rows();
    const int linksTop=21;
    move(website,left,linksTop,68,28);
    move(armory,left+74,linksTop,68,28);
    move(discord,left+content-68,linksTop,68,28);
    move(leaderboard,left,linksTop+34,104,28);
    move(desync,left+content-124,linksTop+34,124,28);
    layout_artwork(r);
    InvalidateRect(hwnd,nullptr,FALSE);
}
static void text(HDC dc,const std::wstring& value,RECT rect,COLORREF color,
                 UINT format=DT_LEFT|DT_WORDBREAK,const Gdiplus::Font* face=nullptr) {
    using namespace Gdiplus;
    if(value.empty()||rect.right<=rect.left||rect.bottom<=rect.top)return;
    Graphics graphics(dc);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAlias);
    StringFormat layout;
    if(format&DT_CENTER)layout.SetAlignment(StringAlignmentCenter);
    if(format&DT_VCENTER)layout.SetLineAlignment(StringAlignmentCenter);
    if(format&DT_SINGLELINE)layout.SetFormatFlags(StringFormatFlagsNoWrap);
    if(format&DT_END_ELLIPSIS)layout.SetTrimming(StringTrimmingEllipsisCharacter);
    const RectF bounds(static_cast<REAL>(rect.left),static_cast<REAL>(rect.top),
        static_cast<REAL>(rect.right-rect.left),static_cast<REAL>(rect.bottom-rect.top));
    const SolidBrush ink(Color(255,GetRValue(color),GetGValue(color),GetBValue(color)));
    graphics.DrawString(value.c_str(),static_cast<INT>(value.size()),face?face:bodyFont.get(),bounds,&layout,&ink);
}
static void paint_combo_label(HWND combo,int index,HDC dc,RECT rect,COLORREF color) {
    if(index<0)return;
    wchar_t label[256]{};
    SendMessageW(combo,CB_GETLBTEXT,index,reinterpret_cast<LPARAM>(label));
    rect.left+=pixels(8);
    rect.right-=pixels(4);
    text(dc,label,rect,color,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
}
static void paint_combo(HWND combo,HDC dc) {
    using namespace Gdiplus;
    RECT area{};
    GetClientRect(combo,&area);
    const int width=area.right,height=area.bottom;
    if(width<=pixels(28)||height<=pixels(8))return;
    const int arrowLeft=width-pixels(26);
    const bool enabled=IsWindowEnabled(combo)!=0;
    const Color trim(GetFocus()==combo?0xffe9c369:0xff927041);
    const SolidBrush edge(trim),base(Color(0xff130e0a)),arrowBackground(Color(0xff24180f));
    const SolidBrush arrow(Color(enabled?0xffe9c369:0xff8d7959));
    const int stroke=pixels(1);
    {
        Graphics graphics(dc);
        graphics.FillRectangle(&edge,0,0,width,height);
        graphics.FillRectangle(&base,stroke,stroke,width-2*stroke,height-2*stroke);
        graphics.FillRectangle(&arrowBackground,arrowLeft+stroke,stroke,width-arrowLeft-2*stroke,height-2*stroke);
        graphics.FillRectangle(&edge,arrowLeft,stroke,stroke,height-2*stroke);
        const int x=(arrowLeft+width)/2,y=height/2,radius=pixels(4);
        const Point triangle[]={Point(x-radius,y-pixels(2)),Point(x+radius,y-pixels(2)),Point(x,y+pixels(3))};
        graphics.FillPolygon(&arrow,triangle,3);
    }
    const RECT label={stroke,stroke,arrowLeft,height-stroke};
    const int selected=static_cast<int>(SendMessageW(combo,CB_GETCURSEL,0,0));
    paint_combo_label(combo,selected,dc,label,enabled?RGB(239,230,207):RGB(169,142,104));
}
static WNDPROC nativeComboProc=nullptr;
static LRESULT CALLBACK combo_proc(HWND combo,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_PAINT) {
        PAINTSTRUCT paint{};
        const HDC dc=BeginPaint(combo,&paint);
        paint_combo(combo,dc);
        EndPaint(combo,&paint);
        return 0;
    }
    if(message==WM_PRINT||message==WM_PRINTCLIENT) {
        paint_combo(combo,reinterpret_cast<HDC>(wp));
        return 0;
    }
    const LRESULT result=CallWindowProcW(nativeComboProc,combo,message,wp,lp);
    if(message==WM_SETFOCUS||message==WM_KILLFOCUS||message==WM_ENABLE||message==CB_SETCURSEL)
        InvalidateRect(combo,nullptr,FALSE);
    return result;
}
static ButtonInk render_button_label(const Path& label,bool disabled,bool primarySize) {
    using namespace Gdiplus;
    const Rect area(0,0,pixels(512),pixels(48));
    auto image=std::make_unique<Bitmap>(area.Width,area.Height,PixelFormat32bppARGB);
    {
        Graphics graphics(image.get());
        graphics.Clear(Color(0,0,0,0));
        graphics.SetTextRenderingHint(TextRenderingHintAntiAlias);
        const SolidBrush ink(disabled?Color(255,169,142,104):Color(255,233,195,105));
        graphics.DrawString(label.c_str(),static_cast<INT>(label.size()),(primarySize?buttonFont:compactFont).get(),PointF(0,0),&ink);
    }
    BitmapData pixels{};
    if(image->LockBits(&area,ImageLockModeRead,PixelFormat32bppARGB,&pixels)!=Ok)return {};
    int left=area.Width,top=area.Height,right=-1,bottom=-1;
    for(int y=0;y<area.Height;++y){
        const auto* row=static_cast<const unsigned char*>(pixels.Scan0)+y*pixels.Stride;
        for(int x=0;x<area.Width;++x){
            if(row[x*4+3]<16)continue;
            left=std::min(left,x);right=std::max(right,x);
            top=std::min(top,y);bottom=std::max(bottom,y);
        }
    }
    image->UnlockBits(&pixels);
    if(right<left)return {};
    return {std::move(image),Rect(left,top,right-left+1,bottom-top+1)};
}
static void draw_button(const DRAWITEMSTRUCT& item) {
    using namespace Gdiplus;
    const RECT& rect=item.rcItem;
    const Rect boundary(rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top);
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool temporarilyLocked=busy&&GetWindowLongPtrW(item.hwndItem,GWLP_USERDATA)!=0;
    const bool disabled=(item.itemState&ODS_DISABLED)!=0&&!temporarilyLocked;
    const bool green=item.hwndItem==update&&updates.available();
    const bool large=item.hwndItem==primary||item.hwndItem==update||item.hwndItem==addons||item.hwndItem==quit;
    {
        Graphics graphics(item.hDC);
        const Color trim[]={Color(0xffd4ad67),Color(0xff59412a),Color(0xffb48e50),Color(0xff48331e)};
        const REAL trimStops[]={0.f,.35f,.65f,1.f};
        LinearGradientBrush edge(boundary,trim[0],trim[3],LinearGradientModeForwardDiagonal);
        edge.SetInterpolationColors(trim,trimStops,4);
        graphics.FillRectangle(&edge,boundary);
        const int border=pixels(2),padding=pixels(5);
        const SolidBrush base(Color(0xff090806));
        graphics.FillRectangle(&base,boundary.X+border,boundary.Y+border,boundary.Width-2*border,boundary.Height-2*border);
        const Rect inside(boundary.X+padding,boundary.Y+padding,boundary.Width-2*padding,boundary.Height-2*padding);
        const Color red[]={Color(0xff8a170c),Color(0xff4b0503),Color(0xff210302),Color(0xff630b04)};
        const Color available[]={Color(0xff416f20),Color(0xff25420d),Color(0xff122108),Color(0xff365518)};
        const REAL stops[]={0.f,green?.30f:.25f,.80f,1.f};
        const auto& colors=green?available:red;
        LinearGradientBrush skin(inside,colors[0],colors[3],LinearGradientModeVertical);
        skin.SetInterpolationColors(colors,stops,4);
        graphics.FillRectangle(&skin,inside);
        const Pen inset(green?Color(0xff49652b):Color(0xff732114),static_cast<REAL>(pixels(1)));
        graphics.DrawRectangle(&inset,inside.X,inside.Y,inside.Width-1,inside.Height-1);
        if(disabled||pressed) {
            const SolidBrush shade(Color(disabled?155:85,9,8,6));
            graphics.FillRectangle(&shade,inside);
        }

        wchar_t label[80]{};
        GetWindowTextW(item.hwndItem,label,80);
        const COLORREF color=disabled?RGB(169,142,104):RGB(233,195,105);
        auto cached=buttonLabels.try_emplace(std::make_tuple(Path(label),disabled,large));
        if(cached.second)cached.first->second=render_button_label(label,disabled,large);
        const auto& ink=cached.first->second;
        if(ink.image) {
            const auto& source=ink.bounds;
            const float scale=std::min(1.f,std::min((inside.Width-pixels(4))/static_cast<float>(source.Width),(inside.Height-pixels(3))/static_cast<float>(source.Height)));
            const int width=static_cast<int>(std::lround(source.Width*scale));
            const int height=static_cast<int>(std::lround(source.Height*scale));
            const Rect centered(inside.X+(inside.Width-width)/2,inside.Y+(inside.Height-height)/2,width,height);
            graphics.DrawImage(ink.image.get(),centered,source.X,source.Y,source.Width,source.Height,UnitPixel);
        } else {
            text(item.hDC,label,rect,color,DT_CENTER|DT_VCENTER|DT_SINGLELINE,(large?buttonFont:compactFont).get());
        }
    }
    if(item.itemState&ODS_FOCUS){
        const RECT focus{rect.left+pixels(4),rect.top+pixels(4),rect.right-pixels(4),rect.bottom-pixels(4)};
        HBRUSH ring=CreateSolidBrush(RGB(224,181,106));
        FrameRect(item.hDC,&focus,ring);
        DeleteObject(ring);
    }
}
static void paint_button(const DRAWITEMSTRUCT& item) {
    const RECT& rect=item.rcItem;
    const int width=rect.right-rect.left,height=rect.bottom-rect.top;
    if(width<=0||height<=0)return;
    const HDC buffer=CreateCompatibleDC(item.hDC);
    const HBITMAP surface=buffer?CreateCompatibleBitmap(item.hDC,width,height):nullptr;
    const HGDIOBJ previous=surface?SelectObject(buffer,surface):nullptr;
    if(previous) {
        DRAWITEMSTRUCT buffered=item;
        buffered.hDC=buffer;
        buffered.rcItem={0,0,width,height};
        draw_button(buffered);
        BitBlt(item.hDC,rect.left,rect.top,width,height,buffer,0,0,SRCCOPY);
        SelectObject(buffer,previous);
    } else draw_button(item);
    if(surface)DeleteObject(surface);
    if(buffer)DeleteDC(buffer);
}
static void paint_addon_scrollbar(HWND hwnd,HDC dc) {
    SCROLLBARINFO bar{sizeof bar};
    RECT windowBounds{};
    if(!GetScrollBarInfo(hwnd,OBJID_VSCROLL,&bar)||!GetWindowRect(hwnd,&windowBounds))return;
    const auto& rect=bar.rcScrollBar;
    const int x=rect.left-windowBounds.left,y=rect.top-windowBounds.top;
    const int width=rect.right-rect.left,height=rect.bottom-rect.top;
    if(width<=0||height<=0)return;
    Gdiplus::Graphics graphics(dc);
    const Gdiplus::SolidBrush track(Gdiplus::Color(0xff29221a));
    graphics.FillRectangle(&track,x,y,width,height);
    const Gdiplus::SolidBrush thumb(Gdiplus::Color(0xff806b4e));
    const int inset=pixels(3);
    graphics.FillRectangle(&thumb,x+inset,y+bar.xyThumbTop,width-2*inset,
        bar.xyThumbBottom-bar.xyThumbTop);
}
static void redraw_addon_scrollbar(HWND hwnd) {
    const HDC dc=GetWindowDC(hwnd);
    if(dc) {
        paint_addon_scrollbar(hwnd,dc);
        ReleaseDC(hwnd,dc);
    }
}
static void scroll_addon_rows(int position) {
    RECT visible{};
    GetClientRect(addonList,&visible);
    addonScroll=std::clamp(position,0,std::max(0,addonExtent-static_cast<int>(visible.bottom)));
    SCROLLINFO scrollbar{sizeof scrollbar,SIF_RANGE|SIF_PAGE|SIF_POS|SIF_DISABLENOSCROLL};
    scrollbar.nMax=std::max(0,addonExtent-1);
    scrollbar.nPage=static_cast<UINT>(std::max<LONG>(0,visible.bottom));
    scrollbar.nPos=addonScroll;
    SetScrollInfo(addonList,SB_VERT,&scrollbar,TRUE);
    const int buttonWidth=pixels(90),buttonHeight=pixels(30);
    const int buttonX=visible.right-buttonWidth-pixels(12);
    for(const auto& row:addonRows)
        move_control(row.action,addonList,buttonX,row.top-addonScroll+(row.height-buttonHeight)/2,
            buttonWidth,buttonHeight);
    InvalidateRect(addonList,nullptr,FALSE);
    if(IsWindowVisible(addonList))redraw_addon_scrollbar(addonList);
}
static void layout_addon_rows() {
    RECT visible{};
    GetClientRect(addonList,&visible);
    const int textWidth=std::max(1,static_cast<int>(visible.right)-pixels(116));
    HDC dc=GetDC(addonList);
    int top=0;
    {
        Gdiplus::Graphics graphics(dc);
        const Gdiplus::RectF bounds(0,0,static_cast<float>(textWidth),4096.f);
        for(auto& row:addonRows) {
            Gdiplus::RectF measured{};
            graphics.MeasureString(row.description.c_str(),static_cast<INT>(row.description.size()),
                compactFont.get(),bounds,&measured);
            row.top=top;
            row.descriptionHeight=std::max(pixels(18),static_cast<int>(std::ceil(measured.Height)));
            row.height=pixels(52)+row.descriptionHeight;
            top+=row.height;
        }
    }
    ReleaseDC(addonList,dc);
    addonExtent=top;
    scroll_addon_rows(addonScroll);
}
static void paint_addon_rows(HDC dc) {
    RECT visible{};
    GetClientRect(addonList,&visible);
    FillRect(dc,&visible,fieldBrush);
    const int textRight=visible.right-pixels(116);
    const int right=visible.right-pixels(12);
    for(const auto& row:addonRows) {
        const int y=row.top-addonScroll;
        if(y>=visible.bottom)break;
        if(y+row.height<=0)continue;
        const int descriptionTop=y+pixels(28),stateTop=descriptionTop+row.descriptionHeight+pixels(3);
        text(dc,row.name,RECT{0,y+pixels(8),textRight,descriptionTop},RGB(233,195,105),
            DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS,buttonFont.get());
        text(dc,row.description,RECT{0,descriptionTop,textRight,stateTop},RGB(239,230,207),
            DT_LEFT|DT_WORDBREAK,compactFont.get());
        text(dc,row.installed?L"Installed":L"Not installed",
            RECT{0,stateTop,textRight,y+row.height},RGB(193,180,157),DT_LEFT|DT_SINGLELINE,compactFont.get());
        Gdiplus::Graphics graphics(dc);
        const Gdiplus::SolidBrush line(Gdiplus::Color(0xff57422d));
        graphics.FillRectangle(&line,0,y+row.height-1,right,1);
    }
}
static LRESULT CALLBACK addon_list_proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    switch(message) {
        case WM_ERASEBKGND:return 1;
        case WM_NCPAINT:case WM_NCMOUSEMOVE:case WM_NCLBUTTONDOWN:{
            const auto result=DefWindowProcW(hwnd,message,wp,lp);
            redraw_addon_scrollbar(hwnd);
            return result;
        }
        case WM_PRINT:{
            const auto result=DefWindowProcW(hwnd,message,wp,lp);
            if(lp&PRF_NONCLIENT)paint_addon_scrollbar(hwnd,reinterpret_cast<HDC>(wp));
            return result;
        }
        case WM_PAINT:{
            PAINTSTRUCT paint{};
            const HDC dc=BeginPaint(hwnd,&paint);
            paint_addon_rows(dc);
            EndPaint(hwnd,&paint);
            return 0;
        }
        case WM_PRINTCLIENT:paint_addon_rows(reinterpret_cast<HDC>(wp));return 0;
        case WM_CTLCOLORBTN:return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
        case WM_DRAWITEM:paint_button(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
        case WM_VSCROLL:{
            SCROLLINFO info{sizeof info,SIF_PAGE|SIF_TRACKPOS};
            GetScrollInfo(hwnd,SB_VERT,&info);
            int position=addonScroll;
            switch(LOWORD(wp)) {
                case SB_LINEUP:position-=pixels(22);break;
                case SB_LINEDOWN:position+=pixels(22);break;
                case SB_PAGEUP:position-=static_cast<int>(info.nPage);break;
                case SB_PAGEDOWN:position+=static_cast<int>(info.nPage);break;
                case SB_THUMBPOSITION:case SB_THUMBTRACK:position=info.nTrackPos;break;
                case SB_TOP:position=0;break;
                case SB_BOTTOM:position=addonExtent;break;
                default:return 0;
            }
            scroll_addon_rows(position);
            return 0;
        }
        case WM_MOUSEWHEEL:{
            addonWheelDelta+=GET_WHEEL_DELTA_WPARAM(wp);
            const int turns=addonWheelDelta/WHEEL_DELTA;
            addonWheelDelta%=WHEEL_DELTA;
            if(turns) {
                UINT lines=3;
                SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
                RECT visible{};
                GetClientRect(hwnd,&visible);
                const int step=lines==WHEEL_PAGESCROLL?visible.bottom:pixels(18*static_cast<int>(lines));
                scroll_addon_rows(addonScroll-turns*step);
            }
            return 0;
        }
        case WM_COMMAND:{
            const int index=LOWORD(wp)-firstAddonAction;
            if(index<0||static_cast<size_t>(index)>=addonRows.size())return 0;
            const auto& row=addonRows[index];
            if(HIWORD(wp)==BN_SETFOCUS) {
                RECT visible{};
                GetClientRect(hwnd,&visible);
                if(row.top<addonScroll)scroll_addon_rows(row.top);
                else if(row.top+row.height>addonScroll+visible.bottom)
                    scroll_addon_rows(row.top+row.height-visible.bottom);
            } else if(HIWORD(wp)==BN_CLICKED&&addonsOpen&&!busy&&IsWindowEnabled(row.action)) {
                activeAddon=row.id;
                run(row.installed?5:4);
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd,message,wp,lp);
}
static RECT artwork_bounds(int width,int height) {
    const int left=std::max(pixels(18),width/8);
    const int bottom=height-pixels(settings_space()+32);
    return {left,pixels(artworkTop),width-left,bottom};
}
static void layout_artwork(const RECT& client) {
    if(!slideshow)return;
    const RECT area=artwork_bounds(client.right,client.bottom);
    const LONG width=area.right-area.left,height=area.bottom-area.top;
    const bool visible=(GetWindowLongW(slideshow,GWL_STYLE)&WS_VISIBLE)!=0;
    if(addonsOpen||width<=0||height<pixels(112)) {
        if(visible)ShowWindow(slideshow,SW_HIDE);
        return;
    }
    const float scale=std::min(static_cast<float>(width)/artworkWidth,
        static_cast<float>(height)/artworkHeight);
    const int imageWidth=static_cast<int>(std::lround(artworkWidth*scale));
    const int imageHeight=static_cast<int>(std::lround(artworkHeight*scale));
    const int x=area.left+(width-imageWidth)/2,y=area.top+(height-imageHeight)/2;
    RECT current{};
    GetWindowRect(slideshow,&current);
    MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&current),2);
    if(current.left!=x||current.top!=y||current.right-current.left!=imageWidth||current.bottom-current.top!=imageHeight)
        MoveWindow(slideshow,x,y,imageWidth,imageHeight,TRUE);
    if(!visible)ShowWindow(slideshow,SW_SHOWNA);
}
static void advance_artwork(HWND hwnd) {
    if(!artworkLoader) {
        prepare_next_artwork();
        return;
    }
    if(WaitForSingleObject(artworkLoader,0)!=WAIT_OBJECT_0)return;
    CloseHandle(artworkLoader);
    artworkLoader=nullptr;
    if(!nextArtwork.image) {
        prepare_next_artwork();
        return;
    }
    RECT visible{};
    GetClientRect(slideshow,&visible);
    if(visible.right<=0||visible.bottom<=0||!nextArtwork.image->prepare(visible.right,visible.bottom)) {
        nextArtwork.image.reset();
        prepare_next_artwork();
        return;
    }
    previousArtwork=std::move(artwork);
    artwork=std::move(nextArtwork.image);
    artworkIndex=nextArtwork.index;
    fadeStart=std::chrono::steady_clock::now();
    if(!SetTimer(hwnd,fadeTimer,USER_TIMER_MINIMUM,nullptr)) {
        previousArtwork.reset();
        prepare_next_artwork();
    }
    InvalidateRect(slideshow,nullptr,FALSE);
}
static void paint_artwork(HWND hwnd,HDC dc) {
    RECT bounds{};
    GetClientRect(hwnd,&bounds);
    const int width=bounds.right,height=bounds.bottom;
    if(!artwork||width<=0||height<=0||!artwork->prepare(width,height)||
        !artworkCanvas.prepare(dc,width,height))return;
    HDC source=artworkCanvas.source;
    const HGDIOBJ saved=SelectObject(source,artwork->scaled);
    if(!saved)return;
    HDC frame=source;
    if(previousArtwork&&previousArtwork->prepare(width,height)) {
        SelectObject(source,previousArtwork->scaled);
        const BOOL copied=BitBlt(artworkCanvas.blend,0,0,width,height,source,0,0,SRCCOPY);
        SelectObject(source,artwork->scaled);
        const auto elapsed=std::chrono::steady_clock::now()-fadeStart;
        const float alpha=std::clamp(std::chrono::duration<float>(elapsed).count()/
            std::chrono::duration<float>(fadeDuration).count(),0.f,1.f);
        const BLENDFUNCTION opacity{AC_SRC_OVER,0,static_cast<BYTE>(std::lround(alpha*255)),0};
        if(copied&&GdiAlphaBlend(artworkCanvas.blend,0,0,width,height,source,0,0,width,height,opacity))
            frame=artworkCanvas.blend;
    }
    BitBlt(dc,0,0,width,height,frame,0,0,SRCCOPY);
    SelectObject(source,saved);
}
static LRESULT CALLBACK artwork_proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    switch(message) {
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT paint{};
            HDC dc=BeginPaint(hwnd,&paint);
            paint_artwork(hwnd,dc);
            EndPaint(hwnd,&paint);
            return 0;
        }
        case WM_PRINTCLIENT:paint_artwork(hwnd,reinterpret_cast<HDC>(wp));return 0;
    }
    return DefWindowProcW(hwnd,message,wp,lp);
}
static void paint_window(HDC dc,const RECT& r) {
    using namespace Gdiplus;
    Graphics graphics(dc);
    graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    graphics.Clear(Color(0xff100e0c));
    if(background)graphics.DrawImage(background.get(),0,0,r.right,r.bottom);
    const Pen border(Color(0xff9e793e),static_cast<REAL>(pixels(3)));
    graphics.DrawRectangle(&border,pixels(5),pixels(5),r.right-pixels(11),r.bottom-pixels(11));
    const int left=std::max(pixels(18),static_cast<int>(r.right/8)),width=r.right-2*left;
    if(logo) {
        const int logoWidth=std::min(pixels(312),width-pixels(298));
        if(logoWidth>0)graphics.DrawImage(logo.get(),(r.right-logoWidth)/2,
            pixels(17)+(pixels(78)-logoWidth/4)/2,logoWidth,logoWidth/4);
    }
    if(!addonsOpen) {
        const auto frame=artwork_bounds(r.right,r.bottom);
        const RECT heading={left,frame.bottom+pixels(7),left+width,frame.bottom+pixels(31)};
        text(dc,L"Installation folder",heading,RGB(233,195,105),DT_LEFT|DT_SINGLELINE,buttonFont.get());
    }
    else {
        const int top=pixels(artworkTop);
        const int height=r.bottom-pixels((statusVisible()?151+guideExtra():61)+artworkTop);
        const SolidBrush panel(Color(245,17,15,12));
        graphics.FillRectangle(&panel,left+pixels(2),top+pixels(2),width-pixels(4),height-pixels(4));
        graphics.DrawRectangle(&border,left,top,width,height);
        RECT heading={left+pixels(22),top+pixels(10),left+width-pixels(120),top+pixels(37)};
        text(dc,L"Dungeon Runners Addons",heading,RGB(233,195,105),DT_LEFT|DT_SINGLELINE,titleFont.get());
        RECT hint={left+pixels(22),top+pixels(46),left+width-pixels(22),top+pixels(67)};
        text(dc,L"Settings and history are kept. In game: ESC \u2192 Addons.",hint,RGB(239,230,207),
            DT_LEFT|DT_SINGLELINE,compactFont.get());
    }
    if(!statusVisible())return;
    const int extra=guideExtra();
    const RECT panel=status_bounds(r,extra);
    const int panelTop=panel.top,panelHeight=panel.bottom-panel.top;
    const SolidBrush dark(Color(0xf6090806));
    graphics.FillRectangle(&dark,left,panelTop,width,panelHeight);
    const Pen edge(Color(0xff56422c),static_cast<REAL>(pixels(1)));
    graphics.DrawRectangle(&edge,left,panelTop,width,panelHeight);
    const RECT title={left+pixels(12),panelTop+pixels(9),left+width-pixels(busy?94:12),panelTop+pixels(33)};
    text(dc,status,title,RGB(233,195,105),DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS,titleFont.get());
    const RECT explanation={left+pixels(12),panelTop+pixels(35),left+width-pixels(12),r.bottom-pixels(extra?99:68)};
    text(dc,detail,explanation,RGB(224,210,185),DT_LEFT|DT_WORDBREAK|DT_NOPREFIX,buttonFont.get());
    if(busy&&total) {
        const SolidBrush gold(Color(0xffdcb75e));
        const auto filled=static_cast<int>((width-pixels(24))*std::min(completed,total)/total);
        graphics.FillRectangle(&gold,left+pixels(12),r.bottom-pixels(67),filled,pixels(4));
    }
}
static LRESULT CALLBACK procedure(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    switch(message) {
        case WM_SIZE:if(primary)layout(hwnd);return 0;
        case WM_TIMER:
            if(wp==artworkTimer) {
                if(!addonsOpen&&!IsIconic(hwnd)&&(GetWindowLongW(slideshow,GWL_STYLE)&WS_VISIBLE))
                    advance_artwork(hwnd);
            } else if(wp==fadeTimer) {
                if(std::chrono::steady_clock::now()-fadeStart>=fadeDuration) {
                    KillTimer(hwnd,fadeTimer);
                    previousArtwork.reset();
                    prepare_next_artwork();
                }
                if(!addonsOpen&&!IsIconic(hwnd))InvalidateRect(slideshow,nullptr,FALSE);
            } else if(wp==updateTimer&&!addonsOpen&&!busy)run(0);
            return 0;
        case WM_GETMINMAXINFO:{auto limits=reinterpret_cast<MINMAXINFO*>(lp);limits->ptMinTrackSize={pixels(600),pixels(530)};return 0;}
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:case WM_PRINTCLIENT:{
            PAINTSTRUCT paint{};
            HDC dc=message==WM_PAINT?BeginPaint(hwnd,&paint):reinterpret_cast<HDC>(wp);
            RECT client{};
            GetClientRect(hwnd,&client);
            const RECT dirty=message==WM_PAINT?paint.rcPaint:client;
            const int width=dirty.right-dirty.left,height=dirty.bottom-dirty.top;
            if(dc&&width>0&&height>0) {
                HDC buffer=CreateCompatibleDC(dc);
                HBITMAP surface=buffer?CreateCompatibleBitmap(dc,client.right,client.bottom):nullptr;
                HGDIOBJ old=surface?SelectObject(buffer,surface):nullptr;
                if(old) {
                    IntersectClipRect(buffer,dirty.left,dirty.top,dirty.right,dirty.bottom);
                    paint_window(buffer,client);
                    BitBlt(dc,dirty.left,dirty.top,width,height,buffer,dirty.left,dirty.top,SRCCOPY);
                    SelectObject(buffer,old);
                } else paint_window(dc,client);
                if(surface)DeleteObject(surface);
                if(buffer)DeleteDC(buffer);
            }
            if(message==WM_PAINT)EndPaint(hwnd,&paint);
            return 0;
        }
        case WM_CTLCOLORBTN:
            // The buffered owner draw paints the entire button.
            if((GetWindowLongW(reinterpret_cast<HWND>(lp),GWL_STYLE)&BS_TYPEMASK)==BS_OWNERDRAW)
                return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
            break;
        case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:case WM_CTLCOLORLISTBOX:{HDC dc=reinterpret_cast<HDC>(wp);SetTextColor(dc,RGB(239,230,207));SetBkColor(dc,RGB(24,20,15));return reinterpret_cast<LRESULT>(fieldBrush);}
        case WM_MEASUREITEM:{auto item=reinterpret_cast<MEASUREITEMSTRUCT*>(lp);if(item->CtlType==ODT_COMBOBOX){item->itemHeight=pixels(24);return TRUE;}break;}
        case WM_DRAWITEM:{auto item=reinterpret_cast<DRAWITEMSTRUCT*>(lp);RECT r=item->rcItem;
            if(item->CtlType==ODT_COMBOBOX){
                if(item->itemState&ODS_COMBOBOXEDIT){InvalidateRect(item->hwndItem,nullptr,FALSE);return TRUE;}
                const bool selected=(item->itemState&ODS_SELECTED)!=0;
                if(selected){
                    HBRUSH highlight=CreateSolidBrush(RGB(70,43,20));
                    FillRect(item->hDC,&r,highlight);
                    DeleteObject(highlight);
                }else FillRect(item->hDC,&r,fieldBrush);
                paint_combo_label(item->hwndItem,static_cast<int>(item->itemID),item->hDC,r,RGB(239,230,207));
                return TRUE;
            }
            if(item->CtlType!=ODT_BUTTON)break;paint_button(*item);return TRUE;}
        case WM_MOUSEWHEEL:
            if(addonsOpen){SendMessageW(addonList,message,wp,lp);return 0;}
            break;
        case WM_DISPLAYCHANGE:monitor_choices();refresh();return 0;
        case WM_COMMAND:
            if(folder&&reinterpret_cast<HWND>(lp)==folder&&HIWORD(wp)==EN_CHANGE) {
                checkedRoot.clear();
                updates={};
                refresh_update_caption();
                return 0;
            }
            if(LOWORD(wp)==22&&HIWORD(wp)==BN_CLICKED){run(7);return 0;}
            if(LOWORD(wp)==23&&HIWORD(wp)==BN_CLICKED){run(8);return 0;}
            if(LOWORD(wp)==21&&HIWORD(wp)==CBN_SELCHANGE){requestedGraphics=static_cast<GraphicsMode>(SendMessageW(graphicsBackend,CB_GETCURSEL,0,0));run(6);return 0;}
            if(LOWORD(wp)==17&&HIWORD(wp)==BN_CLICKED){SendMessageW(hwnd,WM_CLOSE,0,0);return 0;}
            if(LOWORD(wp)==16&&HIWORD(wp)==CBN_SELCHANGE){int choice=static_cast<int>(SendMessageW(gameMonitor,CB_GETCURSEL,0,0));try{save_monitor(choice>0&&static_cast<size_t>(choice)<=monitors.size()?utf8(monitors[choice-1].id):std::string{});detail=choice>0?L"The game opens in windowed mode and fits this monitor.":L"Using saved game display settings.";}catch(const std::exception& error){detail=wide(error.what());}refresh();InvalidateRect(hwnd,nullptr,FALSE);return 0;}
            if(LOWORD(wp)==18&&HIWORD(wp)==BN_CLICKED){auto url=wide(VerificationRepository);ShellExecuteW(hwnd,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return 0;}
            if(LOWORD(wp)==19&&HIWORD(wp)==BN_CLICKED){auto url=wide(VerificationCommunity);ShellExecuteW(hwnd,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return 0;}
            if(LOWORD(wp)==20&&HIWORD(wp)==BN_CLICKED&&mediaHelpUrl){auto url=wide(mediaHelpUrl);ShellExecuteW(hwnd,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return 0;}
            if(LOWORD(wp)==15&&HIWORD(wp)==BN_CLICKED){ShellExecuteW(hwnd,L"open",L"https://play.dungeonrunnersreborn.com/report-desync",nullptr,nullptr,SW_SHOWNORMAL);return 0;}
            if(LOWORD(wp)==13&&HIWORD(wp)==BN_CLICKED){ShellExecuteW(hwnd,L"open",L"https://play.dungeonrunnersreborn.com/",nullptr,nullptr,SW_SHOWNORMAL);return 0;}
            if(HIWORD(wp)==BN_CLICKED){switch(LOWORD(wp)){case 1:run(1);break;case 2:run(2);break;case 3:run(3);break;case 4:{BROWSEINFOW info{};info.hwndOwner=hwnd;info.lpszTitle=L"Choose the Dungeon Runners game folder";info.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;LPITEMIDLIST item=SHBrowseForFolderW(&info);wchar_t selected[MAX_PATH];if(item&&SHGetPathFromIDListW(item,selected)){try{root=game_root(selected);SetWindowTextW(folder,selected);run(0);}catch(const std::exception& error){detail=wide(error.what());InvalidateRect(hwnd,nullptr,FALSE);}}CoTaskMemFree(item);break;}case 5:InterlockedExchange(&cancelled,1);EnableWindow(cancel,FALSE);detail=L"Cancelling...";invalidate_status(hwnd);break;case 6:toggle_addons();break;case 9:addonsOpen=false;refresh();InvalidateRect(hwnd,nullptr,FALSE);break;case 10:ShellExecuteW(hwnd,L"open",L"https://www.dungeonrunnersreborn.com/",nullptr,nullptr,SW_SHOWNORMAL);break;case 11:ShellExecuteW(hwnd,L"open",L"https://dr-armory.com/",nullptr,nullptr,SW_SHOWNORMAL);break;case 12:ShellExecuteW(hwnd,L"open",L"https://discord.gg/hpXWhuS9Yj",nullptr,nullptr,SW_SHOWNORMAL);break;}}return 0;
        case status_message:{
            std::unique_ptr<State> state(reinterpret_cast<State*>(lp));
            if(InterlockedCompareExchange(&cancelled,0,0))return 0;
            status=wide(state->text);completed=state->done;total=state->size;
            const bool media=state->text=="Installing Media Feature Pack";
            if(media)detail=L"Approve the Windows prompt to add Media Feature Pack.";
            else if(total)detail=std::to_wstring(completed/1048576)+L" / "+std::to_wstring(total/1048576)+L" MiB";
            else detail=L"Please keep the launcher open.";
            const bool canCancel=state->text!="Installing"&&!media;
            if((IsWindowEnabled(cancel)!=0)!=canCancel)EnableWindow(cancel,canCancel);
            invalidate_status(hwnd);
            return 0;
        }
        case done_message:{
            std::unique_ptr<Done> done(reinterpret_cast<Done*>(lp));
            if(done->checked.game)updates.game=std::move(done->checked.game);
            if(done->checked.addons)updates.addons=std::move(done->checked.addons);
            if(done->checked.launcher)updates.launcher=std::move(done->checked.launcher);
            refresh_update_caption();
            busy=false;
            mediaHelpUrl=done->mediaUrl;
            status=done->mediaTitle?wide(done->mediaTitle):done->error.empty()?L"Ready":
                done->error==ApplicationControlHelp?wide(ApplicationControlTitle):L"Could not finish";
            detail=wide(done->error);
            if(done->checkedReleases&&updates.available()) {
                status=L"Updates available";
                detail=updates.description()+(detail.empty()?L"":L". "+detail);
            } else if(done->checkedReleases&&done->error.empty()&&installed) {
                status=L"Everything is up to date";
                detail=L"Release check completed.";
            }
            refresh();
            if(closing||done->close)DestroyWindow(hwnd);
            return 0;
        }
        case WM_CLOSE:if(busy){closing=true;InterlockedExchange(&cancelled,1);EnableWindow(cancel,FALSE);detail=L"Finishing the current operation...";invalidate_status(hwnd);}else DestroyWindow(hwnd);return 0;
        case WM_DESTROY:
            KillTimer(hwnd,artworkTimer);KillTimer(hwnd,fadeTimer);KillTimer(hwnd,updateTimer);
            PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,message,wp,lp);
}
static void preview(const Path& destination) {
    RECT rect;GetClientRect(window,&rect);HDC dc=GetDC(window),memory=CreateCompatibleDC(dc);HBITMAP surface=CreateCompatibleBitmap(dc,rect.right,rect.bottom);HGDIOBJ old=SelectObject(memory,surface);
    SendMessageW(window,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(memory),PRF_CLIENT);
    for(HWND child=GetWindow(window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)){
        if(!(GetWindowLongW(child,GWL_STYLE)&WS_VISIBLE))continue;
        RECT area;
        GetWindowRect(child,&area);
        MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&area),2);
        const int saved=SaveDC(memory);
        SetViewportOrgEx(memory,area.left,area.top,nullptr);
        LPARAM flags=PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND;
        if(child==addonList) {
            IntersectClipRect(memory,0,0,area.right-area.left,area.bottom-area.top);
            flags|=PRF_CHILDREN;
        }
        SendMessageW(child,WM_PRINT,reinterpret_cast<WPARAM>(memory),flags);
        RestoreDC(memory,saved);
    }
    if(!addonsOpen){
        RECT field{};GetWindowRect(folder,&field);
        MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&field),2);
        FillRect(memory,&field,fieldBrush);
        HBRUSH edge=CreateSolidBrush(RGB(137,105,61));FrameRect(memory,&field,edge);DeleteObject(edge);
        field.left+=6;
        text(memory,L"C:\\Games\\Dungeon Runners",field,RGB(239,230,207),DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    }
    CLSID encoder;require(SUCCEEDED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&encoder)),"Cannot initialize PNG encoder.");
    {Gdiplus::Bitmap output(surface,nullptr);require(output.Save(destination.c_str(),&encoder)==Gdiplus::Ok,"Cannot save launcher preview.");}
    SelectObject(memory,old);DeleteObject(surface);DeleteDC(memory);ReleaseDC(window,dc);
}
int legacy_ui(bool smoke,const Path& previews,const Path& previewRoot) {
    if(smoke)verify_game_display();
    CoInitialize(nullptr);Gdiplus::GdiplusStartupInput input;ULONG_PTR graphics;require(Gdiplus::GdiplusStartup(&graphics,&input,nullptr)==Gdiplus::Ok,"Cannot initialize the launcher interface.");
    auto fontData=resource(204);
    DWORD fonts=0;
    HANDLE fontResource=AddFontMemResourceEx(fontData.data(),static_cast<DWORD>(fontData.size()),nullptr,&fonts);
    HDC screen=GetDC(nullptr);
    dpi=std::max(96,GetDeviceCaps(screen,LOGPIXELSX));
    ReleaseDC(nullptr,screen);
    fontCollection=std::make_unique<Gdiplus::PrivateFontCollection>();
    require(fontCollection->AddMemoryFont(fontData.data(),static_cast<INT>(fontData.size()))==Gdiplus::Ok,
        "Cannot load launcher typography.");
    auto regular=[&](int size){
        const Gdiplus::FontFamily face(L"Source Serif 4",fontCollection.get());
        auto result=std::make_unique<Gdiplus::Font>(&face,static_cast<float>(size)*dpi/96.f,
            Gdiplus::FontStyleRegular,Gdiplus::UnitPixel);
        require(result->GetLastStatus()==Gdiplus::Ok,"Cannot initialize launcher text.");
        return result;
    };
    compactFont=regular(12);bodyFont=regular(13);buttonFont=regular(14);titleFont=regular(17);
    background=bitmap(201);artwork=std::make_unique<ArtworkImage>(0);logo=bitmap(203);
    font=CreateFontW(-pixels(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,fontResource?L"Source Serif 4":L"Georgia");
    require(font!=nullptr,"Cannot initialize launcher text.");
    fieldBrush=CreateSolidBrush(RGB(24,20,15));
    root=under(local_data(),"Dungeon Runners");Path preference=under(local_data(),"Dungeon Runners Launcher/folder.txt");try{if(exists(preference))root=absolute(wide(string(read(preference,4096))));}catch(...){}
    if(exists(under(directory(self()),"DungeonRunners.exe")))root=directory(self());
    if(!previewRoot.empty())root=game_root(previewRoot);
    WNDCLASSW cls{};cls.lpfnWndProc=procedure;cls.hInstance=GetModuleHandleW(nullptr);cls.lpszClassName=L"DungeonRunnersWindowsLauncher";cls.hCursor=LoadCursor(nullptr,IDC_ARROW);cls.hIcon=LoadIconW(cls.hInstance,MAKEINTRESOURCEW(1));require(RegisterClassW(&cls)!=0,"Cannot register launcher window.");
    RECT desktop;SystemParametersInfoW(SPI_GETWORKAREA,0,&desktop,0);int width=std::min<int>(pixels(960),desktop.right-desktop.left),height=std::min<int>(pixels(800),desktop.bottom-desktop.top);
    window=CreateWindowExW(0,cls.lpszClassName,L"Dungeon Runners - Reborn",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,desktop.left+(desktop.right-desktop.left-width)/2,desktop.top+(desktop.bottom-desktop.top-height)/2,width,height,nullptr,nullptr,cls.hInstance,nullptr);require(window!=nullptr,"Cannot open launcher window.");
    WNDCLASSW artworkClass{};
    artworkClass.lpfnWndProc=artwork_proc;
    artworkClass.hInstance=cls.hInstance;
    artworkClass.hCursor=cls.hCursor;
    artworkClass.lpszClassName=L"DungeonRunnersLauncherArtwork";
    require(RegisterClassW(&artworkClass)!=0,"Cannot register the slideshow.");
    slideshow=CreateWindowExW(0,artworkClass.lpszClassName,L"",WS_CHILD|WS_CLIPSIBLINGS,
        0,0,100,100,window,nullptr,cls.hInstance,nullptr);
    require(slideshow!=nullptr,"Cannot open the slideshow.");
    auto button=[&](int id,const wchar_t* label){return CreateWindowExW(0,L"BUTTON",label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,0,0,100,30,window,reinterpret_cast<HMENU>(static_cast<intptr_t>(id)),cls.hInstance,nullptr);};
    primary=button(1,L"Install game");update=button(2,L"Update");repair=button(3,L"Repair");browse=button(4,L"Browse");cancel=button(5,L"Cancel");addons=button(6,L"Addons");addonClose=button(9,L"Close");website=button(10,L"Website");armory=button(11,L"Armory");discord=button(12,L"Discord");folder=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",root.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,100,25,window,nullptr,cls.hInstance,nullptr);SendMessageW(folder,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    leaderboard=button(13,L"Leaderboard");
    desync=button(15,L"Desync Report");quit=button(17,L"Quit");verifyRepository=button(18,L"GitHub repository");verifyCommunity=button(19,L"Discord community");
    mediaHelp=button(20,L"Microsoft help");
    addonInstallAll=button(22,L"Install all");addonRemoveAll=button(23,L"Uninstall all");
    WNDCLASSW addonClass{};
    addonClass.lpfnWndProc=addon_list_proc;
    addonClass.hInstance=cls.hInstance;
    addonClass.hCursor=cls.hCursor;
    addonClass.lpszClassName=L"DungeonRunnersAddonList";
    require(RegisterClassW(&addonClass)!=0,"Cannot register the addon list.");
    addonList=CreateWindowExW(WS_EX_CONTROLPARENT,addonClass.lpszClassName,L"",
        WS_CHILD|WS_VSCROLL|WS_CLIPCHILDREN,0,0,100,100,window,reinterpret_cast<HMENU>(14),cls.hInstance,nullptr);
    require(addonList!=nullptr,"Cannot open the addon list.");
    for(const auto& item:addon_catalog()) {
        const int id=firstAddonAction+static_cast<int>(addonRows.size());
        HWND action=CreateWindowExW(0,L"BUTTON",L"Install",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW|BS_NOTIFY,
            0,0,100,30,addonList,reinterpret_cast<HMENU>(static_cast<intptr_t>(id)),cls.hInstance,nullptr);
        require(action!=nullptr,"Cannot create the addon action.");
        addonRows.push_back({item.at("id"),wide(item.at("name")),wide(item.at("description")),action});
    }
    gameMonitor=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,0,0,100,200,window,reinterpret_cast<HMENU>(16),cls.hInstance,nullptr);
    monitorLabel=CreateWindowExW(0,L"STATIC",L"Game monitor",WS_CHILD|WS_VISIBLE|SS_CENTERIMAGE,0,0,100,25,window,nullptr,cls.hInstance,nullptr);
    monitorHint=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,0,0,100,18,window,nullptr,cls.hInstance,nullptr);
    createShortcut=CreateWindowExW(0,L"BUTTON",L"Create a desktop shortcut",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,
        0,0,100,22,window,reinterpret_cast<HMENU>(24),cls.hInstance,nullptr);
    SendMessageW(createShortcut,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    SendMessageW(createShortcut,BM_SETCHECK,BST_CHECKED,0);
    SendMessageW(monitorHint,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    SendMessageW(gameMonitor,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);SendMessageW(monitorLabel,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);monitor_choices();
    graphicsBackend=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,0,0,100,200,window,reinterpret_cast<HMENU>(21),cls.hInstance,nullptr);
    graphicsLabel=CreateWindowExW(0,L"STATIC",L"Graphics",WS_CHILD,0,0,100,25,window,nullptr,cls.hInstance,nullptr);
    graphicsHint=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,100,18,window,nullptr,cls.hInstance,nullptr);SendMessageW(graphicsHint,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    SendMessageW(graphicsBackend,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);SendMessageW(graphicsLabel,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    SendMessageW(graphicsBackend,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"Auto (recommended)"));SendMessageW(graphicsBackend,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"Standard"));SendMessageW(graphicsBackend,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"dgVoodoo"));
    for(HWND combo:{gameMonitor,graphicsBackend}){
        const auto procedure=GetWindowLongPtrW(combo,GWLP_WNDPROC);
        require(procedure!=0,"Cannot initialize the dropdown.");
        if(!nativeComboProc)nativeComboProc=reinterpret_cast<WNDPROC>(procedure);
        require(SetWindowLongPtrW(combo,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(combo_proc))!=0,
            "Cannot style the dropdown.");
        SendMessageW(combo,CB_SETITEMHEIGHT,static_cast<WPARAM>(-1),pixels(26));
    }
    refresh();
    if(!smoke||!previewRoot.empty())prepare_next_artwork();
    if(!previews.empty()){
        folders(previews);status=L"Ready";detail=L"";layout(window);
        if(!previewRoot.empty()) {
            auto checked=std::make_unique<Done>();
            check_updates(*checked);
            const auto error=checked->error;
            SendMessageW(window,done_message,0,reinterpret_cast<LPARAM>(checked.release()));
            Json report={{"game",updates.game?Json(*updates.game):Json()},
                {"addons",updates.addons?Json(*updates.addons):Json()},
                {"launcher",updates.launcher?Json(*updates.launcher):Json()},
                {"error",error},{"updateAvailable",updates.available()},{"dpi",dpi}};
            write(under(previews,"updates.json"),bytes(report.dump(2)));
        }
        preview(under(previews,"launcher.png"));
        if(!previewRoot.empty()) {
            require(SetTimer(window,artworkTimer,5000,nullptr)!=0,"Cannot start artwork rotation.");
            const DWORD start=GetTickCount();
            while((!artworkIndex||previousArtwork)&&GetTickCount()-start<7000) {
                MSG message{};
                if(PeekMessageW(&message,window,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
                else Sleep(10);
            }
            require(artworkIndex==1&&!previousArtwork,"Artwork did not rotate.");
            KillTimer(window,artworkTimer);
            preview(under(previews,"launcher-next.png"));
        }
        SendMessageW(graphicsBackend,CB_SETCURSEL,2,0);SetWindowTextW(graphicsHint,L"Compatibility renderer. Addons and settings are kept.");preview(under(previews,"graphics-dgvoodoo.png"));SendMessageW(graphicsBackend,CB_SETCURSEL,1,0);SetWindowTextW(graphicsHint,L"Standard graphics. Updates keep your choice.");preview(under(previews,"graphics-standard.png"));addonsOpen=true;refresh();preview(under(previews,"addons.png"));
        SetWindowPos(window,nullptr,0,0,pixels(640),pixels(560),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);preview(under(previews,"addons-small.png"));
        addonsOpen=false;status=wide(ApplicationControlTitle);detail=wide(ApplicationControlHelp);refresh();preview(under(previews,"application-control-small.png"));
        const auto failure=windows_audio_file_missing();
        status=wide(failure.title);detail=wide(failure.what());mediaHelpUrl=failure.help;refresh();preview(under(previews,"windows-audio-file-missing-small.png"));
        status=wide(MediaRestartTitle);detail=wide(MediaRestartText);refresh();preview(under(previews,"media-restart-small.png"));
        SetWindowPos(window,nullptr,0,0,pixels(960),pixels(800),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        status=wide(ApplicationControlTitle);detail=wide(ApplicationControlHelp);mediaHelpUrl=nullptr;refresh();preview(under(previews,"application-control.png"));DestroyWindow(window);
    }
    else if(smoke){status=L"Ready";detail=L"";DestroyWindow(window);}
    else{
        SetTimer(window,artworkTimer,5000,nullptr);
        SetTimer(window,updateTimer,300000,nullptr);
        run(0);
        ShowWindow(window,SW_SHOW);UpdateWindow(window);
    }
    MSG message;while(GetMessageW(&message,nullptr,0,0)>0){if(message.message==WM_KEYDOWN&&message.wParam==VK_ESCAPE){if(addonsOpen){addonsOpen=false;refresh();InvalidateRect(window,nullptr,FALSE);}else SendMessageW(window,WM_CLOSE,0,0);continue;}if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}}
    if(artworkLoader) {
        WaitForSingleObject(artworkLoader,INFINITE);
        CloseHandle(artworkLoader);
        artworkLoader=nullptr;
    }
    nextArtwork.image.reset();
    artworkCanvas.clear();
    background.reset();artwork.reset();previousArtwork.reset();logo.reset();buttonLabels.clear();
    titleFont.reset();bodyFont.reset();buttonFont.reset();compactFont.reset();fontCollection.reset();
    DeleteObject(font);DeleteObject(fieldBrush);
    if(fontResource)RemoveFontMemResourceEx(fontResource);
    Gdiplus::GdiplusShutdown(graphics);CoUninitialize();return 0;
}
}
