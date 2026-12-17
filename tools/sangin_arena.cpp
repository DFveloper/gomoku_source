#include "engine_sangin.h"
#include "sangin_learning.h"

using namespace sangin_learning;
using namespace gomoku;

constexpr int turnMs=2000;
#include "alpha_training.h"
struct Round {
    EngineVersion rival;
    int sangin;
    Game moves{{7,7},{6,6},{7,6}};
    int winner=0;
    string phase="pending";
};
void publish(const vector<Round>& rounds) {
    const fs::path file="match_webui/arena.json";
    const string temp=file.string()+".tmp";
    ofstream out(temp);
    out<<"[";
    for(const auto& g:rounds) {
        if(&g!=&rounds.front())out<<",";
        out<<"{\"rival\":"<<int(g.rival)<<",\"sangin\":"<<g.sangin<<",\"phase\":\""<<g.phase
           <<"\",\"winner\":"<<g.winner<<",\"ms\":"<<turnMs<<",\"moves\":[";
        for(size_t i=0;i<g.moves.size();++i) {
            auto m=g.moves[i];
            out<<(i?",":"")<<"["<<m.r<<","<<m.c<<"]";
        }
        out<<"]}";
    }
    out<<"]";
    out.close();
    if(!out)throw runtime_error("cannot write arena");
    fs::rename(temp,file);
}
int main(int argc,char** argv) {
    const fs::path runtime="third_party/runtime";
    for(auto& f:fs::directory_iterator(".run/rematches")) {
        auto ext=f.path().extension();
        if(ext==".txt"||ext==".loss"||ext==".done")book().importReplay(f.path());
    }
    vector<Round> rounds;
    for(int color:{2,1})
        for(auto opponent:{EngineVersion::AlphaGomoku2026,EngineVersion::XLNiren})
            rounds.push_back({opponent,color});
    SanginConfig config;
    config.turn_ms=turnMs;
    config.threads=4;
    config.primary_program=".run/rapfi-live/runtime/pbrain-rapfi";
    if(argc==2 && string(argv[1])=="--train-alpha")return alpha_training::train(runtime,config);
    if(argc!=1)return 2;
    int failures=0;
    for(auto& g:rounds) {
        sangin_engine().reset();
        g.phase="playing";
        Board b{};
        if(!gomoku_public::rebuild_board(g.moves,15,b))return 2;
        while(g.moves.size()<225) {
            publish(rounds);
            int player=1+g.moves.size()%2;
            Move m{-1,-1};
            string error;
            if(player==g.sangin) {
                auto answer=sangin_engine().choose(b,15,g.moves,player,runtime,config,error);
                m=answer.move;
                if(player==2 && is_legal_move(b,15,player,m) && !answer.local_proved_win &&
                   answer.source!=EnsembleSource::LocalTactics && answer.source!=EnsembleSource::LocalEndgame)
                    m=book().correct(b,m);
            } else {
                ExternalEngineRequest req;
                req.version=g.rival;
                req.program=external_runtime_path(runtime,g.rival);
                req.board_size=15;
                req.player=player;
                req.threads=config.threads;
                req.moves=g.moves;
                req.turn_time_ms=turnMs;
                req.level=5;
                m=run_external_engine(req,error);
            }
            cerr<<int(g.rival)<<" sangin="<<g.sangin<<" ply="<<g.moves.size()+1<<" "<<m.r<<","<<m.c<<" "<<error<<endl;
            if(!is_legal_move(b,15,player,m)) {
                g.phase="invalid";
                ++failures;
                break;
            }
            g.moves.push_back(m);
            b[m.r][m.c]=player;
            if(check_win_at(b,15,m.r,m.c,player)){g.winner=player;break;}
        }
        if(g.phase=="playing")g.phase="finished";
        publish(rounds);
    }
    return failures?1:0;
}
