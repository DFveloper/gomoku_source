#include <iostream>
#include "engine_strength.h"
using namespace gomoku;
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"[PASS] ":"[FAIL] ")<<name<<'\n';if(!ok)++failures;};
    const auto folder=std::filesystem::temp_directory_path()/("dual rapfi "+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(folder/"rapfi");
    auto fake=[&](const std::string& mode) {
        auto path=folder/("fake-retained-"+mode+
#ifdef _WIN32
            ".exe"
#else
            ""
#endif
        );
        std::filesystem::copy_file(argv[1],path);return path;
    };
    // A runtime symlink is unnecessary: an explicit primary selects the fixture
    // without changing how the proposal and arbiter share retained state.
    const auto primary=fake("dual-primary-council");
#ifdef _WIN32
    _putenv_s("GOMOKU_PRIMARY_PROGRAM",primary.string().c_str());
#else
    setenv("GOMOKU_PRIMARY_PROGRAM",primary.string().c_str(),1);
#endif
    int board[kMaxBoard][kMaxBoard]{};board[7][7]=1;
    AdaptiveSearchConfig config;config.base_ms=800;config.total_threads=4;
    config.proposal_program=fake("dual-proposer-alternate");
    config.deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    auto result=choose_adaptive_move(board,15,{{7,7}},2,3,folder,config);
    check(result.experts_answered==2&&result.council_complete&&result.council_promoted&&result.move.r==0&&result.move.c==1,
        "an independent AB proposal is selected only by a complete primary-engine common search");
    check(result.council_depth==8&&result.total_ms<1000,
        "proposal and arbitration respect one clock and reuse all four workers");
    adaptive_engine_sessions().reset();
    config.proposal_program=fake("dual-proposer-agree");
    config.deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    result=choose_adaptive_move(board,15,{{7,7}},2,3,folder,config);
    check(result.experts_answered==2&&!result.council_complete&&!result.council_promoted&&result.move.c==0,
        "agreement deepens the retained primary without a MultiPV comparison");
    adaptive_engine_sessions().reset();
    config.proposal_program=fake("dual-proposer-illegal");
    config.deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    result=choose_adaptive_move(board,15,{{7,7}},2,3,folder,config);
    check(result.experts_answered==1&&is_legal_move(board,15,2,result.move)&&!result.council_promoted,
        "an illegal development proposal cannot replace the primary");
    adaptive_engine_sessions().reset();
    config.proposal_program=fake("dual-proposer-stall");
    config.deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(900);
    result=choose_adaptive_move(board,15,{{7,7}},2,3,folder,config);
    check(result.experts_answered==1&&is_legal_move(board,15,2,result.move)&&result.total_ms<1000,
        "a stalled proposer is reaped within the move clock while the primary remains usable");
    adaptive_engine_sessions().reset();
    const std::atomic<bool> cancel{true};
    result=choose_adaptive_move(board,15,{{7,7}},2,3,folder,config,&cancel);
    check(result.move.r<0&&result.experts_launched==0,"cancellation precedes both engines");
    adaptive_engine_sessions().reset();
#ifdef _WIN32
    _putenv_s("GOMOKU_PRIMARY_PROGRAM","");
#else
    unsetenv("GOMOKU_PRIMARY_PROGRAM");
#endif
    std::filesystem::remove_all(folder);return failures?1:0;
}
