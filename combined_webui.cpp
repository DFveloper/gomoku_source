#include <cstdlib>
#include <thread>
#include <vector>
#include <string>
#include <iostream>

int play_main(int,char**);
int match_main(int,char**);

int main(int argc,char** argv) {
    if(argc!=4) {
        std::cerr<<"Usage: gomoku_shared_webui PLAY_PORT MATCH_PORT PUBLIC_ORIGIN\n";
        return 2;
    }
    auto serve=[&](bool match){
        std::vector<std::string> args={argv[0],"--host","127.0.0.1","--port",argv[match?2:1],
            "--public-mode","--public-url",std::string(argv[3])+(match?"/gomoku_match":"/gomoku"),"-t","18"};
        std::vector<char*> params;
        for(auto& s:args) params.push_back(s.data());
        params.push_back(nullptr);
        return (match?match_main:play_main)(int(args.size()),params.data());
    };
    // A failed listener must fail the service so the supervisor restarts both.
    std::thread match([&]{std::_Exit(serve(true));});
    std::_Exit(serve(false));
}
