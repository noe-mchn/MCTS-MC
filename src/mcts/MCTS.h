#pragma once
#include "game/GameState.h"
#include <cstddef>
#include <cstdint>
#include <functional>

namespace quoridor
{

// Limites et parametres d'une recherche. La premiere limite atteinte arrete
// l'operation concernee ; aucune de ces valeurs ne constitue une preuve de victoire.
struct SearchOptions
{
    // Budget demande par l'arbitre ; search() garde une petite marge pour rendre le coup.
    int budgetMs = 1000;

    // Nombre maximal de cycles selection/expansion/simulation/retropropagation.
    int maxIterations = 100000;

    // Nombre maximal de demi-coups simules apres la descente dans l'arbre.
    int rolloutPlies = 8;

    // Profondeur maximale de la descente ; la simulation courte s'ajoute ensuite.
    int maxDepth = 80;

    // Limite le nombre de noeuds crees, pas directement le nombre d'octets alloues.
    std::size_t maxNodes = 20000;

    // Coefficient UCT : augmenter sa valeur encourage les branches peu visitees.
    double exploration = 1.4142135623730951;

    // Graine des tirages ; reproductible a iterations fixes, pas necessairement a temps fixe.
    std::uint32_t seed = 42;
};

// Coup retenu et mesures de cette recherche ; ne contient pas l'arbre.
// Un gain immediat peut donner zero iteration et zero noeud.
struct SearchResult
{
    Move move;
    int iterations = 0;
    std::size_t nodes = 0;
    double elapsedMs = 0;
};

// Contrat : evaluer du point de vue du joueur AU TRAIT, idealement dans [-1,+1].
// Une valeur positive est favorable. Une heuristique ou un MLP entraine peut
// remplir ce role ; la recherche traite les positions terminales separement.
using Evaluator = std::function<double(const GameState&)>;

// Heuristique par defaut : avantage de distance et de stock de murs, comprime par tanh.
double distanceEvaluation(const GameState& state);

// MCTS UCT mono-thread, sans modifier initial, sur un plateau legal non terminal.
// Construit un nouvel arbre a chaque appel puis le libere au retour. Le resultat
// reste une estimation : il n'y a pas ici de statut de preuve MCTS-Solver.
// Leve une exception si les options sont invalides ou si l'evaluateur echoue.
SearchResult search(const GameState& state, const SearchOptions& options = {}, const Evaluator& evaluator = distanceEvaluation);
}