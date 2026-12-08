#include "mcts/MCTS.h"
#include "protocol/Protocol.h"
#include <iostream>
#include <stdexcept>
#include <string>


//Éviter de vérifier deux fois un coup légal
//Réduire les allocations des listes de coups
//Compacter le plateau
//Réutiliser l’arbre entre les coups

int main()
{
    using namespace quoridor;
    try
    {
        GameState state;
        SearchOptions options;
        bool initialized = false, started = false;
        int me = -1;
        std::string line;
        while (std::getline(std::cin, line))
        {
            const auto command = parseCommand(line);
            if (command.kind == CommandKind::Init)
            {
                if (initialized)
                {
                    throw std::runtime_error("Duplicate init");
                }

                options.budgetMs = command.budgetMs;
				options.Cores = command.cores;
                initialized = true;
                continue;
            }

            if (!initialized)
            {
                throw std::runtime_error("Expected init");
            }

            if (command.kind == CommandKind::Start)
            {
                if (started)
                {
                    throw std::runtime_error("Duplicate start");
                }

                me = command.player;
                options.seed += static_cast<unsigned>(me);
                started = true;
            }
            
            else 
            {
                if (!started || state.turn == me || state.winner() >= 0)
                {
                    throw std::runtime_error("Unexpected opponent move");
                }

                state.play(command.move);
            }

            if (started && state.turn == me && state.winner() < 0)
            {
                const auto result = search(state, options);
                state.play(result.move);
                std::cout << formatMove(result.move) << std::endl;
                std::cerr << "MCTS iterations=" << result.iterations << " nodes=" << result.nodes << " ms=" << result.elapsedMs << '\n';
                ++options.seed;
            }
        }

        return 0;
    }
    
    catch (const std::exception& e)
    {
        std::cerr << "MonIA: " << e.what() << '\n';
        return 1;
    }
}