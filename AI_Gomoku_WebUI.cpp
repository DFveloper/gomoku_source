#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "gomoku_core.h"
#include "engine_strength.h"
#include "engine_sangin.h"
#include "sangin_learning.h"
#include "sangin_trace.h"
#include "public_mode_common.h"
#include "shared_inference.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
using Socket = SOCKET;
constexpr Socket kInvalidSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
constexpr Socket kInvalidSocket = -1;
#endif

using namespace std;

namespace {

constexpr int kMaxBoard = gomoku::kMaxBoard;
constexpr int kMinBoard = 9;
constexpr int kDefaultBoard = 15;
constexpr int kAiDepth = 4;
constexpr int kMaxLevel = 5;
constexpr size_t kMaxRequest = 2 * 1024 * 1024;

struct MoveReview {
    int r = 0;
    int c = 0;
    int p = 0;
    double winrate = 50.0;
    string label = "Book";
};

struct Game {
    mutex lock;
    int size = kDefaultBoard;
    int board[kMaxBoard][kMaxBoard]{};
    bool heat = false;
    bool game_over = false;
    int winner = 0;
    vector<pair<int, int>> moves;
    vector<MoveReview> reviews;
    pair<int, int> last_move{-1, -1};
    gomoku::WinLine win_line{};
    bool review_mode = false;
    int review_ply = 0;
    bool ai_thinking = false;
    int ai_job = 0;
    shared_ptr<atomic<bool>> ai_cancel;
    int engine = static_cast<int>(gomoku::EngineVersion::CurrentV3);
    int level = kAiDepth;
    pair<int, int> forbidden{-1, -1};
    chrono::steady_clock::time_point forbidden_at{};
    unsigned long long revision = 1;
};

Game game;
atomic<bool> running{true};
atomic<int> active_ai_workers{0};
atomic<int> active_connections{0};
Socket listener_socket = kInvalidSocket;
filesystem::path web_root;
filesystem::path sangin_web_root;
string public_origin;
int ai_threads = 0;
filesystem::path engine_runtime_root;
bool public_mode = false;
bool sangin_candidate = false;

void close_socket(Socket s) {
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

string json_escape(const string& value) {
    string out;
    out.reserve(value.size() + 8);
    for (unsigned char ch : value) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch >= 0x20) out += static_cast<char>(ch);
        }
    }
    return out;
}

bool five_for(const int board[kMaxBoard][kMaxBoard], int size, int player) {
    return gomoku::has_five_for(board, size, player);
}

// Black's win chance with `mover` to move, from the shared Chess.com-style
// core model: forced fives and continuous-four chains pin 100/0, everything
// else runs through a logistic curve over a tempo-aware evaluation.
double black_winrate(int board[kMaxBoard][kMaxBoard], int size, int mover) {
    return gomoku::black_win_chance(board, size, mover);
}

double best_after(int board[kMaxBoard][kMaxBoard], int size, int player) {
    // Every considered reply hands the move to the opponent.
    const int responder = 3 - player;
    double best = player == 1 ? -1.0 : 101.0;
    auto candidates = gomoku::ranked_candidates(board, size, player, 10, nullptr);
    for (const auto& candidate : candidates) {
        auto move = candidate.second;
        board[move.r][move.c] = player;
        double wr = black_winrate(board, size, responder);
        board[move.r][move.c] = 0;
        best = player == 1 ? max(best, wr) : min(best, wr);
    }
    return best < 0.0 || best > 100.0 ? black_winrate(board, size, player) : best;
}

string classify_move(int player, double before, double after, double best,
                     bool had_win, bool made_win, int ply) {
    double own_delta = player == 1 ? after - before : before - after;
    double best_gap = player == 1 ? best - after : after - best;
    if (had_win && !made_win) return "Missed Win";
    if (made_win) return "Best";
    if (ply < 8 && best_gap < 6.0) return "Book";
    if (own_delta > 14.0 && best_gap < 4.0) return "Brilliant";
    if (own_delta > 8.0) return "Great";
    if (best_gap < 2.0) return "Best";
    if (best_gap < 5.0) return "Excellent";
    if (best_gap < 10.0) return "Good";
    if (best_gap < 18.0) return "Inaccuracy";
    if (best_gap < 32.0) return "Mistake";
    return "Blunder";
}

void compute_reviews_locked() {
    int replay[kMaxBoard][kMaxBoard]{};
    game.reviews.clear();
    for (size_t i = 0; i < game.moves.size(); ++i) {
        int player = i % 2 == 0 ? 1 : 2;
        int r = game.moves[i].first, c = game.moves[i].second;
        double before = black_winrate(replay, game.size, player);
        bool had_win = gomoku::has_forced_four_win(replay, game.size, player);
        double best = best_after(replay, game.size, player);
        replay[r][c] = player;
        bool made_win = five_for(replay, game.size, player);
        double after = black_winrate(replay, game.size, 3 - player);
        game.reviews.push_back({r, c, player, after,
            classify_move(player, before, after, best, had_win, made_win, static_cast<int>(i))});
    }
    game.review_ply = static_cast<int>(game.moves.size());
}

vector<MoveReview> compute_reviews(const vector<gomoku::Move>& moves, int size) {
    int replay[kMaxBoard][kMaxBoard]{};
    vector<MoveReview> reviews;
    reviews.reserve(moves.size());
    for (size_t i = 0; i < moves.size(); ++i) {
        int player = i % 2 == 0 ? 1 : 2;
        int r = moves[i].r, c = moves[i].c;
        double before = black_winrate(replay, size, player);
        bool had_win = gomoku::has_forced_four_win(replay, size, player);
        double best = best_after(replay, size, player);
        replay[r][c] = player;
        bool made_win = five_for(replay, size, player);
        double after = black_winrate(replay, size, 3 - player);
        reviews.push_back({r, c, player, after,
            classify_move(player, before, after, best, had_win, made_win, static_cast<int>(i))});
    }
    return reviews;
}

void cancel_pending_ai_locked() {
    ++game.ai_job;
    if (game.ai_cancel) game.ai_cancel->store(true);
    game.ai_thinking = false;
}

void reset_locked() {
    cancel_pending_ai_locked();
    memset(game.board, 0, sizeof(game.board));
    game.moves.clear();
    game.reviews.clear();
    game.last_move = {-1, -1};
    game.win_line = {};
    game.game_over = false;
    game.winner = 0;
    game.review_mode = false;
    game.review_ply = 0;
    game.forbidden = {-1, -1};
    ++game.revision;
}

gomoku::Move last_move_for_locked(int player) {
    for (int i = static_cast<int>(game.moves.size()) - 1; i >= 0; --i) {
        if ((i % 2 == 0 ? 1 : 2) == player) return {game.moves[i].first, game.moves[i].second};
    }
    return {-1, -1};
}

bool board_full_locked() {
    return game.moves.size() >= static_cast<size_t>(game.size * game.size);
}

void start_ai_locked() {
    if (game.ai_thinking || game.game_over || game.review_mode) return;
    array<int, kMaxBoard * kMaxBoard> snapshot{};
    for (int r = 0; r < kMaxBoard; ++r) for (int c = 0; c < kMaxBoard; ++c)
        snapshot[r * kMaxBoard + c] = game.board[r][c];
    vector<gomoku::Move> history;
    for (auto move : game.moves) history.push_back({move.first, move.second});
    int size = game.size;
    int ply = static_cast<int>(game.moves.size());
    int job = ++game.ai_job;
    gomoku::OpponentStyle style = gomoku::analyze_opponent_style(size, history, 1);
    gomoku::Move last_ai = last_move_for_locked(2);
    int engine = game.engine;
    int level = game.level;
    auto cancel = make_shared<atomic<bool>>(false);
    game.ai_cancel = cancel;
    game.ai_thinking = true;
    ++game.revision;

    ++active_ai_workers;
    thread([snapshot, size, ply, job, style, last_ai, engine, level, cancel, history]() {
        struct WorkerGuard {
            ~WorkerGuard() { --active_ai_workers; }
        } worker_guard;
        gomoku::Move move{-1, -1};
        int local_board[kMaxBoard][kMaxBoard]{};
        for (int r = 0; r < kMaxBoard; ++r) for (int c = 0; c < kMaxBoard; ++c)
            local_board[r][c] = snapshot[r * kMaxBoard + c];
        if (engine == static_cast<int>(gomoku::EngineVersion::CurrentV3)) {
            string error;
            move = gomoku::choose_strong_move(
                local_board, size, history, 2, level, ai_threads,
                engine_runtime_root, error, cancel.get());
        } else if (engine >= static_cast<int>(gomoku::EngineVersion::CarbonClassic)) {
            string error;
            gomoku::ExternalEngineRequest request;
            request.version = static_cast<gomoku::EngineVersion>(engine);
            request.moves = history;
            request.player = 2;
            request.level = level;
            request.board_size = size;
            request.program = gomoku::external_runtime_path(engine_runtime_root,
                                                            request.version);
            request.cancel = cancel.get();
            for (int attempt = 0; attempt < 2; ++attempt) {
                move = gomoku::run_external_engine(request, error);
                if (cancel->load()) return;
                if (gomoku::is_legal_move(local_board, size, 2, move)) break;
                cerr << "[webui] external engine attempt " << attempt + 1
                     << " failed (" << error << ")\n";
            }
        } else {
            move = gomoku::choose_versioned_move(local_board, size, 2, level,
                                                 static_cast<gomoku::EngineVersion>(engine),
                                                 &style, ai_threads, last_ai, cancel.get());
        }
        if (cancel->load()) return;
        if (!gomoku::is_legal_move(local_board, size, 2, move)) {
            // Never strand the human after a transient or malformed engine response.
            move = gomoku::choose_ai_move(local_board, size, 2, max(2, min(level, kAiDepth)),
                                          &style, ai_threads, last_ai, cancel.get());
            if (cancel->load()) return;
            if (!gomoku::is_legal_move(local_board, size, 2, move))
                move = gomoku::first_legal_move(local_board, size, 2);
        }

        lock_guard<mutex> guard(game.lock);
        if (job != game.ai_job || ply != static_cast<int>(game.moves.size()) ||
            game.game_over || game.review_mode) return;
        game.ai_thinking = false;
        if (gomoku::is_legal_move(game.board, game.size, 2, move)) {
            game.board[move.r][move.c] = 2;
            game.moves.push_back({move.r, move.c});
            game.last_move = {move.r, move.c};
            gomoku::WinLine line;
            if (gomoku::check_win_at(game.board, game.size, move.r, move.c, 2, &line)) {
                game.game_over = true;
                game.winner = 2;
                game.win_line = line;
                compute_reviews_locked();
                game.review_mode = true;
            } else if (board_full_locked()) {
                game.game_over = true;
                game.winner = 0;
                compute_reviews_locked();
                game.review_mode = true;
            }
        } else if (board_full_locked()) {
            game.game_over = true;
            game.winner = 0;
            compute_reviews_locked();
            game.review_mode = true;
        }
        ++game.revision;
    }).detach();
}

string status_locked() {
    if (game.review_mode) return "GAME REVIEW";
    if (game.game_over) return game.winner == 0 ? "DRAW" : game.winner == 1 ? "YOU WIN!" : "AI WINS!";
    if (game.ai_thinking) return "CALCULATING...";
    return "YOUR TURN";
}

int engine_count() { return static_cast<int>(gomoku::EngineVersion::Count); }

bool engine_supports_size(int engine, int size) {
    using gomoku::EngineVersion;
    switch (static_cast<EngineVersion>(engine)) {
        case EngineVersion::Rapfi2025: return size >= 5 && size <= 22;
        case EngineVersion::AlphaGomoku2026: return size == 15 || size == 20;
        case EngineVersion::XLNiren: return size == 15;
        default: return size >= kMinBoard && size <= kMaxBoard;
    }
}

bool engine_available_for_size(int engine, int size) {
    if (engine < 0 || engine >= engine_count()) return false;
    if (!engine_supports_size(engine, size)) return false;
    if (engine < static_cast<int>(gomoku::EngineVersion::CarbonClassic)) return true;
    return filesystem::exists(gomoku::external_runtime_path(
        engine_runtime_root, static_cast<gomoku::EngineVersion>(engine)));
}

bool engine_available(int engine) {
    return engine_available_for_size(engine, game.size);
}

string state_json_locked() {
    ostringstream out;
    out << "{\"size\":" << game.size << ",\"board\":[";
    int shown_ply = game.review_mode ? game.review_ply : static_cast<int>(game.moves.size());
    int shown[kMaxBoard][kMaxBoard]{};
    for (int i = 0; i < shown_ply && i < static_cast<int>(game.moves.size()); ++i)
        shown[game.moves[i].first][game.moves[i].second] = i % 2 == 0 ? 1 : 2;
    for (int r = 0; r < game.size; ++r) {
        if (r) out << ',';
        out << '[';
        for (int c = 0; c < game.size; ++c) {
            if (c) out << ',';
            out << shown[r][c];
        }
        out << ']';
    }
    out << "],\"moves\":[";
    for (size_t i = 0; i < game.moves.size(); ++i) {
        if (i) out << ',';
        out << '[' << game.moves[i].first << ',' << game.moves[i].second << ']';
    }
    out << "],\"heat\":" << (game.heat ? "true" : "false")
        << ",\"heatmap\":[";
    if (game.heat && !game.review_mode) {
        bool first = true;
        for (int r = 0; r < game.size; ++r) for (int c = 0; c < game.size; ++c) {
            if (game.board[r][c] != 0) continue;
            if (!first) out << ',';
            first = false;
            int score = min(255, gomoku::get_thr(game.board, game.size, r, c, 2) / 2 +
                                 gomoku::get_thr(game.board, game.size, r, c, 1));
            out << '[' << r << ',' << c << ',' << score << ']';
        }
    }
    out << "],\"gameOver\":" << (game.game_over ? "true" : "false")
        << ",\"winner\":" << game.winner
        << ",\"engines\":[";
    for (int i = 0; i < engine_count(); ++i) {
        if (i) out << ',';
        out << "{\"id\":" << i << ",\"name\":\""
            << json_escape(gomoku::engine_version_name(static_cast<gomoku::EngineVersion>(i)))
            << "\",\"available\":" << (engine_available(i) ? "true" : "false") << '}';
    }
    out << "],\"engine\":" << game.engine
        << ",\"level\":" << game.level
        << ",\"maxLevel\":" << kMaxLevel
        << ",\"reviewMode\":" << (game.review_mode ? "true" : "false")
        << ",\"reviewPly\":" << game.review_ply
        << ",\"aiThinking\":" << (game.ai_thinking ? "true" : "false")
        << ",\"status\":\"" << json_escape(status_locked()) << "\""
        << ",\"revision\":" << game.revision;
    pair<int, int> last = game.last_move;
    if (game.review_mode && game.review_ply > 0 && game.review_ply <= static_cast<int>(game.moves.size()))
        last = game.moves[game.review_ply - 1];
    out << ",\"last\":[" << last.first << ',' << last.second << ']';
    bool show_win = game.win_line.start.r >= 0 && (!game.review_mode || game.review_ply == static_cast<int>(game.moves.size()));
    if (show_win) out << ",\"winLine\":[" << game.win_line.start.r << ',' << game.win_line.start.c << ','
                      << game.win_line.end.r << ',' << game.win_line.end.c << ']';
    else out << ",\"winLine\":null";
    double forbidden_age = game.forbidden.first < 0 ? 1000.0 :
        chrono::duration<double, milli>(chrono::steady_clock::now() - game.forbidden_at).count();
    if (forbidden_age < 700.0)
        out << ",\"forbidden\":[" << game.forbidden.first << ',' << game.forbidden.second << ']';
    else out << ",\"forbidden\":null";
    out << ",\"reviews\":[";
    for (size_t i = 0; i < game.reviews.size(); ++i) {
        if (i) out << ',';
        const auto& item = game.reviews[i];
        out << "{\"r\":" << item.r << ",\"c\":" << item.c << ",\"p\":" << item.p
            << ",\"winrate\":" << item.winrate << ",\"label\":\"" << json_escape(item.label) << "\"}";
    }
    out << "]}";
    return out.str();
}

string replay_locked() {
    ostringstream out;
    out << "GOMOKU_REPLAY_V1 " << game.size << ' ' << game.winner << " OFFLINE\n";
    for (auto move : game.moves) out << move.first << ' ' << move.second << '\n';
    return out.str();
}

string log_locked() {
    ostringstream out;
    int replay[kMaxBoard][kMaxBoard]{};
    out << "--- Gomoku review ---\n";
    for (size_t i = 0; i < game.moves.size(); ++i) {
        int r = game.moves[i].first, c = game.moves[i].second;
        replay[r][c] = i % 2 == 0 ? 1 : 2;
        out << "\n[" << i + 1 << "] " << (i % 2 == 0 ? "Human" : "AI") << " (" << r << ", " << c << ")\n";
        for (int row = 0; row < game.size; ++row) {
            for (int col = 0; col < game.size; ++col)
                out << (replay[row][col] == 1 ? 'X' : replay[row][col] == 2 ? 'O' : '.') << ' ';
            out << '\n';
        }
    }
    return out.str();
}

bool load_replay_locked(const string& text) {
    istringstream in(text);
    string magic, name;
    int size = 0, winner = 0;
    if (!(in >> magic >> size >> winner >> name) || magic != "GOMOKU_REPLAY_V1" ||
        size < kMinBoard || size > kMaxBoard || winner < 0 || winner > 2) return false;
    vector<pair<int, int>> loaded;
    int occupied[kMaxBoard][kMaxBoard]{};
    int r = 0, c = 0;
    while (in >> r >> c) {
        if (r < 0 || r >= size || c < 0 || c >= size || occupied[r][c]) return false;
        occupied[r][c] = 1;
        loaded.push_back({r, c});
        if (loaded.size() > static_cast<size_t>(size * size)) return false;
    }
    reset_locked();
    game.size = size;
    game.moves = move(loaded);
    for (size_t i = 0; i < game.moves.size(); ++i)
        game.board[game.moves[i].first][game.moves[i].second] = i % 2 == 0 ? 1 : 2;
    game.winner = winner;
    game.game_over = true;
    if (winner && !game.moves.empty()) {
        auto last = game.moves.back();
        gomoku::check_win_at(game.board, game.size, last.first, last.second,
                             game.moves.size() % 2 == 1 ? 1 : 2, &game.win_line);
    }
    compute_reviews_locked();
    game.review_mode = true;
    game.last_move = game.moves.empty() ? pair<int, int>{-1, -1} : game.moves.back();
    ++game.revision;
    return true;
}

int json_int(const string& body, const string& key, int fallback = -1) {
    string needle = "\"" + key + "\"";
    size_t pos = body.find(needle);
    if (pos == string::npos || (pos = body.find(':', pos + needle.size())) == string::npos) return fallback;
    try { return stoi(body.substr(pos + 1)); } catch (...) { return fallback; }
}

string json_string(const string& body, const string& key) {
    string needle = "\"" + key + "\"";
    size_t pos = body.find(needle);
    if (pos == string::npos || (pos = body.find(':', pos + needle.size())) == string::npos) return {};
    pos = body.find('"', pos + 1);
    if (pos == string::npos) return {};
    size_t end = body.find('"', pos + 1);
    return end == string::npos ? string{} : body.substr(pos + 1, end - pos - 1);
}

string reviews_json(const vector<MoveReview>& reviews) {
    ostringstream out;
    out << '[';
    for (size_t i = 0; i < reviews.size(); ++i) {
        if (i) out << ',';
        const auto& item = reviews[i];
        out << "{\"r\":" << item.r << ",\"c\":" << item.c << ",\"p\":" << item.p
            << ",\"winrate\":" << item.winrate << ",\"label\":\""
            << json_escape(item.label) << "\"}";
    }
    out << ']';
    return out.str();
}

int position_winner(const int board[kMaxBoard][kMaxBoard], int size,
                    const vector<gomoku::Move>& moves, gomoku::WinLine* line = nullptr) {
    for (int i = static_cast<int>(moves.size()) - 1; i >= 0; --i) {
        const int player = i % 2 == 0 ? 1 : 2;
        gomoku::WinLine found;
        if (gomoku::check_win_at(board, size, moves[static_cast<size_t>(i)].r,
                                 moves[static_cast<size_t>(i)].c, player, &found)) {
            if (line) *line = found;
            return player;
        }
    }
    return 0;
}

string public_capabilities_json(int size) {
    ostringstream out;
    out << "{\"engines\":[";
    for (int i = 0; i < engine_count(); ++i) {
        if (i) out << ',';
        out << "{\"id\":" << i << ",\"name\":\""
            << json_escape(gomoku::engine_version_name(static_cast<gomoku::EngineVersion>(i)))
            << "\",\"available\":" << (engine_available_for_size(i, size) ? "true" : "false") << '}';
    }
    out << "],\"maxLevel\":" << kMaxLevel << '}';
    return out.str();
}

pair<int, string> public_heatmap_response(const string& body) {
    const int size = json_int(body, "size", kDefaultBoard);
    vector<gomoku::Move> moves;
    int board[kMaxBoard][kMaxBoard]{};
    if (size < kMinBoard || size > kMaxBoard ||
        !gomoku_public::parse_move_pairs(body, moves) ||
        !gomoku_public::rebuild_board(moves, size, board))
        return {400, "{\"error\":\"invalid browser state\"}"};
    ostringstream out;
    out << "{\"heatmap\":[";
    bool first = true;
    for (int r = 0; r < size; ++r) for (int c = 0; c < size; ++c) {
        if (board[r][c] != 0) continue;
        if (!first) out << ',';
        first = false;
        int score = min(255, gomoku::get_thr(board, size, r, c, 2) / 2 +
                             gomoku::get_thr(board, size, r, c, 1));
        out << '[' << r << ',' << c << ',' << score << ']';
    }
    out << "]}";
    return {200, out.str()};
}

pair<int, string> public_review_response(const string& body, int forced_size = 0) {
    const int size = forced_size > 0 ? forced_size : json_int(body, "size", kDefaultBoard);
    vector<gomoku::Move> moves;
    int board[kMaxBoard][kMaxBoard]{};
    if (size < kMinBoard || size > kMaxBoard ||
        !gomoku_public::parse_move_pairs(body, moves) || moves.empty() ||
        !gomoku_public::rebuild_board(moves, size, board))
        return {400, "{\"error\":\"invalid replay\"}"};
    gomoku::WinLine line;
    const int winner = position_winner(board, size, moves, &line);
    const bool game_over = winner != 0 || moves.size() == static_cast<size_t>(size * size);
    auto reviews = compute_reviews(moves, size);
    ostringstream out;
    out << "{\"winner\":" << winner << ",\"gameOver\":" << (game_over ? "true" : "false")
        << ",\"winLine\":" << gomoku_public::line_json(line)
        << ",\"reviews\":" << reviews_json(reviews) << '}';
    return {200, out.str()};
}

gomoku::Move choose_public_ai_move(int board[kMaxBoard][kMaxBoard], int size,
                                   const vector<gomoku::Move>& history, int engine, int level, bool strong_sangin = false, bool sangin_profile = false, gomoku::EnsembleStats* report = nullptr,
                                   const gomoku::SearchObserver& observer = {}) {
    atomic<bool> cancel{false};
    gomoku::OpponentStyle style = gomoku::analyze_opponent_style(size, history, 1);
    gomoku::Move last_ai = gomoku_public::last_for(history, 2);
    gomoku::Move move{-1, -1};
    if(sangin_profile&&!strong_sangin) {
        string error;
        auto config=gomoku::sangin_config(ai_threads);
        config.observer=observer;
        config.stable_ms=3000;
        const filesystem::path live=".run/rapfi-live/runtime/pbrain-rapfi";
        if(observer && config.primary_program.empty() && filesystem::is_regular_file(live))
            config.primary_program=live;
        const auto reply=gomoku::sangin_engine().choose(board,size,history,2,
            engine_runtime_root,config,error,&cancel);
        if(!error.empty())cerr<<"[sangin] "<<error<<'\n';
        if(report)*report=reply;
        return reply.move;
    }
    if (strong_sangin || engine == static_cast<int>(gomoku::EngineVersion::CurrentV3)) {
        string error;
        move = gomoku::choose_strong_move(
            board, size, history, 2, level, sangin_profile?std::min(18,ai_threads>0?ai_threads:18):ai_threads, engine_runtime_root, error, &cancel,
            gomoku::EngineVersion::CurrentV3,report);
    } else if (engine >= static_cast<int>(gomoku::EngineVersion::CarbonClassic)) {
        string error;
        gomoku::ExternalEngineRequest request;
        request.version = static_cast<gomoku::EngineVersion>(engine);
        request.moves = history;
        request.threads = max(1,ai_threads);
        request.player = 2;
        request.level = level;

        request.board_size = size;
        request.program = gomoku::external_runtime_path(engine_runtime_root, request.version);
        request.cancel = &cancel;
        for (int attempt = 0; attempt < 2; ++attempt) {
            move = gomoku::run_external_engine(request, error);
            if (gomoku::is_legal_move(board, size, 2, move)) break;
        }
    } else {
        move = gomoku::choose_versioned_move(
            board, size, 2, level, static_cast<gomoku::EngineVersion>(engine),
            &style, ai_threads, last_ai, &cancel);
    }
    if (!gomoku::is_legal_move(board, size, 2, move))
        move = gomoku::choose_ai_move(board, size, 2, max(2, min(level, kAiDepth)),
                                      &style, ai_threads, last_ai, &cancel);
    if (!gomoku::is_legal_move(board, size, 2, move)) move = gomoku::first_legal_move(board, size, 2);
    return move;
}

// Only the latest game to receive a legal human move owns the public feed.
struct SanginFeed {
    mutex guard;
    unsigned long long revision=0;
    vector<gomoku::Move> history;
    vector<double> rates;
    string snapshot="{}";
    string owner;

    bool finished=false,searching=false,tracked=false;
    void heartbeat(const string& token) {
        lock_guard<mutex> lock(guard);
        if(!finished && !token.empty() && owner==token) {
            tracked=true;
            gomoku::InferenceSlot::pauseTraining(searching?60:15);
        }
    }
    SanginTrace trace;

    void event(unsigned long long expected,const string& line) {
        lock_guard<mutex> lock(guard);
        if(!searching || expected!=revision)return;
        trace.accept(line);
        if(trace.winRate>=0 && !rates.empty())rates.back()=trace.blackPercent(2);
    }
    string broadcast() {
        lock_guard<mutex> lock(guard);
        // The training pause can expire independently of the displayed game.
        if(history.empty())return {};
        ostringstream out;
        out<<snapshot.substr(0,snapshot.size()-1)<<",\"revision\":"<<revision;
        writeBroadcastRates(out,rates);
        if(searching){out<<",\"search\":";trace.write(out);}
        out<<'}';
        return out.str();
    }

    bool clear(const string& token, bool new_game) {
        lock_guard<mutex> lock(guard);
        if(history.empty()) return true;
        // Older tabs have no token. An explicit new game can retire a completed
        // broadcast, but cannot interrupt a different live game.
        if((token.empty() || token!=owner) && !(new_game && finished)) return false;
        // Leaving the page releases the engine, but keeps the board on air.
        if(!new_game) {
            tracked=false;
            gomoku::InferenceSlot::pauseTraining(0);
            return false;
        }
        ++revision; // Discard any reply still being calculated.
        gomoku::InferenceSlot::pauseTraining(0);
        searching=false;tracked=false;trace={};
        history.clear();
        rates.clear();
        owner.clear();
        snapshot="{}";
        finished=false;
        return true;
    }

    unsigned long long publish(const string& token,const vector<gomoku::Move>& moves,int winner,
                               bool thinking,unsigned long long expected=0) {
        lock_guard<mutex> lock(guard);
        if(expected && expected!=revision) return 0;
        // A searched line remains applicable after White plays its first
        // move. A book correction to another square must not inherit it.
        double rate=-1;
        if(winner)rate=winner==1?100:0;
        else if(moves.size()==225)rate=50;
        else if(expected && moves.size()==history.size()+1 &&
                trace.evaluatedSquare==15*moves.back().r+moves.back().c)
            rate=trace.blackPercent(2);
        searching=thinking;
        trace={};
        if(owner!=token)tracked=false;
        owner=token;
        finished=winner!=0 || moves.size()==225;
        gomoku::InferenceSlot::pauseTraining(finished?0:searching?60:tracked?15:180);
        size_t same=0;
        while(same<history.size() && same<moves.size() &&
              history[same].r==moves[same].r && history[same].c==moves[same].c) ++same;
        rates.resize(same);
        rates.resize(moves.size(),-1);
        rates.back()=rate;
        history=moves;
        ostringstream out;
        out<<"{\"moves\":[";
        for(size_t i=0;i<moves.size();++i)
            out<<(i?",":"")<<'['<<moves[i].r<<','<<moves[i].c<<']';
        out<<"]";
        out<<",\"winner\":"<<winner<<",\"status\":\""
           <<(thinking?"백 계산 중":moves.size()==225?"무승부":"흑 차례")<<"\"}";
        snapshot=out.str();
        return ++revision;
    }
} sangin_feed;

pair<int, string> public_move_response(const string& body, bool sangin = false) {
    const int size = sangin ? 15 : json_int(body, "size", kDefaultBoard);
    const int engine = sangin ? static_cast<int>(gomoku::EngineVersion::Rapfi2025) :
                                json_int(body, "engine", static_cast<int>(gomoku::EngineVersion::CurrentV3));
    const int level = sangin ? 5 : json_int(body, "level", kAiDepth);
    const int row = json_int(body, "r"), col = json_int(body, "c");
    vector<gomoku::Move> moves;
    int board[kMaxBoard][kMaxBoard]{};
    if (size < kMinBoard || size > kMaxBoard || level < 1 || level > kMaxLevel ||
        !engine_available_for_size(engine, size) || !gomoku_public::parse_move_pairs(body, moves) ||
        moves.size() % 2 != 0 || !gomoku_public::rebuild_board(moves, size, board) ||
        position_winner(board, size, moves) != 0 || row < 0 || row >= size || col < 0 || col >= size ||
        board[row][col] != 0)
        return {400, "{\"error\":\"illegal move\"}"};
    if (gomoku::is_forbidden_move(board, size, row, col))
        return {400, "{\"error\":\"forbidden move\"}"};

    board[row][col] = 1;
    moves.push_back({row, col});
    gomoku::WinLine line;
    int winner = 0;
    const string token=sangin?json_string(body,"liveToken"):"";
    double humanRate=sangin?black_winrate(board,size,2):0;
    gomoku::Move ai_move{-1, -1};
    if (gomoku::check_win_at(board, size, row, col, 1, &line)) winner = 1;
    else if (moves.size() < static_cast<size_t>(size * size)) {
        auto revision=sangin?sangin_feed.publish(token,moves,0,true):0;
        gomoku::InferenceSlot slot;
        gomoku::EnsembleStats report;
        gomoku::SearchObserver observer;
        if(sangin)observer=[revision](const string& line){sangin_feed.event(revision,line);};
        ai_move = choose_public_ai_move(board, size, moves, engine, level, sangin && sangin_candidate,
                                        sangin, sangin ? &report : nullptr,observer);
        if(sangin && !report.local_proved_win && report.source!=gomoku::EnsembleSource::LocalTactics &&
           report.source!=gomoku::EnsembleSource::LocalEndgame)
            ai_move=sangin_learning::book().correct(board,ai_move);
        if(sangin&&!gomoku::is_legal_move(board,size,2,ai_move)) {
            sangin_feed.publish(token,moves,0,false,revision);
            return {503,"{\"error\":\"AI is busy; please retry\"}"};
        }
        if (gomoku::is_legal_move(board, size, 2, ai_move)) {
            board[ai_move.r][ai_move.c] = 2;
            moves.push_back(ai_move);
            if (gomoku::check_win_at(board, size, ai_move.r, ai_move.c, 2, &line)) winner = 2;
            if(sangin) sangin_feed.publish(token,moves,winner,false,revision);
        }
    }
    const bool game_over = winner != 0 || moves.size() == static_cast<size_t>(size * size);
    vector<MoveReview> reviews;
    if(sangin && ai_move.r<0) sangin_feed.publish(token,moves,winner,false);
    if(sangin && winner==1) sangin_learning::submit(moves);
    if (game_over) reviews = compute_reviews(moves, size);
    ostringstream out;
    out << "{";
    if(sangin) out << "\"rates\":[" << humanRate << "," << black_winrate(board,size,1) << "],";
    out << "\"aiMove\":";
    if (ai_move.r < 0) out << "null"; else out << '[' << ai_move.r << ',' << ai_move.c << ']';
    out << ",\"winner\":" << winner << ",\"gameOver\":" << (game_over ? "true" : "false")
        << ",\"winLine\":" << gomoku_public::line_json(line)
        << ",\"reviews\":" << reviews_json(reviews) << '}';
    return {200, out.str()};
}

struct Request { string method, path, body; };

bool read_request(Socket socket, Request& request) {
    string data;
    array<char, 8192> buffer{};
    size_t header_end = string::npos, content_length = 0;
    while (data.size() < kMaxRequest) {
        int got = recv(socket, buffer.data(), static_cast<int>(buffer.size()), 0);
        if (got <= 0) return false;
        data.append(buffer.data(), got);
        header_end = data.find("\r\n\r\n");
        if (header_end != string::npos) {
            string headers = data.substr(0, header_end);
            size_t at = headers.find("Content-Length:");
            if (at == string::npos) at = headers.find("content-length:");
            if (at != string::npos) {
                at = headers.find(':', at);
                try { content_length = stoul(headers.substr(at + 1)); } catch (...) { return false; }
            }
            if (content_length > kMaxRequest || data.size() - header_end - 4 < content_length) continue;
            break;
        }
    }
    if (header_end == string::npos) return false;
    istringstream first(data.substr(0, data.find("\r\n")));
    string version;
    if (!(first >> request.method >> request.path >> version)) return false;
    size_t query = request.path.find('?');
    if (query != string::npos) request.path.resize(query);
    request.body = data.substr(header_end + 4, content_length);
    return true;
}

void send_all(Socket socket, const string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        int count = send(socket, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (count <= 0) break;
        sent += static_cast<size_t>(count);
    }
}

void respond(Socket socket, int status, const string& type, const string& body,
             const string& extra = {}) {
    string reason = status == 200 ? "OK" : status == 204 ? "No Content" :
                    status == 301 ? "Moved Permanently" :
                    status == 400 ? "Bad Request" : status == 404 ? "Not Found" : "Error";
    ostringstream head;
    head << "HTTP/1.1 " << status << ' ' << reason << "\r\nContent-Type: " << type
         << "\r\nContent-Length: " << body.size()
         << "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
         << extra << "Connection: close\r\n\r\n";
    send_all(socket, head.str());
    send_all(socket, body);
}

string mime_type(const filesystem::path& path) {
    string ext = path.extension().string();
    if (ext == ".html") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js") return "text/javascript; charset=utf-8";
    if (ext == ".png") return "image/png";
    return "application/octet-stream";
}

bool serve_file_from(Socket socket, const filesystem::path& root, const string& path,
                     const string& origin) {
    string name = path == "/" ? "index.html" : path.substr(1);
    if (name.find("..") != string::npos || name.find('\\') != string::npos) return false;
    filesystem::path file = root / name;
    ifstream input(file, ios::binary);
    if (!input) return false;
    string body((istreambuf_iterator<char>(input)), istreambuf_iterator<char>());
    if (name == "index.html") {
        const string marker = "__GOMOKU_ORIGIN__";
        size_t at = 0;
        while ((at = body.find(marker, at)) != string::npos) {
            body.replace(at, marker.size(), origin);
            at += origin.size();
        }
        const string script_marker = "__GOMOKU_SCRIPT__";
        const bool sangin = root == sangin_web_root;
        if (sangin && sangin_candidate) {
            size_t label = body.find("Lumen 4 Gomoku · LEVEL 5");
            if (label != string::npos) body.insert(label + string("Lumen 4 Gomoku").size(), " + Alpha");
        }
        const string script_name = (public_mode || sangin) ? "public_app.js" : "app.js";
        while ((at = body.find(script_marker)) != string::npos)
            body.replace(at, script_marker.size(), script_name);
    }
    respond(socket, 200, mime_type(file), body);
    return true;
}

bool serve_file(Socket socket, const string& path) {
    return serve_file_from(socket, web_root, path, public_origin);
}

bool serve_sangin_file(Socket socket, const string& path) {
    string local_path = path.substr(string("/sangin").size());
    if (local_path.empty()) local_path = "/";
    if (local_path == "/og.png" || local_path == "/trace.js")
        return serve_file_from(socket, web_root, local_path, public_origin + "/sangin");
    return serve_file_from(socket, sangin_web_root, local_path, public_origin + "/sangin");
}

void save_named_file(const string& name, const string& body) {
    ofstream output(name, ios::binary);
    output << body;
}

void handle_connection(Socket socket) {
    struct ConnectionGuard {~ConnectionGuard(){--active_connections;}} connection_guard;
    Request request;
    if (!read_request(socket, request)) { close_socket(socket); return; }
    if (request.method == "GET" && request.path == "/sangin") {
        respond(socket, 301, "text/plain; charset=utf-8", "Redirecting\n", "Location: sangin/\r\n");
    } else if (request.method == "POST" && request.path == "/sangin/api/live/heartbeat") {
        sangin_feed.heartbeat(json_string(request.body,"liveToken"));
        respond(socket,200,"application/json; charset=utf-8","{}");
    } else if (request.method == "POST" && request.path == "/sangin/api/live/clear") {
        const bool cleared=sangin_feed.clear(json_string(request.body,"liveToken"),
                                              json_int(request.body,"newGame",0)==1);
        respond(socket,200,"application/json; charset=utf-8",
                cleared?R"({"cleared":true})":R"({"cleared":false})");
    } else if (request.method == "GET" && request.path == "/sangin/api/broadcast") {
        string data=sangin_feed.broadcast();
        if(data.empty())data=sangin_learning::rematches().status();
        if(data==R"({"phase":"idle"})") {
            const filesystem::path path="match_webui/alpha-training.json";
            error_code ec;
            auto stamp=filesystem::last_write_time(path,ec);
            if(!ec && filesystem::file_time_type::clock::now()-stamp<chrono::seconds(45)){
                string alpha;
                if(getline(ifstream(path),alpha) && alpha.rfind(R"({"phase":"playing",)",0)==0)
                    data=move(alpha);
            }
        }
        respond(socket,200,"application/json; charset=utf-8",data);
    } else if (request.method == "GET" && request.path == "/sangin/api/live") {
        string snapshot;
        {lock_guard<mutex> lock(sangin_feed.guard);
            snapshot=sangin_feed.snapshot;
            if(!sangin_feed.history.empty()){
                ostringstream out;out<<snapshot.substr(0,snapshot.size()-1);
                writeBroadcastRates(out,sangin_feed.rates);
                snapshot=out.str()+"}";
            }}
        respond(socket,200,"application/json; charset=utf-8",snapshot);
    } else if (request.method == "POST" && request.path == "/sangin/api/public/capabilities") {
        const int rapfi = static_cast<int>(gomoku::EngineVersion::Rapfi2025);
        ostringstream out;
        out << "{\"engines\":[{\"id\":" << rapfi << ",\"name\":\"Lumen 4 Gomoku\",\"available\":"
            << (engine_available_for_size(rapfi, 15) ? "true" : "false")
            << "}],\"maxLevel\":5}";
        respond(socket, 200, "application/json; charset=utf-8", out.str());
    } else if (request.method == "POST" && request.path == "/sangin/api/public/move") {
        auto result = public_move_response(request.body, true);
        respond(socket, result.first, "application/json; charset=utf-8", result.second);
    } else if (request.method == "POST" && request.path == "/sangin/api/public/review") {
        auto result = public_review_response(request.body, 15);
        respond(socket, result.first, "application/json; charset=utf-8", result.second);
    } else if (request.path.rfind("/sangin/api/", 0) == 0) {
        respond(socket, 404, "application/json; charset=utf-8", "{\"error\":\"unsupported Sangin API\"}");
    } else if (public_mode && request.method == "POST" && request.path == "/api/public/capabilities") {
        int size = json_int(request.body, "size", kDefaultBoard);
        if (size < kMinBoard || size > kMaxBoard) size = kDefaultBoard;
        respond(socket, 200, "application/json; charset=utf-8", public_capabilities_json(size));
    } else if (public_mode && request.method == "POST" && request.path == "/api/public/move") {
        auto result = public_move_response(request.body);
        respond(socket, result.first, "application/json; charset=utf-8", result.second);
    } else if (public_mode && request.method == "POST" && request.path == "/api/public/heatmap") {
        auto result = public_heatmap_response(request.body);
        respond(socket, result.first, "application/json; charset=utf-8", result.second);
    } else if (public_mode && request.method == "POST" && request.path == "/api/public/review") {
        auto result = public_review_response(request.body);
        respond(socket, result.first, "application/json; charset=utf-8", result.second);
    } else if (public_mode && request.path.rfind("/api/", 0) == 0) {
        respond(socket, 404, "application/json; charset=utf-8", "{\"error\":\"public mode is browser-local\"}");
    } else if (request.method == "GET" && request.path == "/api/state") {
        lock_guard<mutex> guard(game.lock);
        respond(socket, 200, "application/json; charset=utf-8", state_json_locked());
    } else if (request.method == "POST" && request.path == "/api/move") {
        int r = json_int(request.body, "r"), c = json_int(request.body, "c");
        lock_guard<mutex> guard(game.lock);
        if (game.ai_thinking || game.review_mode || game.game_over || r < 0 || r >= game.size ||
            c < 0 || c >= game.size || game.board[r][c] != 0) {
            respond(socket, 400, "application/json", "{\"error\":\"illegal move\"}");
        } else if (gomoku::is_forbidden_move(game.board, game.size, r, c)) {
            game.forbidden = {r, c};
            game.forbidden_at = chrono::steady_clock::now();
            ++game.revision;
            respond(socket, 400, "application/json", "{\"error\":\"forbidden move\"}");
        } else {
            game.forbidden = {-1, -1};
            game.board[r][c] = 1;
            game.moves.push_back({r, c});
            game.last_move = {r, c};
            gomoku::WinLine line;
            if (gomoku::check_win_at(game.board, game.size, r, c, 1, &line)) {
                game.game_over = true;
                game.winner = 1;
                game.win_line = line;
                compute_reviews_locked();
                game.review_mode = true;
            } else if (board_full_locked()) {
                game.game_over = true;
                game.winner = 0;
                compute_reviews_locked();
                game.review_mode = true;
            } else {
                start_ai_locked();
            }
            ++game.revision;
            respond(socket, 200, "application/json", state_json_locked());
        }
    } else if (request.method == "POST" && request.path == "/api/action") {
        string action = json_string(request.body, "action");
        lock_guard<mutex> guard(game.lock);
        bool valid = true;
        if (action == "new") reset_locked();
        else if (action == "undo") {
            if (!game.moves.empty() && !game.game_over) {
                cancel_pending_ai_locked();
                int count = min<int>(2, game.moves.size());
                while (count--) {
                    auto move = game.moves.back(); game.moves.pop_back();
                    game.board[move.first][move.second] = 0;
                }
                game.last_move = game.moves.empty() ? pair<int, int>{-1, -1} : game.moves.back();
                ++game.revision;
            }
        } else if (action == "heat") { game.heat = !game.heat; ++game.revision; }
        else if (action == "size") {
            if (game.moves.empty()) {
                game.size = game.size == 15 ? 19 : game.size == 19 ? 13 : 15;
                reset_locked();
                if (!engine_available(game.engine))
                    game.engine = static_cast<int>(gomoku::EngineVersion::CurrentV3);
            }
        } else if (action == "prev") game.review_ply = max(0, game.review_ply - 1);
        else if (action == "next") game.review_ply = min<int>(game.moves.size(), game.review_ply + 1);
        else if (action == "end") game.review_ply = static_cast<int>(game.moves.size());
        else valid = false;
        if (action == "prev" || action == "next" || action == "end") ++game.revision;
        respond(socket, valid ? 200 : 400, "application/json", valid ? state_json_locked() : "{\"error\":\"unknown action\"}");
    } else if (request.method == "POST" && request.path == "/api/config") {
        lock_guard<mutex> guard(game.lock);
        int engine = json_int(request.body, "engine", game.engine);
        int level = json_int(request.body, "level", game.level);
        if (!engine_available(engine) || level < 1 || level > kMaxLevel) {
            respond(socket, 400, "application/json", "{\"error\":\"invalid AI settings\"}");
        } else {
            bool restart = game.ai_thinking && !game.game_over && !game.review_mode;
            cancel_pending_ai_locked();
            game.engine = engine;
            game.level = level;
            // A mid-search switch re-asks the newly selected engine at once;
            // otherwise the choice simply applies from the next AI turn.
            if (restart) start_ai_locked();
            ++game.revision;
            respond(socket, 200, "application/json", state_json_locked());
        }
    } else if (request.method == "GET" && request.path == "/api/log") {
        lock_guard<mutex> guard(game.lock);
        string body = log_locked();
        save_named_file("gomoku_log.txt", body);
        respond(socket, 200, "text/plain; charset=utf-8", body,
                "Content-Disposition: attachment; filename=gomoku_log.txt\r\n");
    } else if (request.method == "GET" && request.path == "/api/replay") {
        lock_guard<mutex> guard(game.lock);
        string body = replay_locked();
        save_named_file("gomoku_replay.txt", body);
        respond(socket, 200, "text/plain; charset=utf-8", body,
                "Content-Disposition: attachment; filename=gomoku_replay.txt\r\n");
    } else if (request.method == "POST" && request.path == "/api/load") {
        lock_guard<mutex> guard(game.lock);
        if (!load_replay_locked(request.body)) respond(socket, 400, "application/json", "{\"error\":\"invalid replay\"}");
        else {
            save_named_file("gomoku_replay.txt", request.body);
            respond(socket, 200, "application/json", state_json_locked());
        }
    } else if (request.method == "POST" && request.path == "/api/quit") {
        respond(socket, 200, "application/json", "{\"ok\":true}");
        {
            lock_guard<mutex> guard(game.lock);
            cancel_pending_ai_locked();
        }
        running = false;
#ifdef _WIN32
        shutdown(listener_socket, SD_BOTH);
#else
        shutdown(listener_socket, SHUT_RDWR);
#endif
    } else if (request.method == "GET" && request.path.rfind("/sangin/", 0) == 0 &&
               serve_sangin_file(socket, request.path)) {
        // Sangin is routed by this process, not by a separate Apache rule.
    } else if (request.method == "GET" && serve_file(socket, request.path)) {
        // Served above.
    } else {
        respond(socket, 404, "text/plain; charset=utf-8", "Not found\n");
    }
    close_socket(socket);
}

void print_usage(const char* exe) {
    cerr << "Usage: " << exe << " [--host ADDRESS] [--port PORT] [--board SIZE] [-t THREADS]"
         << " [--public-url URL] [--public-mode]\n"
         << "       " << exe << " --help\n";
}

bool parse_args(int argc, char** argv, string& host, int& port) {
    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        if ((arg == "--host" || arg == "-H") && i + 1 < argc) host = argv[++i];
        else if ((arg == "--port" || arg == "-p") && i + 1 < argc) {
            try { port = stoi(argv[++i]); } catch (...) { return false; }
            if (port < 1 || port > 65535) return false;
        } else if ((arg == "--board" || arg == "-b") && i + 1 < argc) {
            try { game.size = stoi(argv[++i]); } catch (...) { return false; }
            if (game.size < kMinBoard || game.size > kMaxBoard) return false;
        } else if ((arg == "--threads" || arg == "-t") && i + 1 < argc) {
            try { ai_threads = stoi(argv[++i]); } catch (...) { return false; }
            if (ai_threads < 1 || ai_threads > gomoku::kMaxSearchThreads) return false;
        } else if (arg == "--public-url" && i + 1 < argc) {
            public_origin = argv[++i];
            while (public_origin.size() > 1 && public_origin.back() == '/') public_origin.pop_back();
        } else if (arg == "--sangin-candidate") {
            sangin_candidate = true;
        } else if (arg == "--public-mode") {
            public_mode = true;
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            exit(0);
        } else return false;
    }
    return true;
}

filesystem::path locate_web_root(const char* argv0) {
    vector<filesystem::path> candidates;
#ifdef GOMOKU_WEB_ROOT
    candidates.push_back(GOMOKU_WEB_ROOT);
#endif
    candidates.push_back(filesystem::current_path() / "webui");
    error_code ec;
    filesystem::path exe = filesystem::absolute(argv0, ec).parent_path();
    candidates.push_back(exe / "webui");
    candidates.push_back(exe / "../webui");
    for (const auto& path : candidates) if (filesystem::exists(path / "index.html")) return filesystem::canonical(path);
    return {};
}

filesystem::path locate_sangin_web_root(const char* argv0) {
    vector<filesystem::path> candidates;
#ifdef GOMOKU_SOURCE_ROOT
    candidates.push_back(filesystem::path(GOMOKU_SOURCE_ROOT) / "sangin_webui");
#endif
    error_code ec;
    filesystem::path exe = filesystem::absolute(argv0, ec).parent_path();
    candidates.push_back(filesystem::current_path() / "sangin_webui");
    candidates.push_back(exe / "sangin_webui");
    candidates.push_back(exe / "../sangin_webui");
    for (const auto& path : candidates)
        if (filesystem::exists(path / "index.html")) return filesystem::canonical(path);
    return {};
}

void locate_engine_runtime_root(const char* argv0) {
    filesystem::path adjacent = filesystem::absolute(argv0).parent_path() / "third_party" / "runtime";
    if (filesystem::exists(adjacent)) { engine_runtime_root = adjacent; return; }
    vector<filesystem::path> candidates;
#ifdef GOMOKU_SOURCE_ROOT
    candidates.push_back(filesystem::path(GOMOKU_SOURCE_ROOT) / "third_party" / "runtime");
#endif
    error_code ec;
    filesystem::path exe = filesystem::absolute(argv0, ec).parent_path();
    candidates.push_back(filesystem::current_path() / "third_party" / "runtime");
    candidates.push_back(exe / "third_party" / "runtime");
    candidates.push_back(exe / ".." / "third_party" / "runtime");
    for (const auto& path : candidates)
        if (filesystem::exists(path)) {
            engine_runtime_root = filesystem::canonical(path);
            return;
        }
}

} // namespace

#ifdef GOMOKU_SHARED_SERVER
int play_main(int argc, char** argv) {
#else
int main(int argc, char** argv) {
#endif
    string host = "127.0.0.1";
    int port = 8080;
    if (!parse_args(argc, argv, host, port)) {
        print_usage(argv[0]);
        return 2;
    }
    web_root = locate_web_root(argv[0]);
    sangin_web_root = locate_sangin_web_root(argv[0]);
    if (web_root.empty() || sangin_web_root.empty()) {
        cerr << "WebUI assets not found. Run from the project directory or rebuild with CMake.\n";
        return 1;
    }
    locate_engine_runtime_root(argv[0]);
    if(public_mode) sangin_learning::rematches().start(engine_runtime_root,ai_threads);
    if(!sangin_candidate)gomoku::prepare_sangin_gpu();
    for (int i = static_cast<int>(gomoku::EngineVersion::CarbonClassic); i < engine_count(); ++i) {
        filesystem::path runtime = gomoku::external_runtime_path(
            engine_runtime_root, static_cast<gomoku::EngineVersion>(i));
        cout << "External engine "
             << gomoku::engine_version_name(static_cast<gomoku::EngineVersion>(i)) << ": "
             << (filesystem::exists(runtime) ? runtime.string() : string("not found")) << '\n';
    }
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return 1;
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    addrinfo* addresses = nullptr;
    string port_text = to_string(port);
    int lookup = getaddrinfo(host == "*" ? nullptr : host.c_str(), port_text.c_str(), &hints, &addresses);
    if (lookup != 0) {
        cerr << "Cannot resolve host " << host << "\n";
        return 1;
    }
    for (addrinfo* address = addresses; address; address = address->ai_next) {
        listener_socket = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (listener_socket == kInvalidSocket) continue;
#ifndef _WIN32
        fcntl(listener_socket,F_SETFD,FD_CLOEXEC);
#endif
        int reuse = 1;
        setsockopt(listener_socket, SOL_SOCKET, SO_REUSEADDR,
                   reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        if (bind(listener_socket, address->ai_addr, static_cast<int>(address->ai_addrlen)) == 0 &&
            listen(listener_socket, 16) == 0) break;
        close_socket(listener_socket);
        listener_socket = kInvalidSocket;
    }
    freeaddrinfo(addresses);
    if (listener_socket == kInvalidSocket) {
        cerr << "Cannot listen on " << host << ':' << port << "\n";
        return 1;
    }
    cout << "Gomoku WebUI: http://" << (host == "0.0.0.0" || host == "*" ? "127.0.0.1" : host)
         << ':' << port << "\nPress Q in the WebUI or Ctrl+C to stop.\n";
    if (public_origin.empty()) {
        public_origin = "http://" + (host == "0.0.0.0" || host == "*" ? string("127.0.0.1") : host) +
                        ":" + to_string(port);
    }
    while (running) {
        Socket client = accept(listener_socket, nullptr, nullptr);
        if (client == kInvalidSocket) {
            if (!running) break;
            continue;
        }
        ++active_connections;
        thread(handle_connection, client).detach();
    }
    close_socket(listener_socket);
    while (active_ai_workers.load() > 0 || active_connections.load() > 0) this_thread::sleep_for(chrono::milliseconds(10));
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
