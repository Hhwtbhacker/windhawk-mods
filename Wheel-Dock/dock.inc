// Local modification of Taskbar Styler 1.10. GPL-3.0.
namespace wheelDock {
thread_local bool stopping=false;
struct Item {
    FrameworkElement view{nullptr};
    Media::Transform original{nullptr};
    Media::RectangleGeometry clip{nullptr};
    Media::TranslateTransform move;
    Media::Transform applied{nullptr};
    Media::RectangleGeometry mask;
    double x=0, width=0;
    bool live=false;
    // Coordinates in Dock space, independent of Windows' layout animation.
    int column=-1;
    double drawn=0,fromX=0,reveal=1,fromReveal=1;
    uint64_t opened=0;
    VisualStateGroup state{nullptr};
    winrt::event_token stateChanged{};
    winrt::weak_ref<FrameworkElement> statePanel;
    ULONGLONG releaseAt=0;
    void detachState() noexcept {
        try{if(state && stateChanged.value)state.CurrentStateChanged(stateChanged);}catch(...){}
        stateChanged={};state=nullptr;statePanel=winrt::weak_ref<FrameworkElement>{};
    }
    // Only animate the glyph, never the task button's hit box or its clip.
    winrt::event_token hoverIn{},hoverOut{};
    wuc::Visual glyph{nullptr};
    winrt::Windows::Foundation::Numerics::float3 baseScale{},baseCenter{};
    bool magnified=false,animateHover=true;
    DispatcherTimer* glyphCleanup=nullptr;
    static FrameworkElement findIcon(DependencyObject const& node,int depth){
        if(!depth)return nullptr;
        int n=Media::VisualTreeHelper::GetChildrenCount(node);
        for(int j=0;j<n;++j){
            auto e=Media::VisualTreeHelper::GetChild(node,j).try_as<FrameworkElement>();
            if(!e || e.Visibility()!=Visibility::Visible)continue;
            if(e.Name()==L"Icon" && e.ActualWidth()>0 && e.ActualHeight()>0)return e;
            if(auto child=findIcon(e,depth-1))return child;
        }
        return nullptr;
    }
    void restoreGlyph() noexcept {
        if(!glyph)return;
        try{
            glyph.StopAnimation(L"Scale");
            glyph.Scale(baseScale);
            glyph.CenterPoint(baseCenter);
        }catch(...){}
        glyph=nullptr;releaseAt=0;
        magnified=false;
    }
    void zoom(bool over) noexcept {
        if(over==magnified || stopping)return;
        try{
            if(over){
                auto icon=findIcon(view,5);
                if(!icon)return;
                auto v=wuxh::ElementCompositionPreview::GetElementVisual(icon);
                if(v!=glyph){
                    restoreGlyph();
                    glyph=v;
                    baseScale=v.Scale();
                    baseCenter=v.CenterPoint();
                }
                glyph.CenterPoint({float(icon.ActualWidth()/2),float(icon.ActualHeight()/2),0.f});
            }
            if(!glyph)return;
            auto goal=baseScale;
            if(over){goal.x*=1.32f;goal.y*=1.32f;}
            if(animateHover){
                auto compositor=glyph.Compositor();
                auto ease=compositor.CreateCubicBezierEasingFunction({.22f,.65f},{.28f,1.f});
                auto animation=compositor.CreateVector3KeyFrameAnimation();
                animation.Duration(std::chrono::milliseconds(over?155:190));
                // A missing 0% keyframe lets the compositor continue from the
                // current scale, including when a rapid reversal interrupts it.
                animation.InsertKeyFrame(1.f,goal,ease);
                glyph.StartAnimation(L"Scale",animation);
            }else glyph.Scale(goal);
            magnified=over;
            // Release the composition visual after its return animation ends.
            releaseAt=over?0:GetTickCount64()+220;
            if(!over && glyphCleanup && !glyphCleanup->IsEnabled())glyphCleanup->Start();
        }catch(...){restoreGlyph();}
    }
    void bindHover(bool motion){
        animateHover=motion;
        hoverIn=view.PointerEntered([this](auto&&,auto&&){zoom(true);});
        hoverOut=view.PointerExited([this](auto&&,auto&&){zoom(false);});
    }
    template<class F> bool running(F const& invalidate){
        if(view.Name()!=L"TaskListButton")return false;
        if(!Media::VisualTreeHelper::GetChildrenCount(view)){detachState();return opened!=0;}
        auto panel=Media::VisualTreeHelper::GetChild(view,0).try_as<FrameworkElement>();
        if(!panel)return opened!=0;
        if(state && statePanel.get()!=panel)detachState();
        if(!state){
            for(auto g:VisualStateManager::GetVisualStateGroups(panel)){
                if(g.Name()!=L"RunningIndicatorStates")continue;
                stateChanged=g.CurrentStateChanged(invalidate);
                statePanel=winrt::make_weak(panel);
                state=g;
                break;
            }
        }
        auto current=state?state.CurrentState():nullptr;
        if(!current)return opened!=0;
        auto n=current.Name();
        return !n.empty() && !n.starts_with(L"NoRunning") && n!=L"Normal";
    }
    void reset() noexcept {
        detachState();
        try{if(hoverIn.value)view.PointerEntered(hoverIn);}catch(...){}
        try{if(hoverOut.value)view.PointerExited(hoverOut);}catch(...){}
        restoreGlyph();
        try {
            if(view && view.RenderTransform()==applied) view.RenderTransform(original);
            if(view && view.Clip()==mask) view.Clip(clip);
        } catch (...) {}
    }
    ~Item(){reset();}
};
struct Dock {
    winrt::weak_ref<FrameworkElement> list;
    winrt::weak_ref<UIElement> root;
    winrt::event_token layout{};
    winrt::event_token wheel{};
    DispatcherTimer glyphCleanup;
    winrt::event_token cleanupTick{};
    std::unordered_map<void*,Item> items;
    // Stable map nodes own the views. Reuse the ordering until a layout or
    // running-state change invalidates it. Clear pointers before erasing nodes.
    std::vector<Item*> order,mid,run;
    double lo=0;
    bool dirty=true;
    void invalidate() noexcept {
        if(stopping || closing)return;
        dirty=true;
        try{if(!settle.IsEnabled())settle.Start();}catch(...){}
    }
    bool closing=false;
    double offset=0, limit=0, center=0, span=0;
    bool busy=false;
    int fixedCount=std::clamp(Wh_GetIntSetting(L"fixedCount"),0,18);
    double scrollStart=0,rightStart=0,rightOffset=0,rightLimit=0;
    uint64_t serial=0;
    winrt::event_token listWheel{},trackTick{};
    winrt::Windows::Foundation::IInspectable pressed{nullptr},moved{nullptr},released{nullptr};
    Input::Pointer contact{nullptr};
    winrt::weak_ref<UIElement> source;
    DispatcherTimer track;
    POINT down{};
    double scale=1,origin=0;
    bool dragging=false;
    int zone=0;

    // AddHandler also receives events marked handled by the native button.
    static auto handler(Input::PointerEventHandler const& fn){
        return winrt::box_value(fn);
    }
    void pan() noexcept {
        if(!zone || !contact || stopping)return;
        try {
            POINT cursor;
            if(!GetCursorPos(&cursor))return;
            double diff=(down.x-cursor.x)/scale;
            if(!dragging){
                if(std::abs(diff)<3)return;
                auto h=root.get();
                if(!h)return;
                dragging=true;
                // Cancel the native press only after horizontal motion.
                auto e=source.get();
                while(e && e!=h){
                    if(auto caps=e.PointerCaptures();caps && caps.Size())
                        e.ReleasePointerCapture(contact);
                    auto parent=Media::VisualTreeHelper::GetParent(e);
                    e=parent?parent.try_as<UIElement>():nullptr;
                }
                h.CapturePointer(contact);

            }
            double next=std::clamp(origin+diff,0.,rightLimit);
            if(next==rightOffset)return;
            rightOffset=next;
            update();
        }catch(...){}
    }
    // ShellExperienceHost anchors Jump Lists to the untransformed task slot.
    // Only reposition its foreground popup after a task-button right press.
    DispatcherTimer menuTimer;
    winrt::event_token menuTick{};
    POINT menuPoint{};
    HMONITOR menuMonitor=nullptr;
    int attempts=0,stable=0;
    HWND popup=nullptr;
    static bool isJumpHost(HWND w){
        wchar_t cls[96]{};
        if(!w || !IsWindowVisible(w) || !GetClassNameW(w,cls,96) ||
           wcscmp(cls,L"Windows.UI.Core.CoreWindow"))return false;
        DWORD pid=0;
        GetWindowThreadProcessId(w,&pid);
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(!process)return false;
        wchar_t path[MAX_PATH]{};
        DWORD size=MAX_PATH;
        bool ok=QueryFullProcessImageNameW(process,0,path,&size);
        CloseHandle(process);
        auto name=wcsrchr(path,L'\\');
        return ok && name && !_wcsicmp(name+1,L"ShellExperienceHost.exe");
    }
    void alignMenu(){
        if(stopping || --attempts<=0){menuTimer.Stop();return;}
        HWND w=GetForegroundWindow();
        if(popup && popup!=w){menuTimer.Stop();return;}
        if(!popup && !isJumpHost(w))return;
        RECT box{};
        MONITORINFO mi{sizeof(mi)};
        if(!GetWindowRect(w,&box) || !GetMonitorInfoW(menuMonitor,&mi) ||
           MonitorFromWindow(w,MONITOR_DEFAULTTONULL)!=menuMonitor)return;
        int width=box.right-box.left;
        auto& bounds=mi.rcMonitor;
        int slack=MulDiv(96,GetDpiForWindow(w),96);
        if(width<80 || width>(bounds.right-bounds.left)/2 ||
           box.bottom-box.top<40 || abs(box.bottom-menuPoint.y)>slack)return;
        popup=w;
        int x=std::clamp(int(menuPoint.x)-width/2,int(bounds.left),int(bounds.right)-width);
        if(abs(box.left-x)>1){
            stable=0;
            SetWindowPos(w,nullptr,x,box.top,0,0,SWP_NOSIZE|SWP_NOZORDER|
                SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_ASYNCWINDOWPOS);
        }else if(++stable>=12)menuTimer.Stop();
    }
    void armMenu(UIElement const& host, float x){
        POINT pt{};
        if(!GetCursorPos(&pt))return;
        for(auto& [_,i]:items){
            if(!i.live || i.view.Name()!=L"TaskListButton")continue;
            double left=i.x+(i.view.RenderTransform()==i.applied?i.move.X():0.);
            if(x<left || x>=left+i.width)continue;
            double dpiScale=host.XamlRoot().RasterizationScale();
            menuPoint=pt;
            menuPoint.x+=LONG(std::round((left+i.width/2-x)*dpiScale));
            menuMonitor=MonitorFromPoint(pt,MONITOR_DEFAULTTONEAREST);
            attempts=95;stable=0;popup=nullptr;
            menuTimer.Start();
            return;
        }
    }
    void setupInput(UIElement h){
        menuTimer.Interval(std::chrono::milliseconds(16));
        menuTick=menuTimer.Tick([this](auto&&,auto&&){try{alignMenu();}catch(...){}});

        track.Interval(std::chrono::milliseconds(16));
        trackTick=track.Tick([this](auto&&,auto&&){
            if(!zone || !(GetAsyncKeyState(VK_LBUTTON)&0x8000)){finish();return;}
            pan();
        });
        pressed=handler(Input::PointerEventHandler([this](auto&&,Input::PointerRoutedEventArgs const& a){
            try {
                auto host=root.get();
                if(!host || zone)return;
                auto p=a.GetCurrentPoint(host);
                if(p.Properties().IsRightButtonPressed()){
                    armMenu(host,p.Position().X);
                    return;
                }
                if(rightLimit<=0 || !p.Properties().IsLeftButtonPressed() ||
                   p.Position().X<rightStart || p.Position().X>=center+456.5)return;
                auto e=a.OriginalSource().try_as<UIElement>();
                if(!e || !GetCursorPos(&down))return;
                source=winrt::make_weak(e);
                scale=host.XamlRoot().RasterizationScale();
                origin=rightOffset;contact=a.Pointer();zone=2;

                track.Start();
            }catch(...){}
        }));
        moved=handler(Input::PointerEventHandler([this](auto&&,Input::PointerRoutedEventArgs const& a){
            if(zone && a.Pointer().PointerId()==contact.PointerId()){
                pan();if(dragging)a.Handled(true);
            }
        }));
        released=handler(Input::PointerEventHandler([this](auto&&,Input::PointerRoutedEventArgs const& a){
            if(zone && a.Pointer().PointerId()==contact.PointerId()){
                pan();if(dragging)a.Handled(true);
                finish();
            }
        }));
        h.AddHandler(UIElement::PointerPressedEvent(),pressed,true);
        h.AddHandler(UIElement::PointerMovedEvent(),moved,true);
        h.AddHandler(UIElement::PointerReleasedEvent(),released,true);
    }
    int region(double x){
        if(x<scrollStart || x>center+460) return 0;
        if(x>=rightStart) return rightLimit>0 ? 2 : 0;
        return limit>0 ? 1 : 0;
    }
    void finish(){
        track.Stop();
        if(dragging){
            double& v=zone==2?rightOffset:offset;
            v=std::round(v/44.)*44.;
            dragging=false;
            update();
        }
        zone=0;contact=nullptr;
    }
    // A sibling of the repeater, so dividers neither scroll nor receive input.
    Controls::Canvas dividers{nullptr};
    Controls::Border leftLine{nullptr},rightLine{nullptr};
    void addDividers() noexcept {
        if(dividers || stopping)return;
        try {
            auto r=list.get();
            if(!r || !r.IsLoaded())return;
            auto parent=Media::VisualTreeHelper::GetParent(r).try_as<Controls::Panel>();
            if(!parent)return;
            Controls::Canvas layer;
            layer.Height(24);
            layer.VerticalAlignment(VerticalAlignment::Center);
            layer.IsHitTestVisible(false);
            Controls::Canvas::SetZIndex(layer,100);
            auto line=[&](){
                Controls::Border b;
                b.Width(1);b.Height(24);
                b.RenderTransform(Media::TranslateTransform{});
                b.Background(Media::SolidColorBrush(winrt::Windows::UI::Color{115,255,255,255}));
                b.Visibility(Visibility::Collapsed);
                layer.Children().Append(b);
                return b;
            };
            leftLine=line();rightLine=line();
            parent.Children().Append(layer);
            dividers=layer;
        }catch(...){}
    }
    void positionDividers(bool left,bool right) noexcept {
        if(!dividers)return;
        try {
            auto h=root.get();
            if(!h)return;
            double base=dividers.TransformToVisual(h).TransformPoint({0,0}).X;
            auto place=[&](Controls::Border const& b,bool show,double centerX){
                if(show){
                    double x=std::round(centerX-base-0.5);
                    auto move=b.RenderTransform().as<Media::TranslateTransform>();
                    if(move.X()!=x)move.X(x);
                }
                auto v=show?Visibility::Visible:Visibility::Collapsed;
                if(b.Visibility()!=v)b.Visibility(v);
            };
            place(leftLine,left,scrollStart-8);
            place(rightLine,right,rightStart-8);
        }catch(...){}
    }
    void removeDividers() noexcept {
        if(!dividers)return;
        try {
            auto p=Media::VisualTreeHelper::GetParent(dividers).try_as<Controls::Panel>();
            uint32_t index;
            if(p && p.Children().IndexOf(dividers,index))p.Children().RemoveAt(index);
        }catch(...){}
    }
    // All columns share one clock. Only run the frame timer during reflow.
    DispatcherTimer frames;
    winrt::event_token frameTick{};
    ULONGLONG began=0;
    double progress=1,fromEdge=0,fade=0,fromFade=0;
    int previousRun=-1;
    double previousCenter=0;
    bool motion=true;
    void stopTransition(){
        progress=1;
        if(frames.IsEnabled())frames.Stop();
    }
    void advance(){
        double t=std::min(1.,double(GetTickCount64()-began)/260.);
        progress=t*t*(3.-2.*t);
        if(t>=1)stopTransition();
        update();
    }
    DispatcherTimer settle;
    winrt::event_token tick{};
    size_t lastCount=0;
    int remaining=0;
    void update() noexcept {
        if(busy || stopping || closing) return;
        busy=true;
        try { arrange(); } catch(...) {
            order.clear();mid.clear();run.clear();
            dirty=false;limit=rightLimit=0;
        }
        busy=false;
    }
    bool refresh(){
        auto r=list.get();
        auto host=root.get();
        order.clear();mid.clear();run.clear();
        if(!r || !host || !r.XamlRoot()){
            items.clear();stopTransition();previousRun=-1;
            return false;
        }
        center=r.XamlRoot().Size().Width/2.0;
        lo=1e6;
        for(auto& [_,i]:items) i.live=false;
        int count=Media::VisualTreeHelper::GetChildrenCount(r);
        double listX=r.TransformToVisual(host).TransformPoint({0,0}).X;
        for(int j=0;j<count;++j){
            auto e=Media::VisualTreeHelper::GetChild(r,j).try_as<FrameworkElement>();
            if(!e || e.Visibility()!=Visibility::Visible)continue;
            double width=e.ActualWidth();
            if(width<1)continue;
            auto key=winrt::get_abi(e);
            auto it=items.find(key);
            if(it==items.end()){
                auto cls=winrt::get_class_name(e);
                if(cls!=L"Taskbar.TaskListButton" && cls!=L"Taskbar.ExperienceToggleButton" &&
                   cls!=L"Taskbar.SearchBoxButton" && cls!=L"Taskbar.OverflowButton")continue;
            }
            auto slot=Controls::Primitives::LayoutInformation::GetLayoutSlot(e);
            double x=listX+slot.X;
            if(slot.Width<=0 || std::abs(slot.Width-width)>=1.1){
                x=e.TransformToVisual(host).TransformPoint({0,0}).X;
                if(it!=items.end() && e.RenderTransform()==it->second.applied)x-=it->second.move.X();
            }
            if(x < -2000 || x>center*2+2000)continue;
            auto& i=it==items.end()?items.try_emplace(key).first->second:it->second;
            if(!i.view){
                i.view=e;
                i.original=e.RenderTransform();
                i.clip=e.Clip();
                if(i.original){
                    Media::TransformGroup group;
                    group.Children().Append(i.original);
                    group.Children().Append(i.move);
                    i.applied=group;
                }else i.applied=i.move;
                i.glyphCleanup=&glyphCleanup;
                i.bindHover(motion);
            }
            i.live=true;
            i.x=x;i.width=width;lo=std::min(lo,x);
            order.push_back(&i);
        }
        std::erase_if(items,[](auto& p){return !p.second.live;});
        if(items.size()!=lastCount){
            lastCount=items.size();
            remaining=3;
        }
        if(items.empty()){
            limit=offset=rightLimit=rightOffset=0;stopTransition();previousRun=-1;
            positionDividers(false,false);return false;
        }
        // Use original XAML positions, independent of our previous translation.

        std::sort(order.begin(),order.end(),[](Item* a,Item* b){return a->x<b->x;});
        size_t pinned=std::min(order.size(),size_t(fixedCount));

        bool added=false;
        for(size_t j=0;j<order.size();++j){
            auto i=order[j];
            if(j<pinned){ i->opened=0; continue; }
            if(i->running([this](auto&&,auto&&){invalidate();})){
                if(!i->opened){i->opened=++serial;added=true;}
                run.push_back(i);
            }else{
                i->opened=0;
                mid.push_back(i);
            }
        }
        std::sort(run.begin(),run.end(),[](auto a,auto b){return a->opened<b->opened;});
        return added;
    }
    void arrange(){
        bool added=false;
        if(dirty){
            dirty=false;
            added=refresh();
        }
        if(order.empty())return;
        size_t pinned=std::min(order.size(),size_t(fixedCount));
        double start=center-456.5,end=center+456.5;
        double gap=pinned?16.:0.;
        double split=pinned?order[pinned-1]->x+order[pinned-1]->width-lo:0.;
        scrollStart=start+split+gap;
        int slots=std::clamp(int((end-scrollStart-16+.5)/44),1,5);
        double targetEdge=end-44.*std::min(int(run.size()),slots);
        bool changed=previousRun!=int(run.size()) || added;
        bool restart=changed && previousRun>=0 && previousCenter==center && motion && !zone;
        if(restart){
            // Retarget at the last painted positions, even on a rapid reversal.
            fromEdge=rightStart;fromFade=fade;
            progress=0;began=GetTickCount64();
            frames.Start();
        }else if(changed || previousCenter!=center || zone)stopTransition();
        previousRun=int(run.size());previousCenter=center;
        auto mix=[&](double a,double b){return progress>=1?b:a+(b-a)*progress;};
        rightStart=mix(fromEdge,targetEdge);
        fade=mix(fromFade,run.empty()?0.:1.);
        if(rightLine && rightLine.Opacity()!=fade)rightLine.Opacity(fade);
        positionDividers(pinned>0 && (!mid.empty() || !run.empty()),fade>0 && (pinned>0 || !mid.empty()));
        double stop=rightStart-16;
        // Scroll bounds use final geometry; clipping uses the animated edge.
        span=std::max(0.,targetEdge-16-scrollStart);
        limit=std::max(0.,44.*mid.size()-span);
        rightLimit=std::max(0.,44.*run.size()-(end-targetEdge));
        if(added && !zone) rightOffset=rightLimit;
        rightOffset=std::clamp(rightOffset,0.,rightLimit);
        offset=std::clamp(offset,0.,limit);
        auto place=[&](Item& i,double target,double from,double to,int column){
            if(restart || i.column!=column){
                bool same=i.column==column;
                i.fromX=same?i.drawn:target;
                i.fromReveal=same?i.reveal:0.;
            }
            i.column=column;
            double x=i.drawn=column==0?target:mix(i.fromX,target);
            i.reveal=column==0?1.:mix(i.fromReveal,1.);
            if(i.reveal<1){
                double inset=(1.-i.reveal)*i.width/2;
                from=std::max(from,x+inset);
                to=std::min(to,x+i.width-inset);
            }
            double dx=x-i.x;
            double left=std::clamp(from-x,0.,i.width);
            double right=std::max(left,std::clamp(to-x,0.,i.width));
            winrt::Windows::Foundation::Rect rect{float(left),-64.f,float(right-left),192.f};
            if(i.mask.Rect()!=rect) i.mask.Rect(rect);
            // The shell can reset a zero-width clip when auto-hide resumes.
            // Keep fully clipped buttons outside the viewport as well.
            // Stay above -2000 to distinguish our translation from recycled items.
            if(right<=left){dx=-1000.-i.x;i.zoom(false);}
            if(i.move.X()!=dx) i.move.X(dx);
            if(i.view.Clip()!=i.mask) i.view.Clip(i.mask);
            if(i.view.RenderTransform()!=i.applied) i.view.RenderTransform(i.applied);
        };
        for(size_t j=0;j<pinned;++j)
            place(*order[j],start+order[j]->x-lo,start,scrollStart-gap,0);
        for(size_t j=0;j<mid.size();++j)
            place(*mid[j],scrollStart+j*44.-offset,scrollStart,stop,1);
        for(size_t j=0;j<run.size();++j)
            place(*run[j],targetEdge+j*44.-rightOffset,rightStart,end,2);
    }
    Input::PointerEventHandler onWheel{nullptr};
    void attach(FrameworkElement r,UIElement host){
        list=winrt::make_weak(r);
        root=winrt::make_weak(host);
        BOOL enabled=TRUE;
        if(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0))motion=enabled;
        frames.Interval(std::chrono::milliseconds(16));
        frameTick=frames.Tick([this](auto&&,auto&&){
            if(!stopping && progress<1)advance();
        });
        glyphCleanup.Interval(std::chrono::milliseconds(240));
        cleanupTick=glyphCleanup.Tick([this](auto&&,auto&&){
            auto now=GetTickCount64();
            bool pending=false;
            for(auto& [_,i]:items){
                if(!i.releaseAt)continue;
                if(now>=i.releaseAt)i.restoreGlyph();
                else pending=true;
            }
            if(!pending)glyphCleanup.Stop();
        });
        // Coalesce XAML notifications. No periodic work when the Dock is idle.
        settle.Interval(std::chrono::milliseconds(16));
        tick=settle.Tick([this](auto&&,auto&&){
            if(closing || stopping)return;
            if(!dividers){addDividers();if(dividers)dirty=true;}
            if(remaining>0){--remaining;dirty=true;}
            if(dirty)update();
            if(!remaining && !dirty)settle.Stop();
        });
        remaining=3;
        settle.Start();
        layout=r.LayoutUpdated([this](auto&&,auto&&){invalidate();});
        onWheel=Input::PointerEventHandler([this](auto&&,Input::PointerRoutedEventArgs const& a){
            try {
                auto h=root.get();
                if(!h || dragging) return;
                auto p=a.GetCurrentPoint(h);

                int z=region(p.Position().X);
                if(!z) return;
                auto props=p.Properties();
                int d=props.MouseWheelDelta();
                if(!d) return;
                stopTransition();
                (z==2?rightOffset:offset)+=(props.IsHorizontalMouseWheel()?1:-1)*d*44./120.;
                update();
                a.Handled(true);
            }catch(...){}
        });
        wheel=host.PointerWheelChanged(onWheel);
        listWheel=r.PointerWheelChanged(onWheel);
        try{setupInput(host);}
        catch(...){}
        update();
    }
    ~Dock(){
        closing=true;
        try{glyphCleanup.Stop();if(cleanupTick.value)glyphCleanup.Tick(cleanupTick);}catch(...){}
        try{frames.Stop();if(frameTick.value)frames.Tick(frameTick);}catch(...){}

        try{menuTimer.Stop();if(menuTick.value)menuTimer.Tick(menuTick);}catch(...){}
        try{track.Stop();if(trackTick.value)track.Tick(trackTick);}catch(...){}
        try {
            if(auto h=root.get()){
                if(pressed)h.RemoveHandler(UIElement::PointerPressedEvent(),pressed);
                if(moved)h.RemoveHandler(UIElement::PointerMovedEvent(),moved);
                if(released)h.RemoveHandler(UIElement::PointerReleasedEvent(),released);
            }
        } catch(...){}
        try {settle.Stop();settle.Tick(tick);} catch(...){}
        try {if(auto r=list.get()) {r.LayoutUpdated(layout);r.PointerWheelChanged(listWheel);}} catch(...){}
        try {if(auto h=root.get()) {h.PointerWheelChanged(wheel);}} catch(...){}
        order.clear();mid.clear();run.clear();
        items.clear();
        removeDividers();
    }
};
thread_local std::list<Dock> docks;
void watch(FrameworkElement e) noexcept {
    try {
        if(stopping)return;
        if(e.Name()!=L"TaskbarFrameRepeater"){
            if(e.Name()!=L"TaskListButton") return;
            e=Media::VisualTreeHelper::GetParent(e).try_as<FrameworkElement>();
            if(!e || e.Name()!=L"TaskbarFrameRepeater") return;
        }
        if(!e.XamlRoot()) return;
        auto h=e.XamlRoot().Content();
        if(!h) return;
        docks.remove_if([](auto& d){return !d.list.get();});
        for(auto& d:docks) if(d.list.get()==e) return;
        docks.emplace_back().attach(e,h);
    } catch(...) {}
}
}
