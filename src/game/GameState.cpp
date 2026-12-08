#include "GameState.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace quoridor 
{

namespace 
{

// Verifie les limites d'une case pour eviter tout acces hors du plateau.
bool inside(Position position)
{
    return position.x >= 0 && position.x < 9 && position.y >= 0 && position.y < 9;
}

// Lecture protegee d'un ancrage : hors de la grille 8x8, il n'y a pas de mur.
// Le court-circuit de && evite de lire walls avec un indice invalide ; cela permet
// a connected() de tester aussi un ancrage voisin x-1 ou y-1 sur les bords.
bool wallAt(const std::array<bool, 64>& walls, int x, int y)
{
    return x >= 0 && x < 8 && y >= 0 && y < 8 && walls[y * 8 + x];
}

// Les quatre voisins orthogonaux, communs au parcours des chemins et aux pions.
constexpr std::array<Position, 4> directions{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

// Ajoute un vecteur de direction a une position ; les limites sont verifiees ensuite.
Position plus(Position a, Position b) 
{
    return {a.x + b.x, a.y + b.y};
}
}

// Seule la ligne d'arrivee compte. Un etat issu de play() ne doit pas contenir
// deux gagnants : aucun coup n'est autorise une fois la partie terminee.
int GameState::winner() const
{
    if (pawns[0].y == 8)
    {
        return 0;
    }

    if (pawns[1].y == 0)
    {
        return 1;
    }

    return -1;
}

// Un passage existe si les cases sont voisines et aucun mur ne les separe.
// Les pions ne sont pas examines ici : pawnMoves() gere leurs interactions.
bool GameState::connected(Position a, Position b) const
{
    if (!inside(a) || !inside(b) || std::abs(a.x - b.x) + std::abs(a.y - b.y) != 1)
    {
        return false;
    }

    // Mouvement vertical : un mur horizontal peut bloquer le passage avec son
    // ancrage a la meme colonne ou une colonne a gauche (longueur de deux cases).
    if (a.x == b.x)
    {
        const int y = std::min(a.y, b.y);
        return !wallAt(horizontal, a.x, y) && !wallAt(horizontal, a.x-1, y);
    }

    // Mouvement horizontal : meme principe avec les deux ancrages verticaux possibles.
    // min() rend le resultat identique dans les deux sens de parcours.
    const int x = std::min(a.x, b.x);
    return !wallAt(vertical, x, a.y) && !wallAt(vertical, x, a.y-1);
}

// Parcours en largeur (BFS) : toutes les aretes valent un passage. La premiere
// case cible retiree de la file donne donc la plus petite distance. Les pions
// sont ignores pour verifier l'existence d'un chemin independamment des blocages temporaires.
int GameState::distanceToGoal(int player) const
{
    if (player < 0 || player > 1 || !inside(pawns[player]))
    {
        throw std::invalid_argument("Invalid player/position");
    }

    // 81 cases au maximum, chacune enfilee une seule fois : une file fixe suffit.
    // -1 marque une case non visitee ; head lit la file, tail ajoute a sa fin.
    std::array<int, 81> distance;
    distance.fill(-1);
    std::array<Position, 81> queue;
    int head = 0, tail = 0;
    queue[tail++] = pawns[player];
    distance[pawns[player].y * 9 + pawns[player].x] = 0;
    const int goal = player == 0 ? 8 : 0;

    while (head < tail)
    {
        const auto p = queue[head++];
        const int d = distance[p.y * 9 + p.x];
        if (p.y == goal)
        {
            return d;
        }

        for (auto dir : directions)
        {
            const auto next = plus(p, dir);
            if (!connected(p, next))
            {
                continue;
            }

            auto& nd = distance[next.y * 9 + next.x];
            if (nd >= 0)
            {
                continue;
            }

            // Marquer la case avant de l'enfiler evite que plusieurs voisins l'ajoutent encore.
            nd = d + 1;
            queue[tail++] = next;
        }
    }

    return -1;
}

// Examine les quatre directions depuis le pion au trait. Un adversaire adjacent
// se saute si la case derriere est accessible ; sinon on examine ses deux cotes.
std::vector<Move> GameState::pawnMoves() const
{
    std::vector<Move> result;
    if (winner() >= 0)
    {
        return result;
    }

    const auto me = pawns[turn], other = pawns[1-turn];
    // Evite de retourner deux fois le meme coup, afin de ne pas biaiser la recherche.
    const auto append = [&](Position p)
    {
        Move m{'P', p.x, p.y};
        if (std::find(result.begin(), result.end(), m) == result.end())
        {
            result.push_back(m);
        }
    };

    for (auto dir : directions)
    {
        const auto next = plus(me, dir);
        if (!connected(me, next))
        {
            continue;
        }

        // Voisin libre : deplacement normal d'une case, sans saut.
        if (!(next == other))
        {
            append(next);
            continue;
        }

        // Voisin occupe par l'adversaire : le saut droit est prioritaire sur les diagonales.
        const auto beyond = plus(other, dir);
        if (connected(other, beyond))
        {
            append(beyond);
            continue;
        }

        // Saut droit bloque par un mur ou le bord : tourner la direction de +/-90 degres
        // permet de tester les deux sorties laterales depuis le pion adverse.
        for (auto side : std::array<Position, 2>{{{-dir.y, dir.x}, {dir.y, -dir.x}}})
        {
            const auto diagonal = plus(other, side);
            if (connected(other, diagonal))
            {
                append(diagonal);
            }
        }
    }

    return result;
}

// Centralise la legalite pour les commandes externes et la generation du MCTS.
// Pour un pion, reutiliser pawnMoves() evite deux implementations des sauts.
bool GameState::isLegal(Move m) const 
{
    if (winner() >= 0)
    {
        return false;
    }

    if (m.type == 'P')
    {
        const auto moves = pawnMoves();
        return std::find(moves.begin(), moves.end(), m) != moves.end();
    }

    if ((m.type != 'H' && m.type != 'V') || m.x < 0 || m.x >= 8 || m.y < 0 || m.y >= 8 || wallsLeft[turn] <= 0)
    {
        return false;
    }

    const int index = m.y * 8 + m.x;
    // Au meme ancrage : un mur identique ferait doublon, l'autre orientation le croiserait.
    if (horizontal[index] || vertical[index])
    {
        return false;
    }

    // Deux murs de meme orientation decales d'une case le long de leur longueur
    // se chevauchent ; un decalage de deux cases est autorise.
    if (m.type == 'H' && (wallAt(horizontal, m.x - 1, m.y) || wallAt(horizontal, m.x + 1, m.y)))
    {
        return false;
    }

    if (m.type == 'V' && (wallAt(vertical, m.x, m.y - 1) || wallAt(vertical, m.x, m.y + 1)))
    {
        return false;
    }

    // Tester le mur sur une copie protege l'etat courant. Les deux joueurs doivent
    // conserver au moins un chemin ; cette regle interdit de fermer completement une zone.
    GameState trial = *this;
    (m.type == 'H' ? trial.horizontal : trial.vertical)[index] = true;
    return trial.distanceToGoal(0) >= 0 && trial.distanceToGoal(1) >= 0;
}

// Enumere les pions puis les 128 candidats murs (2 orientations x 8 x 8).
// Le filtrage isLegal() est complet, mais ses BFS representent un cout de recherche.
std::vector<Move> GameState::legalMoves() const
{
    auto result = pawnMoves();
    if (winner() >= 0 || wallsLeft[turn] <= 0)
    {
        return result;
    }

    for (char type : {'H', 'V'})
    {
        for (int y = 0; y < 8; ++y)
        {
            for (int x = 0; x < 8; ++x)
            {
                if (isLegal({ type, x, y }))
                {
                    result.push_back({ type, x, y });
                }
            }
        }
    }

    return result;
}

// Point d'entree sur pour modifier un etat : ne jamais accepter un coup externe
// sans validation. Dans cette version, meme un coup genere legalement est revalide.
void GameState::play(Move m)
{
    if (!isLegal(m))
    {
        throw std::invalid_argument("Illegal move");
    }

    if (m.type == 'P')
    {
        pawns[turn] = { m.x, m.y };
    }

    else
    {
        (m.type == 'H' ? horizontal : vertical)[m.y * 8 + m.x] = true;
        --wallsLeft[turn];
    }

    // Alterner le trait apres avoir consomme le mur ou deplace le pion du joueur courant.
    turn = 1-turn;
}
}