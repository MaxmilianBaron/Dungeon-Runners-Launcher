#include "launcher.h"
#include "application_control_help.h"
#include "windows_media_setup.h"
#include <commctrl.h>
#include <gdiplus.h>
#include <cmath>

namespace dr {
static HWND window=nullptr,primary=nullptr,update=nullptr,repair=nullptr,folder=nullptr,browse=nullptr,cancel=nullptr,quit=nullptr,addons=nullptr,addonInstall=nullptr,addonRemove=nullptr,addonClose=nullptr,addonList=nullptr,addonDescription=nullptr,website=nullptr,armory=nullptr,discord=nullptr,leaderboard=nullptr,desync=nullptr,gameMonitor=nullptr,monitorLabel=nullptr,verifyRepository=nullptr,verifyCommunity=nullptr,graphicsBackend=nullptr,graphicsLabel=nullptr,graphicsHint=nullptr;
static std::vector<GameMonitor> monitors;
static HFONT font=nullptr;
static std::unique_ptr<Gdiplus::Font> paintedFont,buttonFont;
struct ButtonInk {
    std::unique_ptr<Gdiplus::Bitmap> image;
    Gdiplus::Rect bounds;
};
static std::map<std::pair<Path,bool>,ButtonInk> buttonLabels;
static HBRUSH fieldBrush=nullptr;
static bool busy=false,closing=false,installed=false,addonsOpen=false,addonsInstalled=false;
static Path root;
static std::string activeAddon;
static GraphicsMode requestedGraphics=GraphicsMode::Auto;
static std::wstring status=L"Checking for updates",detail=L"Connecting to the release service...";
static HWND mediaHelp=nullptr;
static HWND addonInstallAll=nullptr,addonRemoveAll=nullptr;
static const char* mediaHelpUrl=nullptr;
static bool statusVisible() { return busy||!detail.empty(); }
static int guideExtra() { return mediaHelpUrl?90:detail==wide(ApplicationControlHelp)?76:0; }
static void layout(HWND hwnd);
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
static std::unique_ptr<Gdiplus::Bitmap> background,artwork,logo;
static const UINT status_message=WM_APP+1,done_message=WM_APP+2;
struct State { std::string text;uint64_t done,size; };
struct Done {std::string error;bool close;const char* mediaTitle;const char* mediaUrl;};
static std::unique_ptr<Gdiplus::Bitmap> bitmap(int id) {
    auto data=resource(id);HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,data.size());require(memory!=nullptr,"Cannot load artwork.");void* target=GlobalLock(memory);memcpy(target,data.data(),data.size());GlobalUnlock(memory);IStream* stream=nullptr;require(SUCCEEDED(CreateStreamOnHGlobal(memory,TRUE,&stream)),"Cannot load artwork stream.");
    Gdiplus::Bitmap image(stream);auto copy=std::unique_ptr<Gdiplus::Bitmap>(image.Clone(0,0,image.GetWidth(),image.GetHeight(),PixelFormat32bppARGB));stream->Release();return copy;
}
static void refresh() {
    installed=exists(under(root,"DungeonRunners.exe"));SetWindowTextW(primary,installed?L"Play":L"Install game");
    bool graphicsValid=true;
    try {auto mode=graphics_supported()?graphics_mode(root):GraphicsMode::Standard;SendMessageW(graphicsBackend,CB_SETCURSEL,static_cast<int>(mode),0);SetWindowTextW(graphicsHint,mode==GraphicsMode::Auto?L"Automatically selects graphics for this PC.":mode==GraphicsMode::DgVoodoo?L"Compatibility renderer. Addons and settings are kept.":L"Standard graphics. Updates keep your choice.");}catch(const std::exception& error){graphicsValid=false;status=L"Could not read graphics settings";detail=wide(error.what());}
    EnableWindow(graphicsBackend,!busy&&graphicsValid&&graphics_supported());
    ShowWindow(graphicsBackend,!addonsOpen&&graphics_supported()?SW_SHOW:SW_HIDE);ShowWindow(graphicsLabel,!addonsOpen&&graphics_supported()?SW_SHOW:SW_HIDE);ShowWindow(graphicsHint,!addonsOpen&&graphics_supported()?SW_SHOW:SW_HIDE);
    const bool policy=detail==wide(ApplicationControlHelp);
    ShowWindow(verifyRepository,policy?SW_SHOW:SW_HIDE);ShowWindow(verifyCommunity,policy?SW_SHOW:SW_HIDE);ShowWindow(mediaHelp,mediaHelpUrl?SW_SHOW:SW_HIDE);
    int choice=static_cast<int>(SendMessageW(addonList,CB_GETCURSEL,0,0));if(choice<0||static_cast<size_t>(choice)>=addon_catalog().size())choice=0;
    SendMessageW(addonList,CB_RESETCONTENT,0,0);
    for(const auto& item:addon_catalog()){std::string label=item.at("name");if(addon_installed(root,item.at("id")))label+=" (installed)";auto value=wide(label);SendMessageW(addonList,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(value.c_str()));}
    SendMessageW(addonList,CB_SETCURSEL,choice,0);const auto& selected=addon_catalog().at(choice);activeAddon=selected.at("id").get<std::string>();
    auto description=wide(selected.at("description").get<std::string>()+"\r\n\r\nSettings and history are kept. In game: ESC > Addons.");SetWindowTextW(addonDescription,description.c_str());
    addonsInstalled=addon_installed(root,activeAddon);SetWindowTextW(addonInstall,L"Install");SetWindowTextW(addonRemove,L"Uninstall");
    for(HWND item:{primary,update,repair,folder,browse,addons,addonInstall,addonRemove,gameMonitor})EnableWindow(item,!busy);EnableWindow(repair,!busy&&installed);EnableWindow(addonInstall,!busy&&installed);EnableWindow(addonRemove,!busy&&addonsInstalled);ShowWindow(cancel,busy?SW_SHOW:SW_HIDE);
    ShowWindow(addonInstall,addonsOpen?SW_SHOW:SW_HIDE);ShowWindow(addonRemove,addonsOpen&&addonsInstalled?SW_SHOW:SW_HIDE);ShowWindow(addonClose,addonsOpen?SW_SHOW:SW_HIDE);
    const bool installedRuntime=exists(under(root,"Addons/Runtime/Addons.dll"));
    ShowWindow(addonInstallAll,addonsOpen?SW_SHOW:SW_HIDE);ShowWindow(addonRemoveAll,addonsOpen&&installedRuntime?SW_SHOW:SW_HIDE);
    EnableWindow(addonInstallAll,!busy&&installed);EnableWindow(addonRemoveAll,!busy&&installedRuntime);
    ShowWindow(gameMonitor,addonsOpen?SW_HIDE:SW_SHOW);ShowWindow(monitorLabel,addonsOpen?SW_HIDE:SW_SHOW);ShowWindow(folder,addonsOpen?SW_HIDE:SW_SHOW);ShowWindow(browse,addonsOpen?SW_HIDE:SW_SHOW);ShowWindow(addonList,addonsOpen?SW_SHOW:SW_HIDE);ShowWindow(addonDescription,addonsOpen?SW_SHOW:SW_HIDE);EnableWindow(addonList,!busy);EnableWindow(addonInstall,!busy&&installed&&!addonsInstalled);layout(window);
}
static DWORD WINAPI work(void* parameter) {
    int action=static_cast<int>(reinterpret_cast<intptr_t>(parameter));Done result{};
    DWORD last=0;
    auto progress=[&](const std::string& phase,uint64_t done,uint64_t size){DWORD now=GetTickCount();if(size&&done<size&&now-last<100)return;last=now;auto state=new State{phase,done,size};if(!PostMessageW(window,status_message,0,reinterpret_cast<LPARAM>(state)))delete state;};
    try {
        if(action==0){manifest(download(feed,131072));}
        else if(action==4){install_addons(root,progress,activeAddon);}
        else if(action==5){remove_addon(root,progress,activeAddon);}
        else if(action==6){set_graphics(root,requestedGraphics,progress);}
        else if(action==7){install_addons(root,progress,"",true);}
        else if(action==8){remove_addons(root,progress);}
        else if(action==1&&installed){play(root,progress);}
        else {
            auto signed_bytes=download(feed,131072);install(root,signed_bytes,progress);entry_points(root);requirements(root,progress);ensure_arm_emulation(root,progress);ensure_graphics(root,progress);
            if(action==1)windows_media(progress);
            if(exists(under(root,"Addons/Runtime/Addons.dll")))install_addons(root,progress);
            if(action==2)result.close=update_launcher(root,progress);
        }
    }catch(const WindowsMediaError& error){result.error=error.what();result.mediaTitle=error.title;result.mediaUrl=error.help;}
    catch(const std::exception& error){result.error=error.what();}
    auto done=new Done(result);if(!PostMessageW(window,done_message,0,reinterpret_cast<LPARAM>(done)))delete done;return 0;
}
static void run(int action) {
    if(busy)return;wchar_t selected[MAX_PATH];GetWindowTextW(folder,selected,MAX_PATH);try{root=game_root(selected);refresh();}catch(const std::exception& error){detail=wide(error.what());InvalidateRect(window,nullptr,FALSE);return;}
    busy=true;mediaHelpUrl=nullptr;InterlockedExchange(&cancelled,0);completed=total=0;status=action==6?L"Changing graphics":action>=4?L"Checking addons":action==1&&installed?L"Preparing game":L"Checking for updates";detail=L"Connecting to the release service...";refresh();InvalidateRect(window,nullptr,FALSE);
    HANDLE thread=CreateThread(nullptr,0,work,reinterpret_cast<void*>(static_cast<intptr_t>(action)),0,nullptr);if(thread)CloseHandle(thread);else{busy=false;status=L"Could not finish";detail=L"Cannot start the operation.";refresh();}
}
static void layout(HWND hwnd) {
    RECT r;GetClientRect(hwnd,&r);int width=r.right,height=r.bottom,left=std::max(18,width/8),content=width-left*2,extra=guideExtra(),graphicsSpace=graphics_supported()?38:0;
    MoveWindow(folder,left,height-223-graphicsSpace-extra,content-86,25,TRUE);MoveWindow(browse,left+content-78,height-223-graphicsSpace-extra,78,25,TRUE);
    MoveWindow(monitorLabel,left,height-185-graphicsSpace-extra,132,25,TRUE);MoveWindow(gameMonitor,left+132,height-187-graphicsSpace-extra,std::max(80,content-132),200,TRUE);MoveWindow(graphicsLabel,left,height-185-extra,132,25,TRUE);MoveWindow(graphicsBackend,left+132,height-187-extra,std::max(80,content-132),200,TRUE);MoveWindow(graphicsHint,left,height-158-extra,content,18,TRUE);int middle=width/2;MoveWindow(primary,middle-267,height-49,126,32,TRUE);MoveWindow(update,middle-131,height-49,108,32,TRUE);MoveWindow(addons,middle-13,height-49,108,32,TRUE);MoveWindow(repair,middle+105,height-46,82,28,TRUE);MoveWindow(quit,middle+197,height-49,70,32,TRUE);MoveWindow(cancel,left+content-80,height-127-extra,80,27,TRUE);
    MoveWindow(verifyRepository,left+12,height-91,158,25,TRUE);
    MoveWindow(verifyCommunity,left+178,height-91,164,25,TRUE);
    MoveWindow(mediaHelp,left+12,height-91,132,25,TRUE);
    const int addonBottom=height-(statusVisible()?151+extra:61);
    MoveWindow(addonClose,left+content-92,165,70,28,TRUE);MoveWindow(addonList,left+22,201,content-44,230,TRUE);MoveWindow(addonDescription,left+22,238,content-44,std::max(32,addonBottom-289),TRUE);
    const int addonButtonWidth=std::min(116,(content-74)/4);
    int buttonLeft=left+22;
    for(HWND button:{addonInstall,addonRemove,addonInstallAll,addonRemoveAll}){
        MoveWindow(button,buttonLeft,addonBottom-39,addonButtonWidth,28,TRUE);
        buttonLeft+=addonButtonWidth+10;
    }
    const int linksTop=width<760?86:54;MoveWindow(website,left,linksTop,70,28,TRUE);MoveWindow(armory,left+76,linksTop,70,28,TRUE);MoveWindow(discord,left+content-70,linksTop,70,28,TRUE);InvalidateRect(hwnd,nullptr,FALSE);
    MoveWindow(leaderboard,left,linksTop+34,116,28,TRUE);
    MoveWindow(desync,left+content-138,linksTop+34,138,28,TRUE);
}
static void text(HDC dc,const std::wstring& value,RECT rect,COLORREF color,UINT format=DT_LEFT|DT_WORDBREAK,bool emphasis=false) {
    using namespace Gdiplus;
    Graphics graphics(dc);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    StringFormat layout;
    if(format&DT_CENTER)layout.SetAlignment(StringAlignmentCenter);
    if(format&DT_VCENTER)layout.SetLineAlignment(StringAlignmentCenter);
    if(format&DT_SINGLELINE)layout.SetFormatFlags(StringFormatFlagsNoWrap);
    if(format&DT_END_ELLIPSIS)layout.SetTrimming(StringTrimmingEllipsisCharacter);
    const RectF bounds(static_cast<REAL>(rect.left),static_cast<REAL>(rect.top),
        static_cast<REAL>(rect.right-rect.left),static_cast<REAL>(rect.bottom-rect.top));
    const SolidBrush ink(Color(255,GetRValue(color),GetGValue(color),GetBValue(color)));
    const auto* face=emphasis?buttonFont.get():paintedFont.get();
    if(emphasis) {
        const SolidBrush shadow(Color(220,18,8,3));
        RectF offset=bounds;offset.Y+=1;
        graphics.DrawString(value.c_str(),static_cast<INT>(value.size()),face,offset,&layout,&shadow);
    }
    graphics.DrawString(value.c_str(),static_cast<INT>(value.size()),face,bounds,&layout,&ink);
}
static ButtonInk render_button_label(const Path& label,bool disabled) {
    using namespace Gdiplus;
    const Rect area(0,0,512,48);
    auto image=std::make_unique<Bitmap>(area.Width,area.Height,PixelFormat32bppARGB);
    {
        Graphics graphics(image.get());
        graphics.Clear(Color(0,0,0,0));
        graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        const SolidBrush ink(disabled?Color(255,169,142,104):Color(255,255,213,131));
        graphics.DrawString(label.c_str(),static_cast<INT>(label.size()),buttonFont.get(),PointF(0,0),&ink);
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
static void paint_button(const DRAWITEMSTRUCT& item) {
    using namespace Gdiplus;
    const RECT& rect=item.rcItem;
    const Rect boundary(rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top);
    const bool pressed=(item.itemState&ODS_SELECTED)!=0, disabled=(item.itemState&ODS_DISABLED)!=0;
    const Color gold(255,disabled?100:168,disabled?80:125,disabled?50:60);
    {
        Graphics graphics(item.hDC);
        SolidBrush edge(gold);
        graphics.FillRectangle(&edge,boundary);
        const Rect inside(boundary.X+2,boundary.Y+2,boundary.Width-4,boundary.Height-4);
        LinearGradientBrush skin(inside,Color(255,disabled?45:pressed?80:138,disabled?24:20,13),
            Color(255,disabled?26:35,disabled?19:4,3),LinearGradientModeVertical);
        graphics.FillRectangle(&skin,inside);

        wchar_t label[80]{};
        GetWindowTextW(item.hwndItem,label,80);
        auto cached=buttonLabels.try_emplace(std::make_pair(Path(label),disabled));
        if(cached.second)cached.first->second=render_button_label(label,disabled);
        const auto& ink=cached.first->second;
        if(ink.image) {
            const auto& source=ink.bounds;
            const float scale=std::min(1.f,std::min((inside.Width-8.f)/source.Width,(inside.Height-5.f)/source.Height));
            const int width=static_cast<int>(std::lround(source.Width*scale));
            const int height=static_cast<int>(std::lround(source.Height*scale));
            const Rect centered(inside.X+(inside.Width-width)/2,inside.Y+(inside.Height-height)/2,width,height);
            graphics.DrawImage(ink.image.get(),centered,source.X,source.Y,source.Width,source.Height,UnitPixel);
        } else {
            text(item.hDC,label,rect,disabled?RGB(169,142,104):RGB(255,213,131),DT_CENTER|DT_VCENTER|DT_SINGLELINE,true);
        }
    }
    if(item.itemState&ODS_FOCUS){
        const RECT focus{rect.left+4,rect.top+4,rect.right-4,rect.bottom-4};
        HBRUSH ring=CreateSolidBrush(RGB(224,181,106));
        FrameRect(item.hDC,&focus,ring);
        DeleteObject(ring);
    }
}
static LRESULT CALLBACK procedure(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    switch(message) {
        case WM_SIZE:layout(hwnd);return 0;
        case WM_GETMINMAXINFO:{auto limits=reinterpret_cast<MINMAXINFO*>(lp);limits->ptMinTrackSize={600,520};return 0;}
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:case WM_PRINTCLIENT:{PAINTSTRUCT paint{};HDC dc=message==WM_PAINT?BeginPaint(hwnd,&paint):reinterpret_cast<HDC>(wp);RECT r;GetClientRect(hwnd,&r);HDC buffer=CreateCompatibleDC(dc);HBITMAP surface=CreateCompatibleBitmap(dc,r.right,r.bottom);HGDIOBJ old=SelectObject(buffer,surface);
            {Gdiplus::Graphics graphics(buffer);graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);graphics.Clear(Gdiplus::Color(255,16,14,12));if(background)graphics.DrawImage(background.get(),0,0,r.right,r.bottom);int left=std::max<int>(18,r.right/8),width=r.right-2*left;
            Gdiplus::Pen border(Gdiplus::Color(255,158,121,62),3);graphics.DrawRectangle(&border,5,5,r.right-11,r.bottom-11);if(logo){int logoWidth=r.right<760?260:300;graphics.DrawImage(logo.get(),(r.right-logoWidth)/2,r.right<760?12:25,logoWidth,logoWidth/4);}
            int top=156,height=r.bottom-401-(graphics_supported()?38:0)-guideExtra();if(artwork&&height>=112) {
                Gdiplus::SolidBrush black(Gdiplus::Color(255,0,0,0));
                graphics.FillRectangle(&black,left,top,width,height);
                const float image_width=std::min(static_cast<float>(width),height*1024.f/548.f);
                const float image_height=image_width*548.f/1024.f;
                graphics.DrawImage(artwork.get(),Gdiplus::RectF(left+(width-image_width)/2,
                    top+(height-image_height)/2,image_width,image_height),0.0f,224.0f,1024.0f,548.0f,Gdiplus::UnitPixel);
                graphics.DrawRectangle(&border,left,top,width,height);
            }
            if(addonsOpen&&height>0){height=r.bottom-(statusVisible()?151+guideExtra():61)-top;Gdiplus::SolidBrush panel(Gdiplus::Color(245,17,15,12));graphics.FillRectangle(&panel,left+2,top+2,width-4,height-4);graphics.DrawRectangle(&border,left,top,width,height);RECT heading={left+22,top+10,left+width-108,top+37};text(buffer,L"Dungeon Runners Addons",heading,RGB(243,204,132),DT_LEFT|DT_SINGLELINE,true);}
            if(statusVisible()){const int extra=guideExtra(), panelTop=r.bottom-139-extra;
            Gdiplus::SolidBrush dark(Gdiplus::Color(246,13,11,8));graphics.FillRectangle(&dark,left,panelTop,width,80+extra);
            Gdiplus::Pen edge(Gdiplus::Color(255,104,79,42));graphics.DrawRectangle(&edge,left,panelTop,width,80+extra);
            const RECT title={left+12,panelTop+9,left+width-(busy?94:12),panelTop+31};
            text(buffer,status,title,RGB(248,208,141),DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS,true);
            const RECT explanation={left+12,panelTop+35,left+width-12,r.bottom-(extra?99:68)};
            text(buffer,detail,explanation,RGB(242,229,202),DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
            if(busy&&total){Gdiplus::SolidBrush gold(Gdiplus::Color(255,220,183,94));graphics.FillRectangle(&gold,left+12,r.bottom-67,static_cast<int>((width-24)*std::min(completed,total)/total),4);}}}
            BitBlt(dc,0,0,r.right,r.bottom,buffer,0,0,SRCCOPY);SelectObject(buffer,old);DeleteObject(surface);DeleteDC(buffer);if(message==WM_PAINT)EndPaint(hwnd,&paint);return 0;}
        case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:case WM_CTLCOLORLISTBOX:{HDC dc=reinterpret_cast<HDC>(wp);SetTextColor(dc,RGB(239,230,207));SetBkColor(dc,RGB(24,20,15));return reinterpret_cast<LRESULT>(fieldBrush);}
        case WM_MEASUREITEM:{auto item=reinterpret_cast<MEASUREITEMSTRUCT*>(lp);if(item->CtlType==ODT_COMBOBOX){item->itemHeight=24;return TRUE;}break;}
        case WM_DRAWITEM:{auto item=reinterpret_cast<DRAWITEMSTRUCT*>(lp);RECT r=item->rcItem;
            if(item->CtlType==ODT_COMBOBOX){FillRect(item->hDC,&r,fieldBrush);const int selection=item->itemID==static_cast<UINT>(-1)?static_cast<int>(SendMessageW(item->hwndItem,CB_GETCURSEL,0,0)):static_cast<int>(item->itemID);if(selection>=0){wchar_t label[256]{};SendMessageW(item->hwndItem,CB_GETLBTEXT,selection,reinterpret_cast<LPARAM>(label));r.left+=6;text(item->hDC,label,r,RGB(241,201,122),DT_LEFT|DT_VCENTER|DT_SINGLELINE);}return TRUE;}
            if(item->CtlType!=ODT_BUTTON)break;paint_button(*item);return TRUE;}
        case WM_DISPLAYCHANGE:monitor_choices();refresh();return 0;
        case WM_COMMAND:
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
            if(LOWORD(wp)==14&&HIWORD(wp)==CBN_SELCHANGE){refresh();InvalidateRect(hwnd,nullptr,FALSE);return 0;}
            if(HIWORD(wp)==BN_CLICKED){switch(LOWORD(wp)){case 1:run(1);break;case 2:run(2);break;case 3:run(3);break;case 4:{BROWSEINFOW info{};info.hwndOwner=hwnd;info.lpszTitle=L"Choose the Dungeon Runners game folder";info.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;LPITEMIDLIST item=SHBrowseForFolderW(&info);wchar_t selected[MAX_PATH];if(item&&SHGetPathFromIDListW(item,selected)){try{root=game_root(selected);SetWindowTextW(folder,selected);refresh();}catch(const std::exception& error){detail=wide(error.what());InvalidateRect(hwnd,nullptr,FALSE);}}CoTaskMemFree(item);break;}case 5:InterlockedExchange(&cancelled,1);detail=L"Cancelling...";InvalidateRect(hwnd,nullptr,FALSE);break;case 6:addonsOpen=!addonsOpen;refresh();InvalidateRect(hwnd,nullptr,FALSE);break;case 7:run(4);break;case 8:run(5);break;case 9:addonsOpen=false;refresh();InvalidateRect(hwnd,nullptr,FALSE);break;case 10:ShellExecuteW(hwnd,L"open",L"https://www.dungeonrunnersreborn.com/",nullptr,nullptr,SW_SHOWNORMAL);break;case 11:ShellExecuteW(hwnd,L"open",L"https://dr-armory.com/",nullptr,nullptr,SW_SHOWNORMAL);break;case 12:ShellExecuteW(hwnd,L"open",L"https://discord.gg/hpXWhuS9Yj",nullptr,nullptr,SW_SHOWNORMAL);break;}}return 0;
        case status_message:{
            std::unique_ptr<State> state(reinterpret_cast<State*>(lp));status=wide(state->text);completed=state->done;total=state->size;
            const bool media=state->text=="Installing Media Feature Pack";
            if(media)detail=L"Approve the Windows prompt to add Media Feature Pack.";
            else if(total)detail=std::to_wstring(completed/1048576)+L" / "+std::to_wstring(total/1048576)+L" MiB";
            else detail=L"Please keep the launcher open.";
            EnableWindow(cancel,state->text!="Installing"&&!media);layout(hwnd);return 0;
        }
        case done_message:{std::unique_ptr<Done> done(reinterpret_cast<Done*>(lp));busy=false;mediaHelpUrl=done->mediaUrl;status=done->mediaTitle?wide(done->mediaTitle):done->error.empty()?L"Ready":done->error==ApplicationControlHelp?wide(ApplicationControlTitle):L"Could not finish";detail=wide(done->error);refresh();layout(hwnd);if(closing||done->close)DestroyWindow(hwnd);return 0;}
        case WM_CLOSE:if(busy){closing=true;InterlockedExchange(&cancelled,1);detail=L"Finishing the current operation...";InvalidateRect(hwnd,nullptr,FALSE);}else DestroyWindow(hwnd);return 0;
        case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,message,wp,lp);
}
static void preview(const Path& destination) {
    RECT rect;GetClientRect(window,&rect);HDC dc=GetDC(window),memory=CreateCompatibleDC(dc);HBITMAP surface=CreateCompatibleBitmap(dc,rect.right,rect.bottom);HGDIOBJ old=SelectObject(memory,surface);
    SendMessageW(window,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(memory),PRF_CLIENT);
    for(HWND child=GetWindow(window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))if(GetWindowLongW(child,GWL_STYLE)&WS_VISIBLE){RECT area;GetWindowRect(child,&area);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&area),2);int saved=SaveDC(memory);SetViewportOrgEx(memory,area.left,area.top,nullptr);SendMessageW(child,WM_PRINT,reinterpret_cast<WPARAM>(memory),PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND);if(child==addonList||child==gameMonitor||child==graphicsBackend){RECT selectedArea;GetClientRect(child,&selectedArea);selectedArea.left+=2;selectedArea.top+=2;selectedArea.right-=18;selectedArea.bottom-=2;DRAWITEMSTRUCT item{};item.CtlType=ODT_COMBOBOX;item.CtlID=child==addonList?14:child==gameMonitor?16:21;item.itemID=static_cast<UINT>(SendMessageW(child,CB_GETCURSEL,0,0));item.itemAction=ODA_DRAWENTIRE;item.itemState=ODS_COMBOBOXEDIT;item.hwndItem=child;item.hDC=memory;item.rcItem=selectedArea;SendMessageW(window,WM_DRAWITEM,14,reinterpret_cast<LPARAM>(&item));}RestoreDC(memory,saved);}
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
int legacy_ui(bool smoke,const Path& previews) {
    if(smoke)verify_game_display();
    CoInitialize(nullptr);Gdiplus::GdiplusStartupInput input;ULONG_PTR graphics;require(Gdiplus::GdiplusStartup(&graphics,&input,nullptr)==Gdiplus::Ok,"Cannot initialize the launcher interface.");
    auto regular=resource(204),bold=resource(205);
    auto collection=std::make_unique<Gdiplus::PrivateFontCollection>();
    const bool privateFonts=collection->AddMemoryFont(regular.data(),static_cast<int>(regular.size()))==Gdiplus::Ok
        &&collection->AddMemoryFont(bold.data(),static_cast<int>(bold.size()))==Gdiplus::Ok;
    DWORD regularCount=0,boldCount=0;
    const HANDLE regularHandle=AddFontMemResourceEx(regular.data(),static_cast<DWORD>(regular.size()),nullptr,&regularCount);
    const HANDLE boldHandle=AddFontMemResourceEx(bold.data(),static_cast<DWORD>(bold.size()),nullptr,&boldCount);
    background=bitmap(201);artwork=bitmap(202);logo=bitmap(203);
    font=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH|FF_ROMAN,regularHandle?L"Source Serif 4":L"Georgia");
    require(font!=nullptr,"Cannot initialize launcher text.");
    {
        Gdiplus::FontFamily family(privateFonts?L"Source Serif 4":L"Georgia",privateFonts?collection.get():nullptr);
        const auto* face=family.GetLastStatus()==Gdiplus::Ok?&family:Gdiplus::FontFamily::GenericSerif();
        paintedFont=std::make_unique<Gdiplus::Font>(face,16.f,Gdiplus::FontStyleRegular,Gdiplus::UnitPixel);
        buttonFont=std::make_unique<Gdiplus::Font>(face,16.f,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
        require(paintedFont->GetLastStatus()==Gdiplus::Ok&&buttonFont->GetLastStatus()==Gdiplus::Ok,"Cannot initialize launcher text rendering.");
    }
    fieldBrush=CreateSolidBrush(RGB(24,20,15));
    root=under(local_data(),"Dungeon Runners");Path preference=under(local_data(),"Dungeon Runners Launcher/folder.txt");try{if(exists(preference))root=absolute(wide(string(read(preference,4096))));}catch(...){}
    if(exists(under(directory(self()),"DungeonRunners.exe")))root=directory(self());
    WNDCLASSW cls{};cls.lpfnWndProc=procedure;cls.hInstance=GetModuleHandleW(nullptr);cls.lpszClassName=L"DungeonRunnersWindowsLauncher";cls.hCursor=LoadCursor(nullptr,IDC_ARROW);cls.hIcon=LoadIconW(cls.hInstance,MAKEINTRESOURCEW(1));require(RegisterClassW(&cls)!=0,"Cannot register launcher window.");
    RECT desktop;SystemParametersInfoW(SPI_GETWORKAREA,0,&desktop,0);int width=std::min<int>(960,desktop.right-desktop.left),height=std::min<int>(780,desktop.bottom-desktop.top);
    window=CreateWindowExW(0,cls.lpszClassName,L"Dungeon Runners - Reborn",WS_OVERLAPPEDWINDOW,desktop.left+(desktop.right-desktop.left-width)/2,desktop.top+(desktop.bottom-desktop.top-height)/2,width,height,nullptr,nullptr,cls.hInstance,nullptr);require(window!=nullptr,"Cannot open launcher window.");
    auto button=[&](int id,const wchar_t* label){return CreateWindowExW(0,L"BUTTON",label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,0,0,100,30,window,reinterpret_cast<HMENU>(static_cast<intptr_t>(id)),cls.hInstance,nullptr);};
    primary=button(1,L"Install game");update=button(2,L"Update");repair=button(3,L"Repair");browse=button(4,L"Browse");cancel=button(5,L"Cancel");addons=button(6,L"Addons");addonInstall=button(7,L"Install addons");addonRemove=button(8,L"Uninstall addons");addonClose=button(9,L"Close");website=button(10,L"Website");armory=button(11,L"Armory");discord=button(12,L"Discord");folder=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",root.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,100,25,window,nullptr,cls.hInstance,nullptr);SendMessageW(folder,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    leaderboard=button(13,L"Leaderboard");
    desync=button(15,L"Desync Report");quit=button(17,L"Quit");verifyRepository=button(18,L"GitHub repository");verifyCommunity=button(19,L"Discord community");
    mediaHelp=button(20,L"Microsoft help");
    addonInstallAll=button(22,L"Install all");addonRemoveAll=button(23,L"Uninstall all");
    addonList=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,0,0,100,230,window,reinterpret_cast<HMENU>(14),cls.hInstance,nullptr);
    addonDescription=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL,0,0,100,80,window,nullptr,cls.hInstance,nullptr);
    SendMessageW(addonList,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);SendMessageW(addonDescription,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    gameMonitor=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,0,0,100,200,window,reinterpret_cast<HMENU>(16),cls.hInstance,nullptr);
    monitorLabel=CreateWindowExW(0,L"STATIC",L"Game monitor",WS_CHILD|WS_VISIBLE|SS_CENTERIMAGE,0,0,100,25,window,nullptr,cls.hInstance,nullptr);
    SendMessageW(gameMonitor,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);SendMessageW(monitorLabel,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);monitor_choices();
    graphicsBackend=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,0,0,100,200,window,reinterpret_cast<HMENU>(21),cls.hInstance,nullptr);
    graphicsLabel=CreateWindowExW(0,L"STATIC",L"Graphics",WS_CHILD,0,0,100,25,window,nullptr,cls.hInstance,nullptr);
    graphicsHint=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,100,18,window,nullptr,cls.hInstance,nullptr);SendMessageW(graphicsHint,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    SendMessageW(graphicsBackend,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);SendMessageW(graphicsLabel,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    SendMessageW(graphicsBackend,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"Auto (recommended)"));SendMessageW(graphicsBackend,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"Standard"));SendMessageW(graphicsBackend,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"dgVoodoo"));
    layout(window);refresh();
    if(!previews.empty()){
        folders(previews);status=L"Ready";detail=L"";layout(window);preview(under(previews,"launcher.png"));SendMessageW(graphicsBackend,CB_SETCURSEL,2,0);SetWindowTextW(graphicsHint,L"Compatibility renderer. Addons and settings are kept.");preview(under(previews,"graphics-dgvoodoo.png"));SendMessageW(graphicsBackend,CB_SETCURSEL,1,0);SetWindowTextW(graphicsHint,L"Standard graphics. Updates keep your choice.");preview(under(previews,"graphics-standard.png"));addonsOpen=true;refresh();preview(under(previews,"addons.png"));
        SetWindowPos(window,nullptr,0,0,640,560,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);preview(under(previews,"addons-small.png"));
        addonsOpen=false;status=wide(ApplicationControlTitle);detail=wide(ApplicationControlHelp);refresh();preview(under(previews,"application-control-small.png"));
        const auto failure=windows_audio_file_missing();
        status=wide(failure.title);detail=wide(failure.what());mediaHelpUrl=failure.help;refresh();preview(under(previews,"windows-audio-file-missing-small.png"));
        status=wide(MediaRestartTitle);detail=wide(MediaRestartText);refresh();preview(under(previews,"media-restart-small.png"));
        SetWindowPos(window,nullptr,0,0,960,800,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        status=wide(ApplicationControlTitle);detail=wide(ApplicationControlHelp);mediaHelpUrl=nullptr;refresh();preview(under(previews,"application-control.png"));DestroyWindow(window);
    }
    else if(smoke){status=L"Ready";detail=L"";DestroyWindow(window);}
    else{ShowWindow(window,SW_SHOW);UpdateWindow(window);run(0);}
    MSG message;while(GetMessageW(&message,nullptr,0,0)>0){if(message.message==WM_KEYDOWN&&message.wParam==VK_ESCAPE){if(addonsOpen){addonsOpen=false;refresh();InvalidateRect(window,nullptr,FALSE);}else SendMessageW(window,WM_CLOSE,0,0);continue;}if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}}
    background.reset();artwork.reset();logo.reset();buttonLabels.clear();paintedFont.reset();buttonFont.reset();
    DeleteObject(font);DeleteObject(fieldBrush);
    if(regularHandle)RemoveFontMemResourceEx(regularHandle);
    if(boldHandle)RemoveFontMemResourceEx(boldHandle);
    collection.reset();Gdiplus::GdiplusShutdown(graphics);CoUninitialize();return 0;
}
}
