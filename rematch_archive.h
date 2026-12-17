#pragma once
#include "sangin_learning.h"

namespace sangin_learning {
// Only completed, validated rematches enter the public index. HTTP keys
// are looked up in memory and are never used to construct filesystem paths.
class ReplayArchive {
    struct Entry {
        string summary, moves;
    };
    mutex guard;
    unordered_map<string,Entry> entries;
    string listing="[]";
    fs::file_time_type scanned=fs::file_time_type::min();

    void refresh(const fs::path& directory) {
        if(!fs::exists(directory))return;
        auto stamp=fs::last_write_time(directory);
        if(stamp==scanned)return;
        const auto offset=chrono::system_clock::now().time_since_epoch()-
                          fs::file_time_type::clock::now().time_since_epoch();
        for(const auto& f:fs::directory_iterator(directory)) {
            auto path=f.path();
            if(path.extension()!=".txt" || f.is_symlink() || !f.is_regular_file())continue;
            string id=path.stem().string();
            auto split=id.find(".loss.");
            if(split==string::npos || entries.count(id))continue;
            string source=id.substr(0,split), attempt=id.substr(split+6);
            auto digits=[](const string& s){return !s.empty() && s.find_first_not_of("0123456789")==string::npos;};
            if((source!="first" && !digits(source)) || !digits(attempt))continue;
            Game game;
            int winner;
            if(!Book::readReplay(path,game,winner))continue;
            auto time=chrono::duration_cast<chrono::milliseconds>(
                f.last_write_time().time_since_epoch()+offset).count();
            ostringstream summary,moves;
            summary<<"[\""<<id<<"\","<<time<<','<<winner<<','<<game.size()<<']';
            moves<<'[';
            for(size_t i=0;i<game.size();++i){
                if(i)moves<<',';
                moves<<'['<<game[i].r<<','<<game[i].c<<']';
            }
            moves<<']';
            entries.emplace(id,Entry{summary.str(),moves.str()});
        }
        listing="[";
        for(const auto& entry:entries) {
            if(listing.size()>1)listing+=',';
            listing+=entry.second.summary;
        }
        listing+=']';
        scanned=stamp;
    }
public:
    string get(const string& id,const fs::path& directory=folder) {
        lock_guard<mutex> l(guard);
        if(id.empty() || !entries.count(id))refresh(directory);
        if(id.empty())return listing;
        auto it=entries.find(id);
        return it==entries.end()?"":it->second.moves;
    }
};
}
