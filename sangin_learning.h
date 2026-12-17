#pragma once
#include <fstream>
#include <iostream>
#include "engine_session.h"
#include "public_mode_common.h"
#include "shared_inference.h"
#include "sangin_trace.h"
#include <filesystem>
#include <condition_variable>
#include <deque>
#include <unordered_map>

namespace sangin_learning {
using namespace std;
using gomoku::Move;
using Board = int[gomoku::kMaxBoard][gomoku::kMaxBoard];

inline int transform(int r,int c,int t) {
    if(t&4) swap(r,c);
    return (t&1?14-r:r)*15+(t&2?14-c:c);
}

// Include the proposed mistake in the key so a different engine choice survives.
inline pair<string,int> key(const Board& b,Move m) {
    string best;
    int orientation=0;
    for(int t=0;t<8;t++) {
        string s(225,'0');
        for(int r=0;r<15;r++) for(int c=0;c<15;c++)
            s[transform(r,c,t)]='0'+b[r][c];
        s[transform(m.r,m.c,t)]='x';
        if(best.empty()||s<best) {best=s; orientation=t;}
    }
    return {best,orientation};
}

using Game=vector<Move>;

// Canonicalise the position independently of the move. On a symmetric
// board all orientations attaining the minimum represent the same position.
struct Position {
    string cells;
    vector<int> orientations;
    explicit Position(const Board& b) {
        for(int t=0;t<8;t++) {
            string s(225,'0');
            for(int r=0;r<15;r++) for(int c=0;c<15;c++)
                s[transform(r,c,t)]='0'+b[r][c];
            if(cells.empty() || s<cells) {cells=s;orientations.clear();}
            if(s==cells) orientations.push_back(t);
        }
    }
    int index(Move m) const {
        int best=225;
        for(int t:orientations) best=min(best,transform(m.r,m.c,t));
        return best;
    }
};

struct Book {
    mutex lock;
    unordered_map<string,int> rules;
    const string path="sangin-verified.tsv";
    // The AlphaGomoku worker appends verified corrections in a separate process.
    uintmax_t loadedBytes=0;
    Book() { refreshRules(); }
    void refreshRules() {
        error_code ec;
        auto size=filesystem::file_size(path,ec);
        if(ec || size==loadedBytes)return;
        ifstream in(path);
        if(!in)return;
        unordered_map<string,int> fresh;
        string s; int target,ply; double gain;
        while(in>>s>>target>>ply>>gain)
            if(s.size()==225 && target>=0 && target<225) fresh[s]=target;
        if(in.eof() && !in.bad()){
            rules.swap(fresh);
            loadedBytes=size;
        }
    }
    struct Record {
        long long total=0, games=0;
        int longest=0, outcome=0;
        void add(int length,int winner) {
            ++games;
            total+=length;
            longest=max(longest,length);
            outcome=max(outcome,winner==2?2:winner==0?1:0);
        }
        // Win > draw > loss. Repeated short losses reduce the mean even
        // after a lucky long game. All moves here share the same prefix length.
        double score() const {
            if(outcome)return 225.0+outcome;
            return games ? 0.7*total/games+0.3*longest : 0;
        }
    };
    unordered_map<string,unordered_map<int,Record>> records;
    void observe(const Game& game,int winner) {
        Board b{};
        for(size_t i=0;i<game.size();i++) {
            Move m=game[i];
            if(i%2) {
                Position pos(b);
                lock_guard<mutex> guard(lock);
                records[pos.cells][pos.index(m)].add(int(game.size()),winner);
            }
            b[m.r][m.c]=1+i%2;
        }
    }
    static bool readReplay(const filesystem::path& path,Game& game,int& winner) {
        game.clear();
        ifstream in(path);
        string tag,mode;
        int size;
        if(!(in>>tag>>size>>winner>>mode) || tag!="GOMOKU_REPLAY_V1" ||
           size!=15 || mode!="BROWSER_ONLY" || winner<0 || winner>2)return false;
        Move m;
        while(in>>ws && !in.eof()) {
            if(!(in>>m.r>>m.c) || game.size()>=225)return false;
            game.push_back(m);
        }
        Board b{};
        if(game.empty() || !gomoku_public::rebuild_board(game,15,b))return false;
        int last=game.size()%2?1:2;
        bool won=gomoku::check_win_at(b,15,game.back().r,game.back().c,last);
        if(won ? winner!=last : (winner!=0 || game.size()!=225))return false;
        return true;
    }
    bool importReplay(const filesystem::path& path) {
        Game game;
        int winner;
        if(!readReplay(path,game,winner))return false;
        observe(game,winner);
        return true;
    }
    // Exploration is only enabled at the branch point of a training retry.
    Move correct(Board& b,Move proposed,const vector<gomoku::SearchLine>* candidates=nullptr,
                 Move previous={-1,-1},bool* explored=nullptr) {
        if(explored)*explored=false;
        if(!gomoku::is_legal_move(b,15,2,proposed)) return proposed;
        auto [s,t]=key(b,proposed);
        lock_guard<mutex> guard(lock);
        refreshRules();
        auto it=rules.find(s);
        if(it!=rules.end()) for(int r=0;r<15;r++) for(int c=0;c<15;c++)
            if(transform(r,c,t)==it->second && !b[r][c]) return {r,c};
        Position pos(b);
        auto found=records.find(pos.cells);
        if(found==records.end())return proposed;
        const auto& moves=found->second;
        auto current=moves.find(pos.index(proposed));
        auto best=current;
        for(auto candidate=moves.begin();candidate!=moves.end();++candidate) {
            if(best==moves.end() || candidate->second.score()>best->second.score() ||
               (candidate->second.score()==best->second.score() && best!=current && candidate->first<best->first))
                best=candidate;
        }
        if(candidates && !best->second.outcome) {
            // Compare completed MultiPV lines only. Try unseen moves first,
            // then the least sampled alternative, breaking ties by engine score.
            const int avoid=previous.r<0?-1:pos.index(previous);
            const gomoku::SearchLine* choice=nullptr;
            long long fewest=0;
            for(const auto& line:*candidates) {
                if(!line.has_score || line.score<=-29500 ||
                   !gomoku::is_legal_move(b,15,2,line.move))continue;
                const int index=pos.index(line.move);
                if(index==avoid || index==best->first)continue;
                auto known=moves.find(index);
                long long count=known==moves.end()?0:known->second.games;
                if(!choice || count<fewest || (count==fewest && line.score>choice->score)) {
                    choice=&line;
                    fewest=count;
                }
            }
            if(choice) {
                if(explored)*explored=true;
                return choice->move;
            }
        }
        // Keep a fresh engine proposal unless a non-loss is already known.
        if(current==moves.end() && !best->second.outcome)return proposed;
        if(best==current)return proposed;
        for(int r=0;r<15;r++) for(int c=0;c<15;c++)
            if(transform(r,c,pos.orientations.front())==best->first && !b[r][c])
                return {r,c};
        return proposed;
    }
    Move trainingMove(Board& b,const gomoku::AnalyzedMove& answer,bool explore,
                      Move previous,Move hint,bool& explored) {
        explored=false;
        Move win=gomoku::find_immediate_win(b,15,2);
        if(win.r>=0)return win;
        if(answer.mate && answer.score>0)return answer.move;
        Move block=gomoku::find_immediate_win(b,15,1);
        if(block.r>=0)return block;
        if(gomoku::is_legal_move(b,15,2,hint))return hint;
        return correct(b,answer.move,explore?&answer.completed_candidates:nullptr,previous,&explored);
    }
    int critical(const vector<Move>& moves) {
        Board b{};
        double gain=0;
        int ply=int(moves.size())-1;
        for(size_t i=0;i<moves.size();i++) {
            Move m=moves[i];
            if(i%2) {
                auto evaluate=[&](Move a) {
                    b[a.r][a.c]=2;
                    double score=gomoku::black_win_chance(b,15,1);
                    b[a.r][a.c]=0;
                    return score;
                };
                double actual=evaluate(m);
                for(auto candidate:gomoku::ranked_candidates(b,15,2,10,nullptr)) {
                    Move a=candidate.second;
                    if(!gomoku::is_legal_move(b,15,2,a)) continue;
                    double delta=actual-evaluate(a);
                    if(delta>gain) {
                        gain=delta; ply=int(i)+1;
                    }
                }
            }
            b[m.r][m.c]=1+i%2;
        }
        cerr<<"[Sangin] loss review ply="<<ply<<" estimated gain="<<gain<<"pp\n";
        return ply;
    }
    bool promote(const Board& b,Move mistake,Move alternative,int ply) {
        auto [pattern,t]=key(b,mistake);
        int target=transform(alternative.r,alternative.c,t);
        lock_guard<mutex> guard(lock);
        ofstream out(path,ios::app);
        if(!(out<<pattern<<'\t'<<target<<'\t'<<ply<<"\t1"<<endl)) return false;
        rules[pattern]=target;
        return true;
    }
};
inline Book& book() { static Book b; return b; }

namespace fs=std::filesystem;
inline bool same(Move a,Move b){return a.r==b.r&&a.c==b.c;}
inline const fs::path folder=".run/rematches";

inline bool save(const fs::path& file,const Game& moves,int winner){
    auto temp=file.string()+".tmp";
    ofstream out(temp);
    out<<"GOMOKU_REPLAY_V1 15 "<<winner<<" BROWSER_ONLY\n";
    for(auto m:moves)out<<m.r<<' '<<m.c<<'\n';
    out.close();
    if(!out)return false;
    fs::rename(temp,file);
    return true;
}

struct Job {
    fs::path file;
    Game original,game;
    int ply=0,attempt=0,tries=0;
    bool forced=false;
    Move previous{-1,-1};
    bool load(){
        ifstream in(file);
        string line;getline(in,line);
        Move m;
        while(in>>m.r>>m.c)original.push_back(m);
        Board b{};
        if(original.size()<9 || original.size()%2!=1 ||
           !gomoku_public::rebuild_board(original,15,b) ||
           !gomoku::check_win_at(b,15,original.back().r,original.back().c,1))return false;
        ifstream progress(file.string()+".progress");
        if(!(progress>>ply>>attempt>>tries) || ply<2 || ply>=int(original.size()) || ply%2)
            ply=book().critical(original);
        return true;
    }
    void checkpoint(){
        ofstream out(file.string()+".progress");
        out<<ply<<' '<<attempt<<' '<<tries<<endl;
    }
};

// Training games only. Keep the white search and live play at their usual settings.
inline constexpr int rematchTurnMs(int side) {
    return side==1 ? 2000 : 4000;
}

inline constexpr int trainingBlackStrength=50;
inline void configureRematch(gomoku::ExternalEngineRequest& req,int side,int threads,
                              const fs::path& program,const fs::path& handicapBlack) {
    const bool handicap=side==1 && !handicapBlack.empty();
    req.program=handicap?handicapBlack:program;
    req.version=gomoku::EngineVersion::Rapfi2025;
    req.player=side;
    req.threads=side==1?1:threads;
    req.rapfi_strength=side==1?trainingBlackStrength:100;
    req.turn_time_ms=rematchTurnMs(side);
}

class Rematches {
    mutex guard;
    condition_variable ready;
    deque<Job> jobs;
    fs::path program,handicapBlack;
    string snapshot=R"({"phase":"idle"})";
    int threads=18;
    SanginTrace trace;
    unsigned long long turn=0;
    bool searching=false;
    void event(const string& line) {
        lock_guard<mutex> l(guard);
        trace.accept(line);
        if(!rates.empty() && trace.winRate>=0)
            rates.back()=trace.blackPercent(1+rates.size()%2);
    }
    vector<double> rates;
    void report(const Job& job,const string& phase){
        ostringstream out;
        out<<"{\"phase\":\""<<phase<<"\",\"ply\":"<<job.ply
           <<",\"blackModel\":\""<<(handicapBlack.empty()?"Mix9":"Mix9 0.44.1")<<"\""
           <<",\"blackStrength\":"<<trainingBlackStrength
           <<",\"blackMs\":"<<rematchTurnMs(1)<<",\"whiteMs\":"<<rematchTurnMs(2)
           <<",\"attempt\":"<<job.attempt+1<<",\"moves\":[";
        for(size_t i=0;i<job.game.size();++i){
            if(i)out<<',';
            out<<'['<<job.game[i].r<<','<<job.game[i].c<<']';
        }
        out<<"]}";
        lock_guard<mutex> l(guard);
        rates.resize(job.game.size(),-1);
        if(phase=="finished" || phase=="won") {
            Board board{};
            for(size_t i=0;i<job.game.size();++i) {
                auto m=job.game[i];
                board[m.r][m.c]=1+i%2;
            }
            auto last=job.game.back();
            int player=job.game.size()%2?1:2;
            rates.back()=gomoku::check_win_at(board,15,last.r,last.c,player)?(player==1?100:0):50;
        }
        trace={};
        searching=phase=="playing";
        ++turn;
        snapshot=out.str();
        if(phase=="won")ofstream(folder/"last.json")<<snapshot;
    }
    // Interrupted searches restart with the full budget for that colour.
    bool match(Job& job){
        const int root=job.ply-1;
        {lock_guard<mutex> l(guard);rates.clear();}
        job.game.assign(job.original.begin(),job.original.begin()+root);
        Board b{};
        if(!gomoku_public::rebuild_board(job.game,15,b))throw runtime_error("invalid prefix");
        gomoku::RetainedEngine players[2];
        int winner=0, corrections=0;
        bool explored=false;
        const bool explore=job.tries>0;
        job.forced=false;
        while(job.game.size()<225){
            const bool first=int(job.game.size())==root;
            const int side=1+job.game.size()%2;
            gomoku::ExternalEngineRequest req;
            configureRematch(req,side,threads,program,handicapBlack);
            req.board_size=15;req.moves=job.game;req.cancel=&gomoku::InferenceSlot::interrupt;
            report(job,"playing");
            gomoku::AnalyzedMove answer;
            {
                gomoku::InferenceSlot slot(true);
                req.deadline=chrono::steady_clock::now()+chrono::milliseconds(req.turn_time_ms+2000);
                answer=players[side-1].think(req,{},first&&explore?8:1,
                    [this](const string& line){event(line);});
                if(gomoku::InferenceSlot::interrupt.load())continue;
            }
            Move move=answer.move;
            if(!gomoku::is_legal_move(b,15,side,move))throw runtime_error("no legal engine response: "+answer.error);
            if(side==2) {
                Move hint{-1,-1};
                if(first) {
                    job.forced=answer.mate && answer.score<0;
                    if(!job.attempt) {
                        int at,r,c;
                        if(ifstream(job.file.string()+".hint")>>at>>r>>c && at==job.ply)hint={r,c};
                    }
                }
                bool trial=false;
                move=book().trainingMove(b,answer,first && explore,job.previous,hint,trial);
                if(trial)explored=true;
                else if(!same(move,answer.move) && !same(move,hint))++corrections;
            }
            if(!gomoku::is_legal_move(b,15,side,move))throw runtime_error("illegal candidate");
            job.game.push_back(move); b[move.r][move.c]=side;
            if(gomoku::check_win_at(b,15,move.r,move.c,side)){winner=side;break;}
        }
        report(job,"finished");
        const auto replay=job.file.string()+"."+to_string(job.attempt+1)+".txt";
        if(!save(replay,job.game,winner))throw runtime_error("replay write failed");
        book().observe(job.game,winner);
        cerr<<"[rematch] ply="<<job.ply<<" attempt="<<job.attempt+1<<" winner="<<winner<<" replay="<<replay
            <<" moves="<<job.game.size()<<" explored="<<explored<<" corrections="<<corrections
            <<" black_model="<<(handicapBlack.empty()?"mix9":"mix9-0.44.1")
            <<" strength="<<trainingBlackStrength
            <<" black_ms="<<rematchTurnMs(1)<<" white_ms="<<rematchTurnMs(2)<<endl;
        if(winner==2 && !same(job.original[root],job.game[root])){
            Board prefix{};
            Game prior(job.game.begin(),job.game.begin()+root);
            if(!gomoku_public::rebuild_board(prior,15,prefix) ||
               !book().promote(prefix,job.original[root],job.game[root],job.ply))
                throw runtime_error("rule write failed");
            report(job,"won");
            fs::rename(job.file,job.file.string()+".done");
            return true;
        }
        job.previous=job.game[root];
        ++job.attempt;
        if(job.forced || ++job.tries>=3){
            job.ply-=2;job.tries=0;job.previous={-1,-1};
            if(job.ply<2)job.ply=book().critical(job.original);
        }
        job.checkpoint();
        return false;
    }
    void run(){
        for(;;){
            Job job;
            {
                unique_lock<mutex> l(guard);
                ready.wait(l,[&]{return !jobs.empty();});
                job=move(jobs.front());jobs.pop_front();
            }
            try {
                if(job.original.empty()&&!job.load()) {cerr<<"Invalid rematch replay "<<job.file<<endl;continue;}
                if(match(job))continue;
            } catch(const exception& e){
                cerr<<"[rematch] "<<e.what()<<endl;report(job,"retrying");
                this_thread::sleep_for(chrono::seconds(5));
            }
            lock_guard<mutex> l(guard);
            jobs.push_back(move(job));
        }
    }
public:
    void start(const fs::path& runtime,int count){
        program=gomoku::external_runtime_path(runtime,gomoku::EngineVersion::Rapfi2025);
        const fs::path live=".run/rapfi-live/runtime/pbrain-rapfi";
        if(fs::is_regular_file(live))program=live;
        const fs::path upgraded=".run/rapfi-update-runtime";
        const auto ready=[&](const char* file){return fs::is_regular_file(upgraded/file);};
        if(ready("pbrain-rapfi") && ready("config.toml") && ready("model260809.bin") &&
           ready("mix9svqfreestyle_bsmix.bin.lz4") && ready("mix9svqrenju_bs15_black.bin.lz4") &&
           ready("mix9svqrenju_bs15_white.bin.lz4") && ready("mix9svqstandard_bs15.bin.lz4"))
            handicapBlack=upgraded/"pbrain-rapfi";
        else cerr<<"[rematch] Rapfi 0.44.1 Mix9 opponent missing, using standard Rapfi at strength 50\n";
        threads=count>0?min(18,count):18;
        fs::create_directories(folder);
        ifstream last(folder/"last.json");
        if(last)getline(last,snapshot);
        size_t imported=0;
        for(const auto& f:fs::directory_iterator(folder)) {
            auto path=f.path();
            if(path.extension()==".loss")jobs.push_back(Job{path});
            if(path.extension()==".loss" || path.extension()==".done" || path.extension()==".txt")
                imported+=book().importReplay(path);
        }
        cerr<<"[rematch] loaded "<<imported<<" games for white move selection\n";
        thread([this]{run();}).detach();
    }
    void enqueue(const Game& moves){
        try{
            lock_guard<mutex> l(guard);
            auto path=folder/(to_string(chrono::system_clock::now().time_since_epoch().count())+".loss");
            if(!save(path,moves,1))throw runtime_error("loss write failed");
            book().observe(moves,1);
            jobs.push_back(Job{path});ready.notify_one();
        }catch(const exception& e){cerr<<"[rematch] "<<e.what()<<endl;}
    }
    string status(){
        lock_guard<mutex> l(guard);
        if(!searching && rates.empty())return snapshot;
        ostringstream out;
        out<<snapshot.substr(0,snapshot.size()-1)<<",\"revision\":\"ai-"<<turn<<'\"';
        writeBroadcastRates(out,rates);
        if(searching){out<<",\"search\":";trace.write(out);}
        out<<'}';
        return out.str();
    }
};
inline Rematches& rematches(){static auto* instance=new Rematches;return *instance;}
inline void submit(const Game& moves){rematches().enqueue(moves);}
}
