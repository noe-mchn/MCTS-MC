#include "Protocol.h"
#include <sstream>
#include <stdexcept>

namespace quoridor 
{

// Decode une ligne stdin selon la notice. istringstream accepte les espaces
// et fins de ligne residuelles ; les echantillons incomplets/inconvertibles
// font echouer l'extraction. Cette fonction ne connait ni le plateau ni le trait.
Command parseCommand(const std::string& line)
{
    std::istringstream input(line);
    std::string word, extra;
    input >> word;
    Command command{};
    // init nbCores budget : ressources annoncees par l'arbitre. Le budget est
    // exprime en millisecondes ; main() transmet cores au nombre de travailleurs MCTS.
    // Le stockage int impose aussi sa propre limite aux valeurs numeriques acceptees.
    if (word == "init")
    {
        command.kind = CommandKind::Init;
        if (!(input >> command.cores >> command.budgetMs) || command.cores < 1 || command.cores > 255 || command.budgetMs < 1)
        {
            throw std::invalid_argument("Invalid init");
        }
    }
    
    // start id : 0 joue en premier, 1 attend le premier coup adverse.
    // La decision de repondre est la responsabilite de main(), pas du parseur.
    else if (word == "start")
    {
        command.kind = CommandKind::Start;
        if (!(input >> command.player) || command.player < 0 || command.player > 1)
        {
            throw std::invalid_argument("Invalid start");
        }
    }
    
    // move type x y : notification du coup adverse, a appliquer ensuite au plateau.
    else if (word == "move")
    {
        command.kind = CommandKind::OpponentMove;
        if (!(input >> command.move.type >> command.move.x >> command.move.y))
        {
            throw std::invalid_argument("Invalid move format");
        }

        // P utilise les 9x9 cases ; H/V utilisent les 8x8 ancrages. Ces bornes
        // ne suffisent pas a valider un mur, un saut ou le stock de murs : voir GameState.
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

    // Refuser tout jeton supplementaire pour ne pas interpreter silencieusement
    // une commande tronquee, ambigue ou contenant des diagnostics.
    if (input >> extra)
    {
        throw std::invalid_argument("Unexpected trailing text");
    }

    return command;
}

// Serialise seulement le coup choisi. Les traces doivent passer sur stderr
// pour que l'arbitre ne les confonde pas avec une reponse. Aucune validation ici.
std::string formatMove(Move move)
{
    return std::string(1, move.type) + " " + std::to_string(move.x) + " " + std::to_string(move.y);
}

}