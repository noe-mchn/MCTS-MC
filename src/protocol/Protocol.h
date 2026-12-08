#pragma once
#include "game/GameState.h"
#include <string>

namespace quoridor
{

// Trois messages de l'arbitre : configuration, attribution du joueur, coup adverse.
enum class CommandKind
{
    Init,
    Start,
    OpponentMove
};

// Message decode. kind indique quels champs lire : cores/budgetMs pour Init,
// player pour Start, move pour OpponentMove ; les autres champs ne sont pas utiles.
struct Command
{
    CommandKind kind;
    int cores = 0;
    int budgetMs = 0;
    int player = -1;
    Move move;
};

// Convertit une ligne sans modifier le plateau. Rejette format/type/bornes invalides
// par std::invalid_argument. L'ordre des messages est controle dans main(),
// et la legalite du coup sur le plateau est controlee par GameState::play().
Command parseCommand(const std::string& line);
// Produit exactement "P x y", "H x y" ou "V x y" pour un coup deja valide.
// Pas de prefixe move ni de fin de ligne : l'appelant ecrit et vide stdout.
std::string formatMove(Move move);

}