#include <iostream>
#include "engine_sangin.h"
#include "sangin_learning.h"
#include "sangin_trace.h"
using namespace gomoku;
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"[PASS] ":"[FAIL] ")<<name<<'\n';if(!ok)++failures;};
    const auto folder=std::filesystem::temp_directory_path()/("sangin suite "+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(folder);
    {
        using namespace sangin_learning;
        ExternalEngineRequest match;
        configureRematch(match,1,18,"live","mix9");
        check(match.program=="mix9" && match.player==1 && match.rapfi_strength==50 &&
              match.turn_time_ms==2000 && match.threads==1,"only training Black uses Rapfi 5 Mix9 at strength 50");
        configureRematch(match,1,18,"live","");
        check(match.program=="live" && match.player==1 && match.rapfi_strength==50 &&
              match.turn_time_ms==2000 && match.threads==1,"training Black keeps the handicap when the upgrade is missing");
        configureRematch(match,2,18,"live","mix9");
        check(match.program=="live" && match.player==2 && match.rapfi_strength==100 &&
              match.turn_time_ms==4000 && match.threads==18,"training White keeps full strength");
        Book history;
        Game shortLoss{{7,7},{6,6},{7,8},{1,1},{7,9},{2,1},{7,10},{3,1},{7,11}};
        Game longLoss{{7,7},{5,7},{7,8},{1,1},{7,9},{2,1},{7,10},{3,1},{9,9},{4,1},{7,11}};
        auto replay=folder/"long.txt";
        history.observe(shortLoss,1);
        check(save(replay,longLoss,1) && history.importReplay(replay),"load a longer loss from a saved replay");
        check(save(replay,longLoss,2) && !history.importReplay(replay),"reject incorrect replay winner");
        Board opening{};
        opening[7][7]=1;
        check(same(history.correct(opening,{8,8}),{5,7}),"symmetric opening prefers longer loss");
        check(same(history.correct(opening,{7,6}),{7,6}),"keep untried engine move");
        Book::Record inconsistent,steady;
        inconsistent.add(55,1);
        for(int i=0;i<4;i++)inconsistent.add(25,1);
        steady.add(39,1);
        check(steady.score()>inconsistent.score(),"consistent length beats an isolated long game");
        steady.add(23,1);
        check(steady.score()<inconsistent.score(),"longest breaks a tie in average length");
        AnalyzedMove answer;
        answer.move={6,6};
        answer.completed_candidates={{{5,7},20,5,true},{{6,6},10,5,true},
                                     {{7,6},5,5,true},{{5,5},3,5,true}};
        bool trial=false;
        Move none{-1,-1};
        check(same(history.trainingMove(opening,answer,false,none,none,trial),{5,7}) && !trial,
            "normal self-play uses the same learned correction as live play");
        check(same(history.trainingMove(opening,answer,true,none,none,trial),{7,6}) && trial,
            "exploration tries an unseen move before another loss");
        check(same(history.trainingMove(opening,answer,true,{6,7},none,trial),{5,5}) && trial,
            "a retry excludes the previous move and symmetric equivalents");
        answer.mate=true; answer.score=29990;
        check(same(history.trainingMove(opening,answer,true,none,none,trial),answer.move) && !trial,
            "a forced win preempts exploration");
        answer.mate=false;
        Board threat{};
        for(int i=0;i<4;i++)threat[0][i]=1;
        check(same(history.trainingMove(threat,answer,true,none,{6,6},trial),{0,4}) && !trial,
            "a required block preempts the hint");
        for(int i=0;i<4;i++)threat[1][i]=2;
        check(same(history.trainingMove(threat,answer,true,none,none,trial),{1,4}) && !trial,
            "take an immediate win before blocking");
        history.observe(longLoss,1);
        history.observe(shortLoss,0);
        check(same(history.correct(opening,{5,7}),{6,6}),"draw outranks repeated longer losses");
        check(same(history.trainingMove(opening,answer,true,none,none,trial),{6,6}) && !trial,
            "preserve a draw on exploration retries");
        history.observe(longLoss,2);
        check(same(history.correct(opening,{6,6}),{5,7}),"white win outranks draw");
        Book rotated;
        Game other=shortLoss;
        other[3]={0,1};
        rotated.observe(shortLoss,1);
        rotated.observe(other,2);
        Board mirror{};
        mirror[7][7]=mirror[7][6]=1;
        mirror[6][8]=2;
        check(same(rotated.correct(mirror,{1,13}),{0,13}),"reflect the learned reply back to the live board");
    }
    {
        SanginTrace trace;
        trace.accept("INFO PV 0");
        trace.accept("INFO WINRATE 0.169384");
        trace.accept("INFO BESTLINE 7,5 7,9");
        check(trace.winRate<0,"incomplete evaluations are not broadcast");
        trace.accept("INFO PV DONE");
        check(std::abs(trace.blackPercent(2)-83.0616)<1e-5 &&
              std::abs(trace.blackPercent(1)-16.9384)<1e-5 && trace.evaluatedSquare==82,
              "black and white perspectives use complementary Rapfi rates");
        trace.accept("INFO PV 1");
        trace.accept("INFO WINRATE 0.001");
        trace.accept("INFO PV DONE");
        check(trace.winRate==0.169384,"secondary analysis cannot overwrite PV 0");
        for(int value:{0,1}){
            trace.accept("INFO PV 0");
            trace.accept("INFO WINRATE "+std::to_string(value));
            trace.accept("INFO PV DONE");
            check(trace.blackPercent(2)==100*(1-value),"preserve forced outcomes");
        }
        trace.accept("MESSAGE REALTIME POLICY 0:0.05 1:0.03 2:0.92");
        check(trace.policy.size()==1 && trace.policy.front().first==2,
              "a concentrated policy only needs one label");
        trace.accept("MESSAGE REALTIME POLICY 0:0.1 1:0.1 2:0.1 3:0.1 4:0.1 5:0.1 6:0.1 7:0.1 8:0.1 9:0.1");
        check(trace.policy.size()==9 && trace.policy[0].second==0.1,
              "top-p has no label cap and keeps original probabilities");
        trace.accept("MESSAGE REALTIME POS 2,4");
        trace.accept("MESSAGE REALTIME DONE 2,4");
        trace.accept("MESSAGE REALTIME BEST 5,1");
        check(trace.current==-1 && trace.best==20 && trace.visits.front()==62,
              "root events use column,row order");
        trace.accept("MESSAGE REALTIME REFRESH");
        trace.accept("MESSAGE REALTIME POS 15,3");
        check(trace.best==-1 && trace.count==2 && trace.visits.back()==-1,
              "reset markers on refresh and ignore invalid coordinates");
    }
    auto program=[&](const std::string& name){
        const auto path=folder/("fake-retained-"+name+
#ifdef _WIN32
            ".exe"
#else
            ""
#endif
        );
        std::filesystem::copy_file(argv[1],path);return path;
    };
    int board[kMaxBoard][kMaxBoard]{};board[7][7]=1;
    SanginConfig config;config.turn_ms=500;config.threads=4;config.primary_program=program("threads4");
    std::string error;
    SanginEngine cpu;
    auto result=cpu.choose(board,15,{{7,7}},2,{},config,error);
    check(error.empty()&&result.move.r==0&&result.experts_answered==1&&result.local_depth==1,
        "default Sangin uses all four Rapfi workers without a depth cap");
    board[0][0]=2;board[0][1]=1;
    result=cpu.choose(board,15,{{7,7},{0,0},{0,1}},2,{},config,error);
    check(result.local_depth==2&&result.source==EnsembleSource::ExpertDelegated,"a second turn retains the same search process");
    cpu.reset();board[0][0]=0;board[0][1]=0;
    result=cpu.choose(board,15,{{7,7}},2,{},config,error);
    check(result.local_depth==1,"new-game reset releases prior search state");
    SanginEngine stalled;config.primary_program=program("stall");config.turn_ms=200;
    result=stalled.choose(board,15,{{7,7}},2,{},config,error);
    check(is_legal_move(board,15,2,result.move)&&result.total_ms<400&&!error.empty(),
        "a hung primary and fallback share the move clock");
    for(int c=3;c<7;++c)board[5][c]=2;
    result=stalled.choose(board,15,{{7,7}},2,{},config,error);
    check(result.source==EnsembleSource::LocalTactics&&result.experts_launched==0&&result.move.r==5,
        "an immediate win precedes external searches");
    for(int c=3;c<7;++c)board[5][c]=0;
    const std::atomic<bool> cancel{true};
    result=cpu.choose(board,15,{{7,7}},2,{},config,error,&cancel);
    check(result.move.r<0,"a cancelled game cannot return a cached move");
    const auto model=folder/"model with spaces.bin";std::ofstream(model)<<"fixture";
    const auto cfg=folder/"gpu config.cfg";
    std::ofstream(cfg)<<"basicRule = RENJU\nVCNRule = NOVC\nmaxMoves = 0\nfirstPassWin = false\nnumSearchThreads = 1\nponderingEnabled = false\n";
    config.gpu_model=model;config.gpu_config=cfg;config.gpu_program=program("generic-args");
    config.primary_program=program("phase");config.turn_ms=500;
    SanginEngine mixed;
    const auto warmed=mixed.warm_gpu(config,error,1000);
    check(warmed.move.r>=0&&error.empty(),"GPU resources can be initialized before the first game clock");
    result=mixed.choose(board,15,{{7,7}},2,{},config,error);
    check(error.empty()&&result.experts_answered==2&&result.local_depth==2,
        "GPU launch preserves arguments with spaces, uses generic protocol, then restores four CPU workers");
    config.primary_program=program("council");config.gpu_program=program("generic-alternate");
    SanginEngine council;
    result=council.choose(board,15,{{7,7}},2,{},config,error);
    check(result.council_complete&&result.council_promoted&&result.move.r==0&&result.move.c==1,
        "a GPU proposal is promoted only through a complete common Rapfi comparison");
    config.primary_program=program("phase-cooldown");config.gpu_program=program("generic-exit");
    SanginEngine unavailable;
    result=unavailable.choose(board,15,{{7,7}},2,{},config,error);
    auto next=unavailable.choose(board,15,{{7,7}},2,{},config,error);
    check(result.experts_answered==1&&next.experts_launched==1&&next.experts_answered==1,
        "a failed GPU is not retried every turn and the primary gets all workers");
    std::ofstream(cfg)<<"rules = freestyle\nnumSearchThreads = 1\nponderingEnabled = false\n";
    check(!sangin_gpu_config_valid(config,error),"a GPU using the wrong game rules is rejected");
    cpu.reset();mixed.reset();council.reset();unavailable.reset();stalled.reset();
    std::filesystem::remove_all(folder);
    return failures?1:0;
}
