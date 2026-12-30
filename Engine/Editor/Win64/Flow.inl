// Included by Studio, which owns the canvas and undo history.
    bool graph_open=false;
    unsigned selected_node=3,link_from{};
    bool link_false=false;
    int drag_index=-1,grab_x{},grab_y{};
    logic::Node dragged;
    std::optional<logic::Execution> dry_run;
    static constexpr int node_card=2000,inlet=2100,yes_port=2200,no_port=2300,
        new_op=2400,flag=2500,erase_node=2510,run_graph=2511;
    static std::wstring title(logic::Op op){
        static const std::wstring labels[]={L"桥体断裂",L"读取冲量",L"读取强度",L"写入常量",
                                            L"数值判断",L"玩家在场",L"封闭道路",L"触发警报"};
        return labels[unsigned(op)];
    }
    static std::wstring detail(const logic::Node& n){
        using enum logic::Op;
        switch(n.op){
        case fracture:return L"事件入口";
        case impulse:return std::format(L"V{}  ←  接触冲量",n.slot);
        case limit:return std::format(L"V{}  ←  承载阈值",n.slot);
        case constant:return std::format(L"V{}  ←  {:.5g}",n.slot,n.value);
        case at_least:return std::format(L"V{}  ≥  {:.6g}",n.slot,n.value);
        case present:return L"仅限本地玩家";
        case close_road:return L"创建路障";
        case alarm:return L"一次性鸣笛";
        }
        return {};
    }
    Box field_area() const{return {left+2,top+48,w-left-right-4,h-top-200};}
    Box card(const logic::Node& n) const{
        auto area=field_area();
        int cw=std::clamp(area.w*23/100,133,206);
        return {area.x+std::min(area.w-cw-15,area.w*n.x/100),area.y+std::min(area.h-108,area.h*n.y/100),cw,92};
    }
    POINT port(const logic::Node& n,int type) const{
        auto b=card(n);bool reverse=n.y>=45;
        bool input=type==inlet;
        return {b.x+((input==reverse)?b.w:0),b.y+(type==no_port?73:input?42:logic::branch(n.op)?38:48)};
    }
    void draw_flow(HDC dc){
        auto editable=doc.mode()==Mode::edit;
        auto graph=doc.package().flow;
        if(drag_index>=0 && size_t(drag_index)<graph.nodes.size()) graph.nodes[drag_index]=dragged;
        if(std::ranges::find(graph.nodes,selected_node,&logic::Node::id)==graph.nodes.end()) selected_node=graph.nodes.front().id;
        auto current=graph.node(selected_node);
        auto& nodes=graph.nodes;
        const logic::Execution* result=doc.runtime()?&doc.runtime()->execution():dry_run?&*dry_run:nullptr;
        auto executed=[&](unsigned id){
            return result && std::ranges::find(result->trace,id)!=result->trace.end();
        };
        int rx=w-right;
        auto btn=[&](Box b,int action,std::wstring_view label,bool chosen=false,bool enabled=true){
            if(enabled) hits.push_back({b,action});
            fill(dc,b,chosen?mint:enabled && hover==action?rgb(0x41536b):edge,7);
            text(dc,b,label,chosen?dark:enabled?bright:muted,0,DT_CENTER);
        };
        if(numeric_open){draw_numeric(dc,btn);return;}
        fill(dc,{0,0,w,h},outer);
        fill(dc,{0,0,w,top-1},panel);
        fill(dc,{0,top,left,h-top-30},panel);
        fill(dc,{rx,top,right,h-top-30},panel);
        fill(dc,{left+1,top,rx-left-2,46},dark);
        text(dc,{17,0,194,top},L"MAJOTO    节点",bright,2);
        btn({left+14,14,94,36},flow_toggle,L"‹  返回场景");
        btn({left+116,14,64,36},save,L"保存",false,editable);
        btn({left+188,14,72,36},undo,L"撤销",false,doc.can_undo());
        btn({left+268,14,72,36},redo,L"重做",false,doc.can_redo());
        btn({left+355,14,110,36},run_graph,L"▶  预演事件",editable,editable);
        btn({left+473,14,94,36},play,editable?L"实际试玩":doc.mode()==Mode::play?L"暂停":L"继续",!editable);
        btn({left+575,14,63,36},stop,L"重置",false,!editable);
        btn({left+647,14,104,36},num_toggle,L"数值图    ›",false,editable);
        if(w>1340) text(dc,{rx,0,right-20,top},doc.dirty()?L"ValleyBridge  ·  未保存":L"ValleyBridge  /  Flow",gold,1,DT_RIGHT);
        text(dc,{18,top+3,190,40},L"添加节点",bright,2);
        int y=top+51;
        for(unsigned i=1;i<=unsigned(logic::Op::alarm);++i){
            auto type=logic::Op(i);
            if(i==1 || i==5 || i==7){
                text(dc,{18,y,180,26},i==1?L"数据":i==5?L"条件":L"命令",muted,0);y+=31;
            }
            Box b{14,y,left-28,36};
            btn(b,new_op+i,L"＋    "+title(type),false,editable);
            y+=43;
        }
        text(dc,{left+18,top,rx-left-32,45},link_from?L"点击目标节点的输入端口完成连线":L"山谷断桥    /    事件图      ·      拖动节点排布，右键输出端口断开连线",muted,0);
        auto area=field_area();
        for(int x=area.x+12;x<rx-4;x+=22) for(int k=area.y+10;k<area.y+area.h;k+=22) SetPixelV(dc,x,k,edge);
        for(auto& n:nodes){
            for(bool negative:{false,true}){
                auto target=negative?n.otherwise:n.next;
                if(!target) continue;
                auto from=port(n,negative?no_port:yes_port),to=port(graph.node(target),inlet);
                int a=n.y>=45?-1:1,b=graph.node(target).y>=45?-1:1;
                int offset=std::clamp(int(std::abs(to.x-from.x)*.54),48,115);
                POINT curve[4]={from,{from.x+a*offset,from.y},{to.x-b*offset,to.y},to};
                bool hot=executed(n.id)&&executed(target);
                HPEN pen=CreatePen(PS_SOLID,hot?3:2,hot?mint:negative?gold:blue);
                auto prev=SelectObject(dc,pen);
                PolyBezier(dc,curve,4);SelectObject(dc,prev);DeleteObject(pen);
            }
        }
        for(int i=0;i<int(nodes.size());++i){
            auto& n=nodes[i];auto b=card(n);
            COLORREF color=logic::branch(n.op)?gold:n.op==logic::Op::fracture?rgb(0xf58184):unsigned(n.op)>5?mint:blue;
            hits.push_back({b,node_card+i});
            fill(dc,b,n.id==selected_node?color:executed(n.id)?mint:edge,12);
            fill(dc,{b.x+2,b.y+2,b.w-4,b.h-4},panel,10);
            fill(dc,{b.x+13,b.y+17,7,7},color,4);
            text(dc,{b.x+25,b.y+4,b.w-57,35},title(n.op),color,1);
            text(dc,{b.x+b.w-39,b.y+4,27,35},std::to_wstring(n.id),muted,4,DT_RIGHT);
            fill(dc,{b.x+10,b.y+41,b.w-20,1},edge);
            text(dc,{b.x+14,b.y+49,b.w-30,30},detail(n),bright,0);
            for(int type:{inlet,yes_port,no_port}){
                if((type==inlet && n.op==logic::Op::fracture) || (type==no_port && !logic::branch(n.op))) continue;
                auto p=port(n,type);
                if(editable) hits.insert(hits.begin(),{{p.x-10,p.y-10,21,21},type+i});
                fill(dc,{p.x-7,p.y-7,15,15},type==no_port?gold:type==inlet?blue:mint,15);
                if(type==inlet) fill(dc,{p.x-3,p.y-3,7,7},outer,7);
            }
        }
        auto r=rx+18;
        text(dc,{r,top+4,240,40},L"节点属性",bright,2);
        text(dc,{r,top+54,240,32},std::format(L"#{}   {}",current.id,title(current.op)),mint,2);
        text(dc,{r,top+87,240,25},wide(logic::label(current.op)),muted,4);
        y=top+133;
        auto number=[&](std::wstring name,int index,double val){
            Box b{rx+157,y,124,32};
            text(dc,{r,y,131,32},name,muted,0);fill(dc,b,outer,7);
            text(dc,{b.x+7,y,b.w-16,32},std::format(L"{:.6g}",val),bright,4,DT_RIGHT);
            fields.push_back({b,name,val,index});
            if(editable) hits.push_back({b,property+index});
            y+=46;
        };
        if(unsigned(current.op)>=1 && unsigned(current.op)<=4) number(L"变量编号   0 – 3",30,current.slot);
        if(current.op==logic::Op::at_least || current.op==logic::Op::constant) number(L"数值",31,current.value);
        if(current.op!=logic::Op::fracture) btn({r,y,right-38,34},erase_node,L"删除所选节点",false,editable);
        y=top+297;
        fill(dc,{r,y-9,right-38,1},edge);
        text(dc,{r,y,right-38,38},L"断裂事件策略",bright,2);
        auto& policy=graph.policy;
        const bool toggles[]={policy.remote,policy.offline,policy.persistent,policy.require_player};
        const wchar_t* labels[]={L"远处演化",L"离线演化",L"持久化结果",L"要求玩家在场"};
        for(int i=0;i<4;++i){
            y+=42;text(dc,{r,y,158,30},labels[i],bright,1);
            btn({w-82,y,62,30},flag+i,toggles[i]?L"开":L"关",toggles[i],editable);
        }
        int by=h-149;fill(dc,{left+1,by,rx-left-2,118},panel);
        text(dc,{left+17,by+6,rx-left-28,30},doc.runtime()?L"试玩追踪":L"事件预演    ·    本地撞击 14,355 N·s",bright,1);
        if(result){
            std::wstring path=L"";
            for(auto id:result->trace) path+=(path.empty()?L"":L"  →  ")+std::to_wstring(id);
            text(dc,{left+17,by+40,rx-left-28,26},path,mint,1);
            text(dc,{left+17,by+73,rx-left-28,28},std::format(L"V0  {:.2f}      V1  {:.2f}      V2  {:.2f}      V3  {:.2f}       /      封路 {}    警报 {}",
                result->variables[0],result->variables[1],result->variables[2],result->variables[3],int(result->close),int(result->alarm)),muted,0);
        }else text(dc,{left+17,by+42,rx-left-28,32},L"绿色端口为执行或真分支，橙色为假分支，蓝色为输入。",muted,0);
        text(dc,{16,h-29,w-30,29},note,mint,0);
    }
    void graph_action(int action){
        auto graph=doc.package().flow;
        auto index=action%100;
        if(action==run_graph){
            auto id=physics::initial(doc.package().scene).bridge.id;
            dry_run=logic::Program(graph).run({14355.,doc.package().scene.get(id).body.strength,true});
            note=L"事件预演完成    ·    未修改世界";
            return;
        }
        if(action>=node_card && action<inlet){
            selected_node=graph.nodes.at(index).id;return;
        }
        if(doc.mode()!=Mode::edit) return;
        if(action==erase_node){
            graph.erase(selected_node);selected_node=graph.nodes.front().id;
        }else if(action>=flag && action<flag+4){
            auto& p=graph.policy;
            bool* toggles[]={&p.remote,&p.offline,&p.persistent,&p.require_player};
            *toggles[index]=!*toggles[index];
        }else if(action>=new_op && action<=new_op+7){
            unsigned id=1;
            for(auto& n:graph.nodes) id=std::max(id,n.id+1);
            graph.nodes.push_back({id,logic::Op(index),0,0,0,0,7+int(id%3)*29,34+int(id%4)*3});
            selected_node=id;
        }else if(action>=yes_port && action<new_op){
            link_from=graph.nodes.at(index).id;link_false=action>=no_port;
            selected_node=link_from;
            return;
        }else if(action>=inlet && action<yes_port){
            auto target=graph.nodes.at(index).id;
            if(!link_from){selected_node=target;return;}
            auto origin=link_from;link_from=0;
            graph.connect(origin,link_false,target);
        }else return;
        doc.change_flow(std::move(graph));link_from=0;dry_run.reset();note=L"已更新节点图";
    }
    void disconnect(int action){
        if(doc.mode()!=Mode::edit || action<yes_port || action>=new_op) return;
        auto g=doc.package().flow;
        g.connect(g.nodes.at(action%100).id,action>=no_port,0);
        doc.change_flow(std::move(g));link_from=0;dry_run.reset();redraw();
    }
    void move_node(int x,int y){
        auto a=field_area();auto b=card(dragged);
        dragged.x=std::clamp((x-grab_x-a.x)*100/a.w,1,std::max(1,(a.w-b.w-14)*100/a.w));
        dragged.y=std::clamp((y-grab_y-a.y)*100/a.h,1,std::max(1,(a.h-b.h-14)*100/a.h));
        redraw();
    }
    void drop_node(){
        if(drag_index<0) return;
        drag_index=-1;ReleaseCapture();
        auto g=doc.package().flow;g.node(dragged.id)=dragged;
        doc.change_flow(std::move(g));redraw();
    }
