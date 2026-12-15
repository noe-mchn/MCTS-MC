#include "mcts/MCTS.h"
#include "protocol/Protocol.h"
#include "mlp/ValueModel.h"
#include <cstdlib>
#include <memory>
#include <iostream>
#include <stdexcept>
#include <string>


int main(int argc, char* argv[])
{
    using namespace quoridor;
    try
    {
        // Le choix est fixe pour toute la partie : les valeurs conservees dans
        // l'arbre doivent toujours provenir du meme evaluateur.
        std::string modelPath;
#ifdef _MSC_VER
        char* environmentPath = nullptr;
        std::size_t environmentSize = 0;
        if (_dupenv_s(&environmentPath, &environmentSize, "QUORIDOR_MODEL") != 0)
        {
            throw std::runtime_error("Cannot read QUORIDOR_MODEL");
        }

        const std::unique_ptr<char, decltype(&std::free)> environmentOwner(environmentPath, &std::free);
        if (environmentPath)
        {
            modelPath = environmentPath;
        }
#else
        if (const char* path = std::getenv("QUORIDOR_MODEL"))
        {
            modelPath = path;
        }
#endif
        if (argc == 2 && std::string(argv[1]) == "--help")
        {
            std::cout << "MonIA [--model directory | --heuristic]\n"
                         "Default: QUORIDOR_MODEL if set, otherwise distance heuristic.\n";
            return 0;
        }

        if (argc == 2 && std::string(argv[1]) == "--heuristic")
        {
            modelPath.clear();
        }

        else if (argc == 3 && std::string(argv[1]) == "--model" && argv[2][0])
        {
            modelPath = argv[2];
        }

        else if (argc != 1)
        {
            throw std::invalid_argument("Usage: MonIA [--model directory | --heuristic]");
        }

        Evaluator evaluator = distanceEvaluation;
        if (!modelPath.empty())
        {
            // Aucun apprentissage pendant la recherche. Predict est const et ses
            // buffers sont locaux ; tous les threads peuvent lire les memes poids.
            auto model = std::make_shared<const ValueModel>(ValueModel::load(modelPath));
            evaluator = [model](const GameState& position) { return model->evaluate(position); };
            std::cerr << "Evaluator: MLP (" << modelPath << ")\n";
        }

        else std::cerr << "Evaluator: distance heuristic\n";
        GameState state;
        SearchOptions options;
        // Une instance par partie garde les statistiques entre nos decisions.
        // advance() suit chaque coup reel, y compris les reponses de l'adversaire.
        MCTS engine(evaluator);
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
                // Le coup externe a ete valide par play() avant de toucher au cache.
                engine.advance(command.move, state);
            }

            if (started && state.turn == me && state.winner() < 0)
            {
                const auto result = engine.search(state, options);
                // search() rend un coup legal pour cet etat : pas de second BFS en Release.
                state.applyLegalMove(result.move);
                std::cout << formatMove(result.move) << std::endl;
                // Envoyer d'abord la reponse ; la promotion du cache ne retarde pas stdout.
                engine.advance(result.move, state);
                std::cerr << "MCTS iterations=" << result.iterations << " nodes=" << result.nodes
                          << " reusedNodes=" << result.reusedNodes << " reusedVisits=" << result.reusedVisits
                          << " reserveMs=" << result.reserveMs << " provenWinner=" << result.provenWinner
                          << " ms=" << result.elapsedMs << '\n';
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