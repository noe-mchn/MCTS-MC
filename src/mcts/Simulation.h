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
inline Move forwardMove(const GameState& state, const PawnMoveList& moves, Position previous = {-1,-1})
{
    if (moves.empty())
    {
        throw std::logic_error("No legal pawn move");
    }

    Move best = moves.front();
    int bestDistance = 100;
    for (auto move : moves)
    {
        auto next = state;
        next.applyLegalMove(move);
        const int distance = next.distanceToGoal(state.turn);
        if (distance < bestDistance || (distance == bestDistance && Position{best.x,best.y} == previous))
        {
            bestDistance = distance;
            best = move;
        }
    }

    return best;
}

using History = std::array<Position,2>;
inline void remember(History& history, const GameState& state, Move move)
{
    if (move.type == 'P')
    {
        history[state.turn] = state.pawns[state.turn];
    }

    else
    {
        history = { { { -1,-1 },{ -1,-1 } } };
    }
}

inline bool canFinish(const GameState& s)
{
    if (std::abs(s.pawns[s.turn].y - (s.turn ? 0 : 8)) > 2)
    {
        return false;
    }

    for (auto m : s.pawnMoves())
    {
        if (m.y == (s.turn ? 0 : 8))
        {
            return true;
        }
    }

    return false;
}

inline bool scarceWalls(const GameState& s)
{
    const int own=s.wallsLeft[s.turn], other=s.wallsLeft[1-s.turn];
    return own>0 && (own==1 || (own<=3 && other>own) || other>=own+3);
}

inline Move simulationMove(const GameState& s, Position previous, bool afterWall, std::mt19937& rng, Clock::time_point deadline, bool strategic, bool mobility=false)
{
    const auto pawns = s.pawnMoves();
    for (auto m : pawns)
    {
        if (m.y == (s.turn ? 0 : 8))
        {
            return m;
        }
    }

    const int other = 1-s.turn;
    const bool urgent = std::abs(s.pawns[other].y - (other ? 0 : 8)) <= 2;
    if (s.wallsLeft[s.turn] && (urgent || rng() % (afterWall ? 2 : 5) == 0))
    {
        const std::array<GoalPath,2> paths{s.goalPath(0),s.goalPath(1)};
        auto h = paths[other].horizontal, v = paths[other].vertical;
        const bool reserve=(strategic && s.wallsLeft[s.turn]<=2) || (mobility && scarceWalls(s));
        int best = urgent ? 0 : (reserve ? 2 : 1);
        Move wall;
        for (int i=0; i<6 && (h || v) && Clock::now()<deadline; ++i)
        {
            const int countH = std::popcount(h);
            int rank = static_cast<int>(rng() % (countH + std::popcount(v)));
            const bool horizontal = rank < countH;
            if (!horizontal)
            {
                rank -= countH;
            }

            auto& mask = horizontal ? h : v;
            auto bits = mask;
            while (rank-- > 0)
            {
                bits &= bits - 1;
            }

            const int bit = std::countr_zero(bits);
            mask &= ~(std::uint64_t{1} << bit);
            const Move candidate{horizontal ? 'H' : 'V',bit%8,bit/8};
            int gain;
            if (s.wallGain(candidate,paths,gain) && gain > best)
            {
                best = gain;
                wall = candidate;
            }
        }

        if (wall.type != 'P')
        {
            return wall;
        }
    }

    if (rng()%5 == 0)
    {
        const auto m = pawns[rng()%pawns.size()];
        if (Position{ m.x,m.y } != previous)
        {
            return m;
        }

    }

    return forwardMove(s,pawns,previous);
}

inline double valueForPlayerZero(const GameState& state, const Evaluator& eval)
{
    if (state.winner() >= 0)
    {
        return state.winner() == 0 ? 1.0 : -1.0;
    }

    const double value = eval(state);
    if (!std::isfinite(value))
    {
        throw std::runtime_error("Non-finite evaluator output");
    }

    return std::clamp(value, -1.0, 1.0) * (state.turn == 0 ? 1.0 : -1.0);
}
}