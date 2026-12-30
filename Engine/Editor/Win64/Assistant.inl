// Studio owns the model router. The player never links the authoring library.
    ai::Router router;
    ai::Transport transport=ai::http;
    bool ai_open=false;
    HWND prompt{};
    ai::Task task=ai::Task::scene;
    std::future<ai::Result> incoming;
    ai::Request outbound;
    std::uint64_t sent_at{};
    std::optional<Review> review;
    std::optional<assets::Package> proposed;
    std::wstring summary=L"选择任务后输入指令。未配置服务时，可以离线演练审批流程。";
    std::wstring receipt=L"尚未发送请求";
    static constexpr int pad=24;
    void position_prompt(){
        if(!prompt){
            prompt=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL|WS_BORDER,
                0,0,1,1,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
            if(!prompt) throw std::runtime_error("cannot create prompt");
            SendMessageW(prompt,WM_SETFONT,reinterpret_cast<WPARAM>(fonts[1]),FALSE);
            SendMessageW(prompt,EM_SETLIMITTEXT,600,0);
        }
        SetWindowPos(prompt,HWND_TOP,left+pad,top+91,w-left-right-2*pad,36,SWP_SHOWWINDOW);
    }
    std::string prompt_text() const{
        wchar_t buffer[604]{};
        int n=GetWindowTextW(prompt,buffer,604);
        if(!n) throw std::invalid_argument("enter a command");
        int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,buffer,n,nullptr,0,nullptr,nullptr);
        std::string result(size,0);
        WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,buffer,n,result.data(),size,nullptr,nullptr);
        return result;
    }
    void offer(Proposal plan){
        proposed.reset();review.emplace(doc,plan);
        if(review->open()){
            try{proposed=review->preview();}
            catch(...){review.reset();throw;}
            summary=L"等待确认。拒绝后不会保留此组的任何修改。";
        }else summary=L"独立灯光操作已应用，可用 Ctrl+Z 撤销。";
    }
    void request_model(ai::Request req){
        auto check=router.inspect(req);
        auto endpoint=router.service(req.task);
        if(!check.allowed()){
            std::wstring message=L"此请求包含项目白名单以外的数据。仅允许本次发送？\n\n项目  "+wide(req.project)
                +L"\n服务  "+wide(endpoint.url)+L"\n模型  "+wide(endpoint.model)+L"\n\n新增范围\n";
            for(auto& tag:check.missing) message+=L"  "+wide(tag.path)+L"   /   "+wide(tag.type)+L"\n";
            message+=L"\n实际内容\n";
            for(auto& part:req.parts) message+=wide(part.body)+L"\n";
            if(hidden || MessageBoxW(parent,message.c_str(),L"项目授权  /  单次请求",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES){
                note=L"已取消。本次请求未发送。";return;
            }
        }
        sent_at=doc.epoch();
        outbound=req;
        incoming=std::async(std::launch::async,[copy=router,req=std::move(req),once=!check.allowed(),connection=transport]{
            return copy.send(req,connection,[once](auto&,auto&){return once;});
        });
        note=L"等待模型回复    ·    "+wide(endpoint.model);
        summary=L"正在处理请求。断开连接将丢弃结果并停止后续转交。";
    }
    bool discarded=false;
    void poll_model(){
        if(!incoming.valid() || incoming.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready) return;
        try{
            auto result=incoming.get();
            if(discarded || sent_at!=doc.epoch()){
                summary=L"文档或连接已变化。返回结果已丢弃。";
            }else{
                auto endpoint=router.service(outbound.task);
                auto entry=wide(endpoint.model)+std::format(L"   {:.1f} ms",result.milliseconds);
                receipt=outbound.task==ai::Task::code && task==ai::Task::scene?receipt+L"    →    "+entry:entry;
                note=L"已接收回复。发送授权与项目写入审批分别处理。";
                if(outbound.task==ai::Task::debug) summary=wide(result.body);
                else{
                    auto plan=ai::decode(outbound.task,result.body);
                    if(plan.replace_bridge){
                        auto follow=ai::collaborate(outbound,plan);
                        summary=L"换桥建议等待编程模型复核。未提交任何修改。";
                        request_model(std::move(follow));
                        if(incoming.valid()) return;
                    }else{
                        if(task==ai::Task::scene && outbound.task==ai::Task::code) plan.replace_bridge=true;
                        offer(plan);
                    }
                }
            }
        }catch(const std::exception& e){
            note=L"协作未完成    ·    "+wide(e.what());summary=L"没有应用此次建议。请检查配置或输入后重新请求。";
        }catch(...){note=L"连接器无法处理回复。未执行任何建议。";summary=note;}
        discarded=false;outbound={};redraw();
    }
    void export_cpp(){
        auto data=doc.package().cpp();
        if(data.empty()) throw std::logic_error("no project header");
        auto path=source.parent_path()/"BridgePolicy.hpp";
        if(!hidden){
            auto detail=L"将当前声明导出到新文件。此独立副本不随撤销更新。\n\n"+path.wstring()+L"\n\n"+wide(data);
            if(MessageBoxW(parent,detail.c_str(),L"导出 C++ 头文件",MB_OKCANCEL|MB_DEFBUTTON2)!=IDOK) return;
        }
        fs::create_directories(path.parent_path());
        auto handle=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle==INVALID_HANDLE_VALUE) throw std::runtime_error("cannot create BridgePolicy.hpp (existing files protected)");
        DWORD written{};
        bool ok=WriteFile(handle,data.data(),DWORD(data.size()),&written,nullptr) && written==data.size() && FlushFileBuffers(handle);
        CloseHandle(handle);
        if(!ok) throw std::runtime_error("header export failed");
        note=L"已导出独立副本    ·    "+path.wstring();
    }
    void assistant_action(int id){
        if(doc.mode()!=Mode::edit || lab || graph_open) return;
        if(id==disconnect_models){
            router.disconnect();discarded=incoming.valid();outbound={};
            review.reset();proposed.reset();summary=L"服务和本次会话授权已清空。项目仍可手动编辑。";
            note=L"已断开    ·    已发出的请求无法撤回";
            return;
        }
        if(incoming.valid()) return;
        if(id==assistant){
            ai_open=!ai_open;
            ShowWindow(static_cast<HWND>(view->surface().handle),ai_open?SW_HIDE:SW_SHOWNA);
            if(ai_open){
                position_prompt();note=L"模型只能提出建议。可使用离线演练测试撤销和审批。";
            }else{
                ShowWindow(prompt,SW_HIDE);note=L"已返回场景";
            }
            return;
        }
        if(id==undo || id==redo){
            if(id==undo) doc.undo();else doc.redo();
            if(proposed) summary=L"文档已更改。此预览已过期，请拒绝后重试。";
            note=id==undo?L"已撤销":L"已重做";return;
        }
        if(id==deny_plan){
            if(review) review->reject();
            proposed.reset();summary=L"已拒绝整组变更。独立的灯光操作仍可单独撤销。";return;
        }
        if(id==accept_plan && proposed){
            review->approve();proposed.reset();
            summary=L"整组已应用，Ctrl+Z 可一步撤销。返回场景后可以保存和生成运行包。";return;
        }
        if(proposed) return;
        if(id>=task_button && id<task_button+4) task=ai::Task(id-task_button);
        if(id==try_plan){
            if(GetWindowTextLengthW(prompt)==0)
                SetWindowTextW(prompt,L"将光照改为雨后，并把桥面改为加固结构");
            receipt=L"离线固定示例    ·    0 次请求";
            offer(Proposal{2,true,18000});
            note=L"演练已将光照设为雨后。换桥和 C++ 声明等待确认。";
        }
        if(id==send_request){
            receipt=L"尚未收到回复";
            request_model(ai::begin(task,ai::project_id(source),prompt_text(),doc.package()));
        }
        if(id==export_header) export_cpp();
    }
    void draw_assistant(HDC dc){
        bool idle=!incoming.valid(),free=idle && !proposed;
        const int x=left+pad,rx=w-right,a=rx-left-2*pad;
        auto button=[&](Box b,int id,std::wstring_view label,bool selected=false,bool enabled=true){
            if(enabled) hits.push_back({b,id});
            fill(dc,b,!enabled?rgb(0x222933):selected?mint:hover==id?rgb(0x465568):edge,9);
            text(dc,b,label,!enabled?rgb(0x84909d):selected?dark:bright,0,DT_CENTER);
        };
        fill(dc,{0,0,w,h},outer);
        fill(dc,{0,0,w,top},panel);
        fill(dc,{0,top+1,left,h-top-31},dark);
        fill(dc,{rx,top+1,right,h-top-31},dark);
        text(dc,{18,0,left-20,top},L"MAJOTO    助手",bright,3);
        button({x,15,94,34},assistant,L"‹  返回场景",false,idle);
        button({x+102,15,62,34},undo,L"撤销",false,idle && doc.can_undo());
        button({x+172,15,62,34},redo,L"重做",false,idle && doc.can_redo());
        button({rx-156,15,132,34},export_header,L"导出 C++ 声明",false,free && doc.package().bridge_header);
        text(dc,{rx+18,0,right-34,top},source.filename().wstring()+(doc.dirty()?L"   ·   未保存":L""),doc.dirty()?gold:muted,1,DT_RIGHT);
        text(dc,{18,top+12,left-30,35},L"任务路由",bright,2);
        static const wchar_t* titles[]={L"场景编辑",L"编程协作",L"材质制作",L"调试分析"};
        for(int i=0;i<4;++i){
            auto key=ai::Task(i);
            int y=top+58+i*79;
            button({15,y,left-30,37},task_button+i,titles[i],key==task,free);
            text(dc,{19,y+39,left-38,24},router.configured(key)?wide(router.service(key).model):L"未配置",muted,0,DT_CENTER);
        }
        button({15,h-154,left-30,38},try_plan,L"离线演练    /    换桥",false,free);
        button({15,h-105,left-30,38},disconnect_models,L"断开全部模型");
        text(dc,{x,top+10,a,42},titles[unsigned(task)],bright,3);
        text(dc,{x,top+49,a,32},L"输入指令    ·    只提交本次输入与任务所需的选定属性",muted,1);
        if(hidden){
            auto previous=SaveDC(dc);
            SetViewportOrgEx(dc,x,top+91,nullptr);
            SendMessageW(prompt,WM_PRINT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND);
            RestoreDC(dc,previous);
        }
        button({x+a-110,top+141,110,35},send_request,L"发送指令",true,free && router.configured(task));
        text(dc,{x,top+142,a-123,32},receipt,mint,0);
        const int y=top+197;
        fill(dc,{x,y,a,1},edge);
        text(dc,{x,y+8,a,43},proposed?L"待审批的项目修改":L"协作结果",bright,2);
        auto& p=doc.package();
        auto bridgeId=physics::initial(p.scene).bridge.id;
        auto& before=p.scene.get(bridgeId);
        if(proposed){
            auto& after=proposed->scene.get(bridgeId);
            bool expired=review->stale();
            text(dc,{x,y+8,a,43},expired?L"预览已过期":L"整组确认  /  一步撤销",gold,1,DT_RIGHT);
            fill(dc,{x,y+56,a,84},panel,9);
            text(dc,{x+16,y+61,a-30,32},std::format(L"桥梁 #{}     {}    →    {}",bridgeId,wide(before.name),wide(after.name)),bright,1);
            text(dc,{x+16,y+94,a-30,35},std::format(L"材质 #{} → #{}     粗糙度 {:.2f} → {:.2f}     阈值 {:.0f} → {:.0f} N·s",before.asset,
                after.asset,p.asset(before.asset).surface.roughness,proposed->asset(after.asset).surface.roughness,
                before.body.strength,after.body.strength),mint,0);
            if(review->changes().threshold){
                text(dc,{x,y+151,a,32},L"Code / BridgePolicy.hpp    ·    项目内生成的声明",muted,1);
                fill(dc,{x,y+189,a,120},dark,8);
                int line=0;
                std::wistringstream cpp(wide(proposed->cpp()));std::wstring content;
                while(std::getline(cpp,content)){
                    text(dc,{x+16,y+195+line*26,a-32,26},content,line==2?mint:bright,4);++line;
                }
            }
            text(dc,{x,y+312,a,36},summary,muted,0);
            button({x,y+354,134,38},accept_plan,L"确认整组修改",true,!expired);
            button({x+146,y+354,96,38},deny_plan,L"拒绝整组");
        }else{
            auto prev=SelectObject(dc,fonts[1]);SetTextColor(dc,bright);
            RECT rect{x,y+57,rx-pad,h-89};
            DrawTextW(dc,summary.data(),int(summary.size()),&rect,DT_WORDBREAK|DT_NOPREFIX|DT_END_ELLIPSIS);
            SelectObject(dc,prev);
        }
        int q=rx+20,c=right-40;
        text(dc,{q,top+12,c,35},L"数据授权",bright,2);
        text(dc,{q,top+59,c,28},L"当前接收方",muted);
        text(dc,{q,top+88,c,32},router.configured(task)?wide(router.service(task).url):L"离线    ·    无接收方",mint,0);
        text(dc,{q,top+142,c,32},L"发送前检查",bright,1);
        const wchar_t* detail[]={L"项目路径与模型服务",L"来源目录与数据类型",L"跨模型转交的来源权限",L"越界时仅允许单次确认"};
        for(int i=0;i<4;++i) text(dc,{q,top+179+i*33,c,30},std::wstring(L"•   ")+detail[i],muted,0);
        fill(dc,{q,top+333,c,1},edge);
        text(dc,{q,top+346,c,39},L"当前项目",bright,2);
        text(dc,{q,top+398,c,29},L"光照预设",muted);
        static const wchar_t* looks[]={L"日间",L"逆光",L"雨后"};
        text(dc,{q,top+398,c,29},looks[p.light],mint,1,DT_RIGHT);
        text(dc,{q,top+439,c,29},L"断裂阈值",muted);
        text(dc,{q,top+439,c,29},std::format(L"{:.0f} N·s",before.body.strength),bright,4,DT_RIGHT);
        text(dc,{q,top+480,c,29},L"C++ 声明",muted);
        text(dc,{q,top+480,c,29},p.bridge_header?L"已启用":L"未启用",bright,1,DT_RIGHT);
        text(dc,{q,h-96,c,34},L"模型输出不能直接执行代码",gold,0);
        fill(dc,{0,h-29,w,29},dark);
        text(dc,{16,h-29,w-32,29},note,mint,0);
    }
