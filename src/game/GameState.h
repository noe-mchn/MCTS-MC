#pragma once
#include <array>
#include <vector>

namespace quoridor
{

// Case du plateau 9x9 : origine en haut a gauche, X vers la droite, Y vers le bas.
// L'egalite par defaut compare x et y ; elle sert notamment a reperer le pion adverse.
struct Position
{
    int x = 0, y = 0;
    bool operator==(const Position&) const = default;
};

// P deplace un pion ; H/V pose un mur horizontal/vertical.
// Pour P, x,y sont dans [0,8]. Pour H/V, ce sont des ancrages dans [0,7].
struct Move
{
    char type = 'P';
    int x = 0, y = 0;
    bool operator==(const Move&) const = default;
};

// Etat complet d'une position, sans historique des coups ni gestion des repetitions.
// Chaque noeud MCTS en conserve une copie pour explorer sans modifier la vraie partie.
// Les fonctions supposent un etat coherent (turn vaut 0 ou 1, pions et murs valides).
struct GameState
{
    // Le joueur 0 part du haut et vise y=8 ; le joueur 1 part du bas et vise y=0.
    std::array<Position, 2> pawns{{{4, 0}, {4, 8}}};
    std::array<int, 2> wallsLeft{{10, 10}};

    // Ancrage d'un mur : index = y*8+x. H commence sous la case (x,y),
    // V a sa droite. Chaque mur couvre deux passages. Ces tableaux sont inclus
    // directement dans GameState : ils n'allouent pas de memoire dynamique.
    std::array<bool, 64> horizontal{};
    std::array<bool, 64> vertical{};
    int turn = 0;

    // Renvoie 0 ou 1 si un joueur a atteint sa ligne cible, sinon -1. Ne gere pas les nulles.
    int winner() const;

    // Teste un passage entre deux cases orthogonalement voisines, en ignorant les pions.
    // Ce n'est pas une recherche de chemin complet ni un test de saut.
    bool connected(Position a, Position b) const;

    // Plus court chemin en nombre de passages jusqu'a la ligne cible, sans les pions.
    // Renvoie -1 si aucun chemin ; leve une exception pour un joueur/depart invalide.
    // Cette distance sert a verifier les murs et a guider l'IA, pas a predire exactement
    // le nombre de coups restants (les sauts et les futurs murs peuvent le changer).
    int distanceToGoal(int player) const;

    // Genere les deplacements legaux du joueur au trait, sauts et diagonales compris.
    std::vector<Move> pawnMoves() const;

    // Ajoute aux deplacements les placements de murs legaux. Vide apres une victoire.
    std::vector<Move> legalMoves() const;

    // Valide un coup sans modifier cet etat, y compris les chemins apres un mur.
    bool isLegal(Move move) const;

    // Valide, applique puis change le joueur au trait, meme apres un coup gagnant.
    // Leve une exception avant toute modification si le coup est illegal.
    void play(Move move);
};

}