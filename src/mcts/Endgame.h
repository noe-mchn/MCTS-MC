#pragma once
#include "MCTS.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <random>
#include <stdexcept>
#include <vector>

namespace quoridor::detail
{
using Clock = std::chrono::steady_clock;

struct Endgame
{
    static constexpr int count=81*81*2;
    struct Entry
    {
        int value=0;
        int depth=0;
        bool seen=false;
    };

    std::vector<Entry> table;
    std::uint64_t horizontal=0, vertical=0;

    static int key(const GameState& s)
    {
        const auto square=[](Position p)
        {
            return p.y*9+p.x;
        };

        return (square(s.pawns[0])*81+square(s.pawns[1]))*2+s.turn;
    }

    bool build(const GameState& start, Clock::time_point limit)
    {
        std::vector<Entry> work(count);
        std::vector<int> remaining(count), queue;
        std::vector<std::vector<int>> parents(count);
        std::vector<GameState> states{start};
        work[key(start)].seen=true;
        for (std::size_t i=0; i<states.size(); ++i)
        {
            if ((i % 64) == 0 && Clock::now() >= limit)
            {
                return false;
            }

            const auto s=states[i];
            const int id=key(s);
            if (s.winner()>=0)
            {
                work[id].value=-1;
                queue.push_back(id);
                continue;
            }

            for (auto move:s.pawnMoves())
            {
                auto next=s;
                next.applyLegalMove(move);
                const int child=key(next);
                parents[child].push_back(id);
                ++remaining[id];
                if (!work[child].seen)
                {
                    work[child].seen=true;
                    states.push_back(next);
                }
            }
        }

        // La file traite les distances croissantes. Une seule reponse perdante
        // de l'autre suffit. Pour prouver une perte il faut epuiser les choix.
        for (std::size_t i=0; i<queue.size(); ++i)
        {
            if ((i % 64) == 0 && Clock::now() >= limit)
            {
                return false;
            }

            const int child=queue[i];
            for (int id:parents[child])
            {
                if (work[id].value)
                {
                    continue;
                }

                if (work[child].value<0 || --remaining[id]==0)
                {
                    work[id].value=-work[child].value;
                    work[id].depth=work[child].depth+1;
                    queue.push_back(id);
                }
            }
        }

        table.swap(work);
        horizontal=start.horizontal;
        vertical=start.vertical;
        return true;
    }

    // Choisir la victoire la plus rapide, sinon conserver un cycle possible
    // ou retarder la defaite. Les limites externes de l'arbitre sont inconnues.
    bool choose(const GameState& s, Clock::time_point limit, SearchResult& result)
    {
        if (table.empty() || horizontal != s.horizontal || vertical != s.vertical || !table[key(s)].seen)
        {
            if (!build(s, limit))
            {
                return false;
            }
        }

        const auto entry=table[key(s)];
        for (auto move:s.pawnMoves())
        {
            auto next=s;
            next.applyLegalMove(move);
            const auto child=table[key(next)];
            if (entry.value != -child.value || (entry.value && entry.depth != child.depth + 1))
            {
                continue;
            }

            result.move=move;
            result.provenWinner=entry.value==0 ? -1 : (entry.value>0 ? s.turn : 1-s.turn);
            result.exactEndgame=true;
            return true;
        }

        return false;
    }
};
}