#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <sstream>
#include <vector>

// Owned by a single broadcast revision. Only typed numeric data goes on the wire.
struct SanginTrace {
    std::deque<int> visits;
    unsigned long long count=0;
    int best=-1, current=-1;
    std::vector<std::pair<int,double>> policy;
    void visit(int square) {
        if(visits.size()>=384)visits.pop_front();
        visits.push_back(square);
        ++count;
    }
    // Rapfi reports a fractional win rate for the side to move. Commit only
    // the first completed PV, never a secondary line from a MultiPV search.
    bool primary=false;
    int pendingSquare=-1, evaluatedSquare=-1;
    double pendingRate=-1, winRate=-1;
    double blackPercent(int player) const {
        if(winRate<0)return -1;
        return 100*(player==1?winRate:1-winRate);
    }
    void accept(const std::string& line) {
        if(line.rfind("INFO PV DONE",0)==0) {
            if(primary && pendingRate>=0) {
                winRate=pendingRate;
                evaluatedSquare=pendingSquare;
            }
            primary=false;
            return;
        }
        if(line.rfind("INFO PV ",0)==0) {
            int pv=-1;
            primary=std::sscanf(line.c_str(),"INFO PV %d",&pv)==1 && pv==0;
            pendingRate=-1;pendingSquare=-1;
            return;
        }
        if(line.rfind("INFO ",0)==0) {
            if(!primary)return;
            double value;
            int x,y;
            if(std::sscanf(line.c_str(),"INFO WINRATE %lf",&value)==1 &&
               std::isfinite(value) && value>=0 && value<=1)pendingRate=value;
            if(std::sscanf(line.c_str(),"INFO BESTLINE %d,%d",&x,&y)==2 &&
               x>=0 && x<15 && y>=0 && y<15)pendingSquare=y*15+x;
            return;
        }
        if(line.rfind("MESSAGE REALTIME POLICY ",0)==0) {
            std::istringstream in(line.substr(24));
            int index;
            char sep;
            double p;
            std::vector<std::pair<int,double>> values;
            bool seen[225]{};
            double total=0;
            while(in>>index>>sep>>p) {
                if(index<0 || index>=225 || seen[index] || sep!=':' ||
                   !std::isfinite(p) || p<0 || p>1)return;
                seen[index]=true;
                total+=p;
                values.emplace_back(index,p);
            }
            if(std::abs(total-1)>0.001)return;
            std::stable_sort(values.begin(),values.end(),[](auto a,auto b){return a.second>b.second;});
            // Keep the full nucleus, with the original (unrenormalized) probabilities.
            policy.clear();
            double mass=0;
            for(auto v:values) {
                policy.push_back(v);
                mass+=v.second;
                if(mass>=0.90*total)break;
            }
            return;
        }
        if(line.rfind("MESSAGE REALTIME REFRESH",0)==0) {
            visit(-1);current=best=-1;return;
        }
        char event[10];
        int x,y;
        if(std::sscanf(line.c_str(),"MESSAGE REALTIME %9s %d,%d",event,&x,&y)!=3 ||
           x<0 || x>=15 || y<0 || y>=15)return;
        const int square=y*15+x;
        const std::string type(event);
        if(type=="POS"){current=square;visit(square);}
        else if(type=="DONE" && current==square)current=-1;
        else if(type=="BEST")best=square;
    }
    void write(std::ostream& out) const {
        out<<"{\"count\":"<<count<<",\"current\":"<<current<<",\"best\":"<<best<<",\"visits\":[";
        for(size_t i=0;i<visits.size();++i)out<<(i?",":"")<<visits[i];
        out<<"],\"policy\":[";
        for(size_t i=0;i<policy.size();++i)
            out<<(i?",":"")<<'['<<policy[i].first<<','<<policy[i].second<<']';
        out<<"]}";
    }
};


// A gap means the archived position was never evaluated, not even odds.
inline void writeBroadcastRates(std::ostream& out,const std::vector<double>& rates) {
    out<<",\"rates\":[";
    for(size_t i=0;i<rates.size();++i) {
        if(i)out<<',';
        if(rates[i]<0)out<<"null";else out<<rates[i];
    }
    out<<']';
}
