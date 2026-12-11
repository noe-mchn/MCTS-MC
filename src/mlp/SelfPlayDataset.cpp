#include "ValueDataset.h"
#include "ValueModel.h"
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace quoridor
{
// Format compact et rejouable : game ID winner nombre_de_coups puis type x y.
// La validation par play() empeche d'apprendre sur un journal corrompu.
ValueDataset loadSelfPlayDataset(const std::filesystem::path& path)
{
    std::ifstream input(path);
    std::string line;
    if (!std::getline(input, line) || line != "QUORIDOR_SELFPLAY_V1")
    {
        throw std::runtime_error("Expected QUORIDOR_SELFPLAY_V1");
    }

    ValueDataset result;
    std::set<std::string> ids, trajectories;
    std::size_t row=1;
    while (std::getline(input,line))
    {
        ++row;
        if (line.empty())
        {
            continue;
        }

        try
        {
            std::istringstream record(line);
            std::string tag, id, extra;
            int winner=-1, plies=0;
            if (!(record >> tag >> id >> winner >> plies) || tag != "game" || winner < 0 || winner>1 || plies < 1 || plies>10000 || !ids.insert(id).second)
            {
                throw std::runtime_error("Invalid game header");
            }

            GameState state;
            ValueGame game{id,{}};
            std::ostringstream signature;
            for (int ply=0; ply<plies; ++ply)
            {
                Move move;
                if (!(record >> move.type >> move.x >> move.y) || state.winner() >= 0)
                {
                    throw std::runtime_error("Truncated game or move after victory");
                }

                game.samples.push_back({fullValueFeatures(state),{state.turn==winner ? 1.0 : -1.0}});
                state.play(move);
                signature<<move.type<<','<<move.x<<','<<move.y<<';';
            }

            if ((record >> extra) || state.winner() != winner)
            {
                throw std::runtime_error("Final winner mismatch");
            }

            ++result.originalGames;
            result.originalRows+=game.samples.size();
            if (trajectories.insert(signature.str()).second)
            {
                result.games.push_back(std::move(game));
            }

            else
            {
                ++result.duplicateGames;
            }
        }

        catch (const std::exception& e)
        {
            throw std::runtime_error("Selfplay row "+std::to_string(row)+": "+e.what());
        }
    }

    if (!input.eof())
    {
        throw std::runtime_error("Selfplay read failed");
    }

    if (result.games.size() < 10)
    {
        throw std::runtime_error("Need at least 10 distinct completed games; generate more matches");
    }

    return result;
}
}