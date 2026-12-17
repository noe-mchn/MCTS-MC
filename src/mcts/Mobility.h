#pragma once
#include "Simulation.h"
#include <utility>

namespace quoridor::detail
{
// Seulement a la racine. Ces preferences sont recalculees apres promotion
// d'un sous-arbre et restent en lecture seule pendant les simulations.
struct Mobility
{
    std::array<double,81> pawn{};
    std::array<double,128> wall{};

    static int index(Move m)
    {
        return m.type=='P' ? 9*m.y+m.x : (m.type=='V'?64:0)+8*m.y+m.x;
    }

    // Un saut droit ou diagonal couvre deux aretes. Seules les destinations
    // legales qui raccourcissent effectivement le trajet sont valorisees.
    static bool jump(Position from, Move m)
    {
        return std::abs(m.x-from.x)+std::abs(m.y-from.y)==2;
    }

    // Ne pas offrir gratuitement un raccourci adverse. Un pion voisin
    // derriere un mur ne permet pas de saut, donc consulter pawnMoves().
    static bool offersShortcut(const GameState& next,int distance)
    {
        const auto p=next.pawns[next.turn], q=next.pawns[1-next.turn];
        if (std::abs(p.x - q.x) + std::abs(p.y - q.y) != 1)
        {
            return false;
        }

        for (auto reply:next.pawnMoves())
        {
            if (!jump(p, reply))
            {
                continue;
            }

            auto after=next;
            after.applyLegalMove(reply);
            if (after.distanceToGoal(next.turn) + 1 < distance)
            {
                return true;
            }
        }

        return false;
    }

    // Le retour reste disponible si c'est la meilleure defense ou si la
    // nouvelle disposition des pions rend l'ancien chemin plus interessant.
    void prepare(const GameState& s,Position previous,Clock::time_point limit)
    {
        pawn.fill(0);
        wall.fill(0);
        if (Clock::now() >= limit)
        {
            return;
        }

        const int me=s.turn,other=1-me;
        const std::array<GoalPath,2> paths{s.goalPath(0),s.goalPath(1)};
        using Cost=std::pair<int,int>;
        Cost best{100,100},backDistance=best;
        int back=-1;
        const auto legal=s.pawnMoves();
        for (auto m:legal)
        {
            auto next=s;
            next.applyLegalMove(m);
            if (canFinish(next))
            {
                continue;
            }

            const int remaining=next.distanceToGoal(me);
            const int gain=paths[me].distance-remaining;
            const bool offered=offersShortcut(next,paths[other].distance);
            const Cost cost{remaining+static_cast<int>(offered),remaining};
            const int slot=index(m);
            if (Position{m.x,m.y}==previous)
            {
                back=slot;
                backDistance=cost;
            }

            else
            {
                best = std::min(best, cost);
            }

            if (jump(s.pawns[me], m))
            {
                pawn[slot] = 0.035 * std::max(0, gain - static_cast<int>(offered));
            }

            else if (offered)
            {
                pawn[slot] -= 0.055;
            }
        }

        if (back >= 0 && best < backDistance)
        {
            pawn[back] -= best.first < backDistance.first ? 0.10 : 0.025;
        }

        const int stock=s.wallsLeft[me], deficit=s.wallsLeft[other]-stock;
        if (!stock || (stock > 3 && deficit <= 0) || paths[other].distance <= 2)
        {
            return;
        }

        const double cost=0.035+0.02*std::clamp(deficit,0,3)+0.025*(stock<=3)+0.035*(stock==1);
        for (char type:{'H','V'})
        {
            for (int i=0;i<64;++i)
            {
                if (i%8==0 && Clock::now()>=limit)
                {
                    wall.fill(0);
                    return;
                }
                
                Move m{type,i%8,i/8};
                int gain=0;
                if (s.wallGain(m, paths, gain) && gain < 2)
                {
                    wall[index(m)] = gain <= 0 ? -cost : -cost * 0.5;
                }
            }
        }
    }

    double bias(Move m,std::uint64_t visits) const
    {
        const double value=m.type=='P' ? pawn[index(m)] : wall[index(m)];
        return value==0 ? 0 : value/std::sqrt(1.0+visits/512.0);
    }
};
}