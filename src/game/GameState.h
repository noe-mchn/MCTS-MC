#pragma once
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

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

// Petite liste contigue sans allocation sur le tas. Seuls les count premiers
// elements sont actifs. Elle permet les boucles range-for et les algorithmes STL.
// Les bornes viennent des regles : au plus 8 deplacements et 128 ancrages de murs.
// Cette liste sert de tampon temporaire, pas de tableau de 136 coups par noeud.
template<std::size_t Capacity>
class MoveList
{
public:
    bool empty() const noexcept
    {
        return count == 0;
    }

    std::size_t size() const noexcept
    {
        return count;
    }

    Move* begin() noexcept
    {
        return values.data();
    }

    Move* end() noexcept
    {
        return values.data() + count;
    }

    const Move* begin() const noexcept
    {
        return values.data();
    }

    const Move* end() const noexcept
    {
        return values.data() + count;
    }

    const Move& operator[](std::size_t i) const
    {
        assert(i < count);
        return values[i];
    }

    const Move& front() const 
    {
        return (*this)[0];
    }

    void push_back(Move move)
    {
        // Une erreur de generation ne doit jamais provoquer une ecriture hors limites.
        if (count == Capacity)
        {
            throw std::length_error("MoveList capacity exceeded");
        }

        values[count++] = move;
    }

private:
    std::array<Move, Capacity> values;
    std::size_t count = 0;
};

using PawnMoveList = MoveList<8>;
using LegalMoveList = MoveList<136>;

// Ancrages qui couperaient au moins un passage d'un plus court chemin temoin.
// Un mur qui l'epargne laisse la distance inchangee, puisque ajouter un mur
// ne peut jamais raccourcir un chemin. Valable uniquement pour l'etat analyse.
struct GoalPath
{
    int distance = -1;
    std::uint64_t horizontal = 0, vertical = 0;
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
    // V a sa droite. Chaque mur couvre deux passages. Un bit par ancrage :
    // deux uint64_t occupent 16 octets au lieu de 128 bool. Les copies des
    // plateaux des noeuds et des rollouts deviennent ainsi plus petites.
    std::uint64_t horizontal = 0;
    std::uint64_t vertical = 0;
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
    GoalPath goalPath(int player) const;

    // Teste un mur et calcule son gain net pour le joueur au trait. Les deux
    // chemins doivent provenir de cet etat, indexes par joueur absolu.
    bool wallGain(Move wall, const std::array<GoalPath,2>& paths, int& gain) const;

    // Genere les deplacements legaux du joueur au trait, sauts et diagonales compris.
    PawnMoveList pawnMoves() const;

    // Ajoute aux deplacements les placements de murs legaux. Vide apres une victoire.
    LegalMoveList legalMoves() const;

    // Valide un coup sans modifier cet etat, y compris les chemins apres un mur.
    bool isLegal(Move move) const;

    // Valide, applique puis change le joueur au trait, meme apres un coup gagnant.
    // Leve une exception avant toute modification si le coup est illegal.
    void play(Move move);

    // Chemin rapide reserve aux coups deja valides POUR CET ETAT PRECIS.
    // En Debug, assert recontrole le contrat ; en Release aucun BFS n'est refait.
    // Ne jamais utiliser directement pour une commande recue de l'arbitre.
    void applyLegalMove(Move move);

    // Comparaison exacte, sans hash : permet de verifier la racine reutilisee.
    bool operator==(const GameState&) const = default;
private:
    int findPath(int player, GoalPath* path) const;
    bool availableAnchor(Move wall) const;
};

}