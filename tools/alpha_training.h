#pragma once
// Match-specific rollout training. Use the original clock and never substitute
// another engine for AlphaGomoku. Only the first White move is exploratory.
namespace alpha_training {
using namespace sangin_learning;
using namespace gomoku;
const fs::path source=".run/alpha/arena1.loss";
const string prefix="20261217145030.loss.";
constexpr int startPly=70;

void publish(const Game& game,int ply,int attempt,string phase,int winner=0){
    const fs::path target="match_webui/alpha-training.json";
    const auto tmp=target.string()+".tmp";
    ofstream out(tmp);
    out<<"{\"phase\":\""<<phase<<"\",\"attempt\":"<<attempt<<",\"ply\":"<<ply
       <<",\"blackMs\":"<<turnMs<<",\"whiteMs\":"<<turnMs<<",\"winner\":"<<winner
       <<",\"blackModel\":\"AlphaGomoku MK26\",\"moves\":[";
    for(size_t i=0;i<game.size();++i)
        out<<(i?",":"")<<'['<<game[i].r<<','<<game[i].c<<']';
    out<<"]}";
    out.close();
    if(!out)throw runtime_error("cannot write training state");
    fs::rename(tmp,target);
}

int train(const fs::path& runtime,const SanginConfig& config){
    Game original;
    int outcome;
    if(!Book::readReplay(source,original,outcome)||outcome!=1||original.size()!=95)return 2;
    book().observe(original,1);
    const auto rival=external_runtime_path(runtime,EngineVersion::AlphaGomoku2026);
    if(!fs::is_regular_file(rival)||!fs::is_regular_file(config.primary_program))return 2;
    int ply=startPly,attempt=1;
    vector<Move> tried;
    Move confirm{-1,-1};
    for(;;++attempt){
        const int root=ply-1;
        Game game(original.begin(),original.begin()+root);
        Board board{};
        if(!gomoku_public::rebuild_board(game,15,board))return 2;
        const auto file=folder/(prefix+to_string(attempt)+".txt");
        int winner=0;
        if(fs::exists(file)){
            Game prior;
            if(!Book::readReplay(file,prior,winner)||prior.size()<=game.size()||
               !equal(game.begin(),game.end(),prior.begin(),same))return 2;
            game=move(prior);
        }else{
            sangin_engine().reset();
            Board b{};
            if(!gomoku_public::rebuild_board(game,15,b))return 2;
            while(game.size()<225){
                publish(game,ply,attempt,"playing");
                int player=1+game.size()%2;
                Move m{-1,-1};
                string error;
                ExternalEngineRequest req;
                req.board_size=15;req.level=5;req.threads=config.threads;
                req.player=player;req.turn_time_ms=turnMs;req.moves=game;
                if(player==1){
                    req.version=EngineVersion::AlphaGomoku2026;
                    req.program=rival;
                    m=run_external_engine(req,error);
                }else if(int(game.size())==root){
                    m=confirm;
                    if(m.r<0){
                        vector<Move> allowed;
                        for(int r=0;r<15;r++)for(int c=0;c<15;c++){
                            Move v{r,c};
                            if(b[r][c]||same(v,original[root]))continue;
                            if(none_of(tried.begin(),tried.end(),[&](Move p){return same(v,p);}))
                                allowed.push_back(v);
                        }
                        req.version=EngineVersion::Rapfi2025;
                        req.program=config.primary_program;
                        RetainedEngine search;
                        auto answer=search.think(req,allowed);
                        m=answer.move;error=answer.error;
                    }
                    cerr<<"attempt="<<attempt<<" ply="<<ply<<" original="<<char('A'+original[root].c)<<15-original[root].r
                        <<" choice="<<char('A'+m.c)<<15-m.r<<" confirmation="<<(confirm.r>=0)<<endl;
                }else{
                    auto answer=sangin_engine().choose(b,15,game,2,runtime,config,error);
                    m=answer.move;
                    if(is_legal_move(b,15,2,m)&&!answer.local_proved_win&&
                       answer.source!=EnsembleSource::LocalTactics&&answer.source!=EnsembleSource::LocalEndgame)
                        m=book().correct(b,m);
                }
                if(!is_legal_move(b,15,player,m)){
                    cerr<<"invalid engine reply, player="<<player<<" "<<error<<endl;
                    publish(game,ply,attempt,"retrying");
                    return 1;
                }
                game.push_back(m);b[m.r][m.c]=player;
                if(check_win_at(b,15,m.r,m.c,player)){winner=player;break;}
            }
            if(!save(file,game,winner))return 1;
            book().observe(game,winner);
            cerr<<"attempt="<<attempt<<" winner="<<winner<<" length="<<game.size()<<endl;
        }
        Move choice=game[root];
        if(same(choice,original[root]))return 2;
        if(winner==2 && same(choice,confirm)){
            if(!book().promote(board,original[root],choice,ply))return 1;
            publish(game,ply,attempt,"won",winner);
            fs::rename(source,source.string()+".done");
            return 0;
        }
        if(winner==2){confirm=choice;continue;}
        tried.push_back(choice);
        confirm={-1,-1};
        if(tried.size()>=3){
            tried.clear();
            ply-=2;
            if(ply<4)ply=startPly;
        }
    }
}
}
