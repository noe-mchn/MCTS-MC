#pragma once
#include "Simulation.h"

namespace quoridor::detail
{

// Table directe privee a un travailleur et a un appel search(). Les poids
// restent fixes pendant cet appel. Ne jamais partager les visites ni les preuves.
class EvaluationCache
{
    struct Entry
    {
        GameState state;
        double value=0;
        bool occupied=false;
    };
    std::vector<Entry> entries;

    // Melangeur 64 bits. Les masques contiennent deja tous les ancrages.
    // Les collisions changent le taux de reutilisation, jamais la valeur rendue.
    static std::uint64_t mix(std::uint64_t x)
    {
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
        x=(x^(x>>27))*0x94d049bb133111ebULL;
        return x^(x>>31);
    }

    static std::uint64_t hash(const GameState& s)
    {
        const auto square=[](Position p)
        {
            return p.y*9+p.x;
        };

        const auto pieces=(((square(s.pawns[0])*81+square(s.pawns[1]))*11+ s.wallsLeft[0])*11+s.wallsLeft[1])*2+s.turn;
        return mix(s.horizontal)^std::rotl(mix(s.vertical),23)^mix(pieces);
    }

public:
    explicit EvaluationCache(bool enabled):entries(enabled ? 1024 : 0)
    {
    }

    // La verification du plateau complet distingue les collisions et les
    // positions de meme geometrie avec un stock ou un joueur different.
    double evaluate(const GameState& s,const Evaluator& evaluator,bool& hit)
    {
        hit=false;
        if (entries.empty() || s.winner() >= 0)
        {
            return valueForPlayerZero(s, evaluator);
        }

        auto& slot=entries[hash(s)&(entries.size()-1)];
        if (slot.occupied && slot.state==s)
        {
            hit=true;
            return slot.value;
        }

        const double value=valueForPlayerZero(s,evaluator);
        slot={s,value,true};
        return value;
    }
};
}