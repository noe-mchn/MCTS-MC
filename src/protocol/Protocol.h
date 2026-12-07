#pragma once
#include "game/GameState.h"
#include <string>

namespace quoridor
{

enum class CommandKind
{
    Init,
    Start,
    OpponentMove
};

struct Command
{
    CommandKind kind;
    int cores = 0;
    int budgetMs = 0;
    int player = -1;
    Move move;
};

Command parseCommand(const std::string& line);
std::string formatMove(Move move);

}