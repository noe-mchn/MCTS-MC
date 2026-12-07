#include "Protocol.h"
#include <sstream>
#include <stdexcept>

namespace quoridor 
{

Command parseCommand(const std::string& line)
{
    std::istringstream input(line);
    std::string word, extra;
    input >> word;
    Command command{};
    if (word == "init")
    {
        command.kind = CommandKind::Init;
        if (!(input >> command.cores >> command.budgetMs) || command.cores < 1 || command.cores > 255 || command.budgetMs < 1)
        {
            throw std::invalid_argument("Invalid init");
        }
    }
    
    else if (word == "start")
    {
        command.kind = CommandKind::Start;
        if (!(input >> command.player) || command.player < 0 || command.player > 1)
        {
            throw std::invalid_argument("Invalid start");
        }
    }
    
    else if (word == "move")
    {
        command.kind = CommandKind::OpponentMove;
        if (!(input >> command.move.type >> command.move.x >> command.move.y))
        {
            throw std::invalid_argument("Invalid move format");
        }

        const int limit = command.move.type == 'P' ? 8 : 7;
        if ((command.move.type != 'P' && command.move.type != 'H' && command.move.type != 'V') || command.move.x < 0 || command.move.x > limit || command.move.y < 0 || command.move.y > limit)
        {
            throw std::invalid_argument("Invalid move coordinates/type");
        }
    }
    
    else
    {
        throw std::invalid_argument("Unknown command");
    }

    if (input >> extra)
    {
        throw std::invalid_argument("Unexpected trailing text");
    }

    return command;
}

std::string formatMove(Move move)
{
    return std::string(1, move.type) + " " + std::to_string(move.x) + " " + std::to_string(move.y);
}

}