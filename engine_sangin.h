#pragma once
#include "engine_strength.h"
#include <map>

namespace gomoku {

struct SanginConfig {
    int threads=18,turn_ms=0;
    SearchObserver observer;
    int stable_ms=0;
    std::filesystem::path primary_program,gpu_program,gpu_model,gpu_config;
};
inline SanginConfig sangin_config(int threads=18) {
    SanginConfig config;config.threads=threads>0?std::min(18,threads):18;
    config.turn_ms=strong_turn_budget_ms(30000);
    if(const char* path=std::getenv("SANGIN_RAPFI_PROGRAM"))config.primary_program=path;
    if(const char* path=std::getenv("SANGIN_GPU_PROGRAM"))config.gpu_program=path;
    if(const char* path=std::getenv("SANGIN_GPU_MODEL"))config.gpu_model=path;
    if(const char* path=std::getenv("SANGIN_GPU_CONFIG"))config.gpu_config=path;
    return config;
}

// KataGomo ignores INFO rule/thread_num. Require its effective file settings
// before using it as a Renju proposal engine within a shared worker budget.
inline bool sangin_gpu_config_valid(const SanginConfig& config,std::string& error) {
    if(config.gpu_program.empty())return false;
    for(const auto& file:{config.gpu_program,config.gpu_model,config.gpu_config}) {
        std::error_code ec;
        if(file.empty()||!std::filesystem::is_regular_file(file,ec)) {
            error="GPU engine, model or configuration file is missing";return false;
        }
    }
    std::map<std::string,std::string> values;
    std::ifstream input(config.gpu_config);std::string line;
    while(std::getline(input,line)) {
        line=line.substr(0,line.find('#'));
        const auto equal=line.find('=');if(equal==std::string::npos)continue;
        auto trim=[](std::string s) {
            const auto a=s.find_first_not_of(" \t\r\n");
            return a==std::string::npos?std::string{}:s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);
        };
        values[trim(line.substr(0,equal))]=trim(line.substr(equal+1));
    }
    if(values.count("rules")||values["basicRule"]!="RENJU"||values["VCNRule"]!="NOVC"||
       values["maxMoves"]!="0"||values["firstPassWin"]!="false"||values["numSearchThreads"]!="1"||values["ponderingEnabled"]!="false") {
        error="GPU configuration requires basicRule=RENJU, VCNRule=NOVC, maxMoves=0, firstPassWin=false, numSearchThreads=1 and ponderingEnabled=false";return false;
    }
    return true;
}

class SanginEngine {
    std::timed_mutex gate_;
    RetainedEngine primary_,gpu_;
    std::string failed_gpu_;
public:
    void reset() {std::lock_guard<std::timed_mutex> lock(gate_);primary_.reset();gpu_.reset();failed_gpu_.clear();}
    AnalyzedMove warm_gpu(const SanginConfig& config,std::string& error,int startup_ms=300000) {
        std::lock_guard<std::timed_mutex> lock(gate_);
        AnalyzedMove result;error.clear();
        if(!sangin_gpu_config_valid(config,error)){result.error=error;return result;}
        ExternalEngineRequest request;request.version=EngineVersion::Rapfi2025;request.player=2;
        request.program=std::filesystem::absolute(config.gpu_program);request.threads=1;
        request.arguments={"gom","-model",std::filesystem::absolute(config.gpu_model).string(),
            "-config",std::filesystem::absolute(config.gpu_config).string()};
        request.rapfi_extensions=false;request.turn_time_ms=1000;
        request.startup_timeout_ms=std::clamp(startup_ms,1000,600000);
        request.deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(request.startup_timeout_ms+2000);
        // An empty warmup history is a prefix of every real opening. The generic
        // BOARD protocol reconstructs each position while retaining model memory.
        result=gpu_.think(request);error=result.error;
        if(result.move.r<0||!error.empty())failed_gpu_=config.gpu_program.string()+"\n"+config.gpu_model.string()+"\n"+config.gpu_config.string();
        else failed_gpu_.clear();
        return result;
    }
    EnsembleStats choose(int board[kMaxBoard][kMaxBoard],int size,const std::vector<Move>& history,
        int player,const std::filesystem::path& runtime,SanginConfig config,std::string& error,
        const std::atomic<bool>* cancel=nullptr) {
        using Clock=std::chrono::steady_clock;
        const auto started=Clock::now();
        const int configured=std::clamp(config.turn_ms>0?config.turn_ms:strong_turn_budget_ms(30000),100,30000);
        const int budget=history.size()<10?std::min(configured,5000):configured;
        const auto deadline=started+std::chrono::milliseconds(budget-std::min(200,budget/10));
        auto cancelled=[&]{return cancel&&cancel->load();};
        auto remaining=[&]{return std::max(0,static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count()));};
        EnsembleStats stats;error.clear();
        auto finish=[&](Move move,EnsembleSource source) {
            stats.move=cancelled()?Move{-1,-1}:move;stats.source=source;
            stats.total_ms=static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count());
            if(std::getenv("GOMOKU_BENCH_TRACE"))std::fprintf(stderr,
                "sangin source=%s workers=%d experts=%d/%d depth=%d ms=%d move=%d,%d error=%s\n",
                ensemble_source_name(source),config.threads,stats.experts_answered,stats.experts_launched,
                stats.local_depth,stats.total_ms,stats.move.r,stats.move.c,error.c_str());
            return stats;
        };
        if(cancelled())return finish({-1,-1},EnsembleSource::LocalSearch);
        std::unique_lock<std::timed_mutex> lock(gate_,std::defer_lock);
        while(!lock.try_lock_for(std::chrono::milliseconds(2))) {
            if(cancelled())return finish({-1,-1},EnsembleSource::LocalSearch);
            if(Clock::now()>=deadline){error="Sangin is busy";return finish({-1,-1},EnsembleSource::LocalSearch);}
        }
        if(cancelled())return finish({-1,-1},EnsembleSource::LocalSearch);
        const Move emergency=first_legal_move(board,size,player);
        if(emergency.r<0)return finish(emergency,EnsembleSource::LocalSearch);
        Move tactical=find_immediate_win(board,size,player);
        if(tactical.r>=0)return finish(tactical,EnsembleSource::LocalTactics);
        tactical=find_immediate_win(board,size,3-player);
        if(is_legal_move(board,size,player,tactical))return finish(tactical,EnsembleSource::LocalTactics);
        const auto endgame=prove_nonloss_endgame(board,size,player,12,std::min(200,remaining()/10),cancel);
        if(endgame.value>=0&&is_legal_move(board,size,player,endgame.move)) {
            stats.local_proved_win=endgame.value>0;return finish(endgame.move,EnsembleSource::LocalEndgame);
        }
        config.threads=std::min(18,strong_total_threads(config.threads,std::thread::hardware_concurrency()));
        std::string gpu_error;
        const std::string gpu_key=config.gpu_program.string()+"\n"+config.gpu_model.string()+"\n"+config.gpu_config.string();
        const bool use_gpu=config.threads>=2&&!config.gpu_program.empty()&&gpu_key!=failed_gpu_&&sangin_gpu_config_valid(config,gpu_error);
        if(!gpu_error.empty())std::fprintf(stderr,"[sangin] %s; using CPU\n",gpu_error.c_str());
        ExternalEngineRequest request;
        request.version=EngineVersion::Rapfi2025;request.player=player;request.board_size=size;
        request.moves=history;request.level=5;request.cancel=cancel;
        request.program=config.primary_program.empty()?external_runtime_path(runtime,request.version):config.primary_program;
        // There is no post-search verifier in CPU-only Sangin. The outer
        // deadline already reserves process cleanup; spend the rest on search.
        const int reserve=0;
        request.deadline=deadline-std::chrono::milliseconds(reserve);
        request.turn_time_ms=std::max(1,remaining()-reserve);
        request.threads=config.threads-(use_gpu?1:0);
        AnalyzedMove gpu_proposal;
        std::thread gpu_worker;
        if(use_gpu) {
            const int phase=budget>=15000?5000:std::max(1,(remaining()-reserve)*45/100);
            request.deadline=std::min(request.deadline,Clock::now()+std::chrono::milliseconds(phase));
            request.turn_time_ms=phase;
            ExternalEngineRequest proposal=request;
            proposal.program=std::filesystem::absolute(config.gpu_program);proposal.threads=1;
            proposal.rapfi_extensions=false;
            proposal.arguments={"gom","-model",std::filesystem::absolute(config.gpu_model).string(),
                "-config",std::filesystem::absolute(config.gpu_config).string()};
            ++stats.experts_launched;
            gpu_worker=std::thread([&,proposal]{gpu_proposal=gpu_.think(proposal);});
        }
        std::error_code runtime_error;
        if(std::filesystem::is_regular_file(request.program,runtime_error))++stats.experts_launched;
        // Compare two roots from one completed depth before committing more time.
        // Keep a single uninterrupted principal variation for live play.
        const int stable_ms=use_gpu?0:config.stable_ms;
        const bool adaptive=stable_ms<=0 && budget>=15000 && remaining()>5000;
        auto probe=request;
        if(adaptive) {
            probe.deadline=std::min(request.deadline,Clock::now()+std::chrono::milliseconds(5000));
            probe.turn_time_ms=5000;
        }
        auto result=primary_.think(probe,{},adaptive?2:1,config.observer,stable_ms);
        if(gpu_worker.joinable())gpu_worker.join();
        if(cancelled())return finish({-1,-1},EnsembleSource::LocalSearch);
        if(use_gpu&&!is_legal_move(board,size,player,gpu_proposal.move)) {
            failed_gpu_=gpu_key;
            if(gpu_proposal.error.find("timed out")!=std::string::npos)++stats.experts_timeout;
            std::fprintf(stderr,"[sangin] GPU unavailable (%s); subsequent moves use CPU until reset/restart\n",gpu_proposal.error.c_str());
        }
        bool clear=false;
        if(adaptive) {
            const auto& lines=result.completed_candidates;
            int gap=-1;
            if(lines.size()==2 && is_legal_move(board,size,player,result.move)) {
                const auto& best=lines[0];
                gap=best.score-lines[1].score;
                const bool agrees=best.move.r==result.move.r && best.move.c==result.move.c;
                clear=agrees && (best.score>=29500 ||
                    council_equivalent_moves(board,size,best.move,lines[1].move) ||
                    (result.completed_depth>=6 && gap>=100));
            }
            if(use_gpu && is_legal_move(board,size,player,gpu_proposal.move) &&
               is_legal_move(board,size,player,result.move) &&
               !council_equivalent_moves(board,size,result.move,gpu_proposal.move)) clear=false;
            if(std::getenv("GOMOKU_BENCH_TRACE")) std::fprintf(stderr,
                "sangin probe_ms=%d depth=%d gap=%d clear=%d\n",
                result.elapsed_ms,result.completed_depth,gap,clear);
            if(!clear && !use_gpu && remaining()>0) {
                auto deep=request;
                deep.turn_time_ms=remaining();
                deep.deadline=std::min(deadline,Clock::now()+std::chrono::milliseconds(deep.turn_time_ms));
                auto refined=primary_.think(deep,{},1,config.observer);
                if(is_legal_move(board,size,player,refined.move)) result=refined;
            }
        }
        const bool primary_answered=is_legal_move(board,size,player,result.move);
        if(primary_answered)++stats.experts_answered;
        if(is_legal_move(board,size,player,gpu_proposal.move))++stats.experts_answered;
        stats.expert_available=stats.experts_answered>0;
        if(use_gpu&&!clear&&!(result.has_score&&result.mate&&result.score>0)&&remaining()>reserve+50) {
            ExternalEngineRequest common=request;common.threads=config.threads;
            common.turn_time_ms=remaining()-reserve;
            common.deadline=deadline-std::chrono::milliseconds(reserve);
            std::vector<Move> roots;
            if(is_legal_move(board,size,player,result.move))roots.push_back(result.move);
            if(is_legal_move(board,size,player,gpu_proposal.move)&&!roots.empty()&&
                !council_equivalent_moves(board,size,result.move,gpu_proposal.move))roots.push_back(gpu_proposal.move);
            if(roots.size()==2) {
                const auto assessed=primary_.think(common,roots,2,config.observer);
                const auto choice=council_select(result,assessed,roots,board,size,player,result.depth);
                stats.council_roots=2;stats.council_complete=choice.complete;
                stats.council_promoted=choice.promoted;stats.council_depth=choice.depth;
                if(std::getenv("GOMOKU_BENCH_TRACE"))std::fprintf(stderr,
                    "sangin-council plies=%zu complete=%d promoted=%d depth=%d floor=%d reason=%s gpu=%d,%d\n",
                    history.size(),choice.complete,choice.promoted,choice.depth,result.depth,choice.reason,
                    gpu_proposal.move.r,gpu_proposal.move.c);
                if(choice.complete){result.move=choice.move;result.depth=choice.depth;result.score=choice.score;}
            } else {
                // Agreement, unavailable GPU, or failed CPU proposal: strengthen
                // the unrestricted primary with all workers and the remaining clock.
                const auto deeper=primary_.think(common,{},1,config.observer);
                if(is_legal_move(board,size,player,deeper.move))result=deeper;
            }
        }
        if(is_legal_move(board,size,player,result.move)) {
            if(!primary_answered)++stats.experts_answered;
            stats.local_proved_win=result.has_score && result.mate && result.score>0;
            stats.local_depth=result.depth;stats.expert_available=true;
            return finish(result.move,stats.council_promoted?EnsembleSource::ExpertArbitrated:EnsembleSource::ExpertDelegated);
        }
        error=result.error.empty()?"Rapfi returned no legal move":result.error;
        // An independent GPU proposal is legal but not a tactical certificate.
        if(is_legal_move(board,size,player,gpu_proposal.move))return finish(gpu_proposal.move,EnsembleSource::ExpertDelegated);
        if(remaining()>1100) {
            SearchStats local_stats;
            const Move fallback=choose_ai_move(board,size,player,5,nullptr,config.threads,{-1,-1},cancel,&local_stats,remaining()-1000);
            stats.local_depth=local_stats.search_depth;
            if(is_legal_move(board,size,player,fallback))return finish(fallback,EnsembleSource::LocalSearch);
        }
        return finish(emergency,EnsembleSource::LocalSearch);
    }
};
inline SanginEngine& sangin_engine() {static SanginEngine engine;return engine;}
inline void prepare_sangin_gpu() {
    const auto config=sangin_config();if(config.gpu_program.empty())return;
    std::fprintf(stderr,"[sangin] Preparing GPU before the game clock; initial OpenCL tuning can take several minutes.\n");
    std::string error;const auto warmed=sangin_engine().warm_gpu(config,error);
    std::fprintf(stderr,"%s",warmed.initialization_log.c_str());
    if(warmed.move.r<0)std::fprintf(stderr,"[sangin] GPU preparation failed (%s); CPU mode remains available.\n",error.c_str());
    else std::fprintf(stderr,"[sangin] GPU model loaded; ready for bounded proposals.\n");
}
inline EnsembleStats choose_sangin_move(int board[kMaxBoard][kMaxBoard],int size,const std::vector<Move>& history,
    int player,int threads,const std::filesystem::path& runtime,std::string& error,const std::atomic<bool>* cancel=nullptr) {
    return sangin_engine().choose(board,size,history,player,runtime,sangin_config(threads),error,cancel);
}
} // namespace gomoku
