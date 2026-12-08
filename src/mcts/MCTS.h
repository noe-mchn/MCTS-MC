#pragma once
#include "game/GameState.h"
#include <cstddef>
#include <cstdint>
#include <functional>

namespace quoridor
{

struct SearchOptions
{
    int budgetMs = 1000;
	int Cores = 1;
    int maxIterations = 100000;
    int rolloutPlies = 8;
    int maxDepth = 80;
    std::size_t maxNodes = 20000;
    double exploration = 1.4142135623730951;
    std::uint32_t seed = 42;
};

struct SearchResult
{
    Move move;
    int iterations = 0;
    std::size_t nodes = 0;
    double elapsedMs = 0;
};

using Evaluator = std::function<double(const GameState&)>;
double distanceEvaluation(const GameState& state);
SearchResult search(const GameState& state, const SearchOptions& options = {}, const Evaluator& evaluator = distanceEvaluation);
}