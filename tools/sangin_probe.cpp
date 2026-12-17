#include <iostream>
#include "engine_sangin.h"
using namespace gomoku;
int main(int argc,char** argv) {
    std::filesystem::path runtime="third_party/runtime";
    bool warmup=false;int turn_ms=10000,warmup_ms=300000;
    for(int i=1;i<argc;++i) {
        const std::string arg=argv[i];
        if(arg=="--runtime"&&i+1<argc)runtime=argv[++i];
        else if(arg=="--turn-ms"&&i+1<argc) {try{turn_ms=std::stoi(argv[++i]);}catch(...){return 2;}}
        else if(arg=="--warmup-gpu")warmup=true;
        else if(arg=="--warmup-ms"&&i+1<argc) {try{warmup_ms=std::stoi(argv[++i]);}catch(...){return 2;}}
        else {std::cerr<<"usage: sangin_probe [--runtime DIR] [--turn-ms 100..10000] [--warmup-gpu] [--warmup-ms 1000..600000]\n";return 2;}
    }
    if(turn_ms<100||turn_ms>10000||warmup_ms<1000||warmup_ms>600000)return 2;
    auto config=sangin_config(4);config.turn_ms=turn_ms;
    if(warmup) {
        std::string error;
        if(!sangin_gpu_config_valid(config,error)) {std::cerr<<"GPU configuration: "<<error<<'\n';return 1;}
        const auto reply=sangin_engine().warm_gpu(config,error,warmup_ms);
        std::cout<<reply.initialization_log<<"\nGPU warmup move="<<reply.move.r<<','<<reply.move.c<<" error="<<reply.error<<'\n';
        // This is a cold-start diagnostic outside the game clock. It does not
        // establish that a GPU is faster, or that its moves improve strength.
        return reply.move.r>=0&&reply.error.empty()?0:1;
    }
    int board[kMaxBoard][kMaxBoard]{};board[7][7]=1;
    SanginEngine engine;std::string error;
    if(!config.gpu_program.empty()) {
        const auto ready=engine.warm_gpu(config,error,warmup_ms);
        std::cout<<ready.initialization_log;
        if(ready.move.r<0||!error.empty()){std::cerr<<"GPU prepare failed: "<<error<<'\n';return 1;}
    }
    auto first=engine.choose(board,15,{{7,7}},2,runtime,config,error);
    std::cout<<"Sangin first move="<<first.move.r<<','<<first.move.c<<" depth="<<first.local_depth
        <<" ms="<<first.total_ms<<" experts="<<first.experts_answered<<" error="<<error<<'\n';
    if(!is_legal_move(board,15,2,first.move)||first.total_ms>turn_ms||first.experts_answered==0)return 1;
    board[first.move.r][first.move.c]=2;
    const Move reply=first_legal_move(board,15,1);board[reply.r][reply.c]=1;
    const auto second=engine.choose(board,15,{{7,7},first.move,reply},2,runtime,config,error);
    std::cout<<"Sangin continuation="<<second.move.r<<','<<second.move.c<<" depth="<<second.local_depth
        <<" ms="<<second.total_ms<<" experts="<<second.experts_answered<<" error="<<error<<'\n';
    return is_legal_move(board,15,2,second.move)&&second.total_ms<=turn_ms&&second.experts_answered>0?0:1;
}
