    bool numeric_open=false;
    int speed=2,saved_speed=2;
    bool saved_fault=false;
    unsigned feed_channel=0;
    bool decay=false,degenerate=false;
    std::optional<num::State> memo;
    static num::Graph build_numeric(bool damped,unsigned source=0){
        using namespace num;
        Node position{"position",Op::ode,metre,{0}};
        position.rate=[damped](double,double y,double v){return v-(damped?.5*y:0.);};
        Node eq{"xy",Op::linear,metre,{3,3,3,4,5,6}};
        eq.rows=eq.inner=2;eq.cols=1;
        Node secondValue{"y",Op::component,metre,{7}};secondValue.component=1;
        const num::Port input=source==0?1:source==1?2:7;
        return {1ull+2ull*source+unsigned(damped),1./120.,{
            {"drive",Op::input,{1,0,-1}},position,{"integral",Op::integral,metre,{0}},
            {"meter",Op::input,scalar},{"b",Op::input,scalar},{"rhs",Op::input,metre},
            {"delta",Op::input,metre},eq,secondValue,
            {"lookup",Op::curve,scalar,{input},{{0.,0.},{3.,.75},{6.,1.}}},
            {"mean",Op::mean,metre,{input}}
        }};
    }
    num::Graph numeric=build_numeric(false);
    void numeric_action(int action){
        if(action==num_toggle){
            numeric_open=!numeric_open;link_from=0;
            note=numeric_open?L"预演在独立状态中运行，单步为 1 / 120 秒":L"返回事件图";
            return;
        }
        if(action==num_slow)speed=std::max(-10,speed-1);
        if(action==num_fast)speed=std::min(10,speed+1);
        if(action==num_fault)degenerate=!degenerate;
        if(action==num_model||action==num_reset||action==num_source){
            if(action==num_source)feed_channel=(feed_channel+1)%3;
            if(action==num_model)decay=!decay;
            numeric=build_numeric(decay,feed_channel);memo.reset();
            note=L"模型已重置，已清除快照";return;
        }
        if(action==num_store){memo=numeric.state();saved_speed=speed;saved_fault=degenerate;note=L"已保存当前节点状态";return;}
        if(action==num_recall&&memo){
            auto issue=numeric.restore(*memo);
            if(!issue){speed=saved_speed;degenerate=saved_fault;}
            note=issue?wide(issue.reason):L"节点状态已恢复";return;
        }
        if(action!=num_step&&action!=num_run)return;
        std::array<num::Value,5> inputs{{{double(speed),{1,0,-1}},{1,num::scalar},
            {degenerate?1.:-1.,num::scalar},{5,num::metre},{1,num::metre}}};
        for(int i=0;i<(action==num_step?1:360);++i){
            if(auto issue=numeric.commit(numeric.state().tick+1,inputs)){
                note=wide(issue.node+" / "+issue.port+" / "+issue.reason)+L"    ·    已保留上一步";return;
            }
        }
        note=L"提交成功，每个模拟步只求解一次";
    }
    template<class Button>
    void draw_numeric(HDC dc,const Button& btn){
        fill(dc,{0,0,w,h},outer);fill(dc,{0,0,w,top},panel);
        text(dc,{24,0,184,top},L"MAJOTO    数值图",bright,2);
        btn({223,14,105,36},num_toggle,L"‹  事件图");
        btn({344,14,74,36},num_step,L"单步");
        btn({427,14,110,36},num_run,L"推进 3 秒",true);
        btn({546,14,77,36},num_reset,L"重置");
        btn({639,14,106,36},num_store,L"保存快照");
        btn({754,14,106,36},num_recall,L"恢复快照",false,memo.has_value());
        const auto tick=numeric.state().tick;
        text(dc,{24,top+10,w-52,56},std::format(L"连续模拟    /    第 {} 步        {:.4f} s        CPU  ·  FP64",tick,double(tick)/120.),mint,2);
        const int gap=42,col=(w-144)/3,x1=30+col+gap,x2=x1+col+gap;
        auto card=[&](int x,int y,std::wstring_view title,std::wstring_view body,std::wstring_view extra){
            fill(dc,{x,y,col,176},panel,10);fill(dc,{x,y+14,4,34},blue);
            text(dc,{x+18,y+11,col-36,35},title,blue,1);
            text(dc,{x+18,y+52,col-36,36},body,bright,2);
            text(dc,{x+18,y+93,col-36,30},extra,muted,0);
        };
        auto link=[&](int x,int y){text(dc,{x-gap,y+60,gap,42},L"→",mint,2,DT_CENTER);};
        const int a=152,b=392;
        card(30,a,L"01   输入端口   /   速度",std::format(L"v = {} m/s",speed),L"改变后从下一步起生效");
        btn({48,a+128,82,32},num_slow,L"− 1 m/s");btn({140,a+128,82,32},num_fast,L"+ 1 m/s");
        link(x1,a);
        card(x1,a,L"02   常微分方程   /   RK4",std::format(L"s = {:.6f} m",numeric.read(1).x),
             std::format(L"单步估计误差  {:.3g} m",numeric.read(1).error));
        btn({x1+18,a+128,col-36,32},num_model,decay?L"ds/dt = v − 0.5 s    ·    切换":L"ds/dt = v    ·    切换");
        if(!feed_channel)link(x2,a);
        card(x2,a,L"03   共享输出   /   两个读者",std::format(L"均值  {:.6f} m",numeric.read(10).x),
             std::format(L"分段线性曲线  {:.5f}",numeric.read(9).x));
        btn({x2+18,a+128,col-36,32},num_source,feed_channel==0?L"输入  ·  ODE 位移    ›":feed_channel==1?L"输入  ·  速度积分    ›":L"输入  ·  方程解 x    ›");
        text(dc,{30,b-51,w-62,40},L"同一步内的方程组    /    失败时整步撤回",mint,1);
        card(30,b,L"04   矩阵与右端项",degenerate?L"x + y = 5     x + y = 1":L"x + y = 5     x − y = 1",L"右端项单位为米");
        btn({48,b+128,col-36,32},num_fault,degenerate?L"恢复独立方程":L"注入奇异矩阵",degenerate);
        link(x1,b);
        card(x1,b,L"05   线性求解器   /   xy",tick?std::format(L"x = {:.4f} m",numeric.read(7).x):L"等待提交",
            std::format(L"已提交残差  {:.3g} m",numeric.read(7).error));
        link(x2,b);
        card(x2,b,L"06   分量端口   /   y",tick?std::format(L"y = {:.4f} m",numeric.read(8).x):L"等待提交",
            L"读取同一份解向量");
        if(h>=740){
            text(dc,{30,586,w-66,38},L"数据端口    /    m    ·    点击共享输出下方的输入按钮，切换两个读者的来源",mint,1);
            const auto value=tick?numeric.read(feed_channel==0?1:feed_channel==1?2:7).x:0.;
            text(dc,{30,626,w-66,37},std::format(L"位移  {:.4f}      速度积分  {:.4f}      方程解 x  {:.4f}        →        当前输入  {:.4f} m",
                numeric.read(1).x,numeric.read(2).x,numeric.read(7).x,value),bright,1);
        }
        fill(dc,{0,h-55,w,55},dark);text(dc,{30,h-55,w-60,55},note,mint,1);
    }
