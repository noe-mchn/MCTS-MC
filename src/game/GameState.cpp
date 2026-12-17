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
// Le court-circuit de && evite un decalage invalide (negatif ou >=64) ; cela permet
// a connected() de tester aussi un ancrage voisin x-1 ou y-1 sur les bords.
bool wallAt(std::uint64_t walls, int x, int y)
{
    return x >= 0 && x < 8 && y >= 0 && y < 8 && (walls & (std::uint64_t{1} << (y * 8 + x))) != 0;
}

// Les quatre voisins orthogonaux, communs au parcours des chemins et aux pions.
constexpr std::array<Position, 4> directions{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

// Masques precalcules des deux ancrages pouvant bloquer chaque passage.
// Le BFS teste des milliers de passages : une lecture + un ET binaire evite
// deux calculs de decalage et leurs controles de bord a chaque voisin.
constexpr auto horizontalPassages = []
{
    std::array<std::uint64_t, 72> masks{}; // 8 lignes de passages, 9 colonnes
    for (int y = 0; y < 8; ++y)
    {
        for (int x = 0; x < 9; ++x)
        {
            if (x < 8)
            {
                masks[y * 9 + x] |= std::uint64_t{ 1 } << (y * 8 + x);
            }

            if (x > 0)
            {
                masks[y * 9 + x] |= std::uint64_t{ 1 } << (y * 8 + x - 1);
            }
        }
    }

    return masks;
}();

constexpr auto verticalPassages = []
{
    std::array<std::uint64_t, 72> masks{}; // 9 lignes, 8 colonnes de passages
    for (int y = 0; y < 9; ++y)
    {
        for (int x = 0; x < 8; ++x)
        {
            if (y < 8)
            {
                masks[y * 8 + x] |= std::uint64_t{ 1 } << (y * 8 + x);
            }

            if (y > 0)
            {
                masks[y * 8 + x] |= std::uint64_t{ 1 } << ((y - 1) * 8 + x);
            }
        }
    }

    return masks;
}();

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
        return (horizontal & horizontalPassages[y * 9 + a.x]) == 0;
    }

    // Mouvement horizontal : meme principe avec les deux ancrages verticaux possibles.
    // min() rend le resultat identique dans les deux sens de parcours.
    const int x = std::min(a.x, b.x);
    return (vertical & verticalPassages[a.y * 8 + x]) == 0;
}

// Parcours en largeur (BFS) : toutes les aretes valent un passage. La premiere
// case cible retiree de la file donne donc la plus petite distance. Les pions
// sont ignores pour verifier l'existence d'un chemin independamment des blocages temporaires.
int GameState::distanceToGoal(int player) const
{
    return findPath(player, nullptr);
}

GoalPath GameState::goalPath(int player) const
{
    GoalPath path;
    path.distance = findPath(player, &path);
    return path;
}

int GameState::findPath(int player, GoalPath* path) const
{
    std::array<std::uint8_t,81> parent;
    if (player < 0 || player > 1 || !inside(pawns[player]))
    {
        throw std::invalid_argument("Invalid player/position");
    }

    // 81 cases au maximum, chacune enfilee une seule fois : une file fixe suffit.
    // -1 marque une case non visitee ; head lit la file, tail ajoute a sa fin.
    std::array<std::int8_t,81> distance;
    distance.fill(-1);
    std::array<std::uint8_t,81> queue;
    int head=0, tail=0;
    const int first=pawns[player].y*9+pawns[player].x;
    queue[tail++]=static_cast<std::uint8_t>(first);
    distance[first]=0;
    const int goal=player==0 ? 8 : 0;
    while (head<tail)
    {
        const int id=queue[head++];
        const int d=distance[id];
        const int y=id/9, x=id%9;
        if (y==goal)
        {
            // Le BFS ordinaire n'a pas besoin de reconstruire la trajectoire.
            if (path)
            {
                int cell = id;
                while (distance[cell] > 0)
                {
                    const int previous = parent[cell];
                    const int low = std::min(cell,previous);
                    if (cell / 9 == previous / 9)
                    {
                        path->vertical |= verticalPassages[(low / 9) * 8 + low % 9];
                    }

                    else
                    {
                        path->horizontal |= horizontalPassages[low];
                    }

                    cell = previous;
                }
            }
            return d;
        }

        auto visit=[&](int next, std::uint64_t blocked)
        {
            if (distance[next] >= 0 || blocked)
            {
                return;
            }

            distance[next]=static_cast<std::int8_t>(d+1);
            if (path)
            {
                parent[next] = static_cast<std::uint8_t>(id);
            }

            queue[tail++]=static_cast<std::uint8_t>(next);
        };

        if (x < 8)
        {
            visit(id + 1, vertical & verticalPassages[y * 8 + x]);
        }

        if (x > 0)
        {
            visit(id - 1, vertical & verticalPassages[y * 8 + x - 1]);
        }

        if (y < 8)
        {
            visit(id + 9, horizontal & horizontalPassages[id]);
        }

        if (y > 0)
        {
            visit(id - 9, horizontal & horizontalPassages[id - 9]);
        }
    }

    return -1;
}

// Examine les quatre directions depuis le pion au trait. Un adversaire adjacent
// se saute si la case derriere est accessible ; sinon on examine ses deux cotes.
PawnMoveList GameState::pawnMoves() const
{
    PawnMoveList result;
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

    if (!availableAnchor(m))
    {
        return false;
    }

    GameState trial = *this;
    (m.type == 'H' ? trial.horizontal : trial.vertical) |= std::uint64_t{1} << (8*m.y+m.x);
    return trial.distanceToGoal(0) >= 0 && trial.distanceToGoal(1) >= 0;
}

// Geometrie commune au validateur complet et au classement des murs du MCTS.
bool GameState::availableAnchor(Move m) const
{
    if ((m.type != 'H' && m.type != 'V') || m.x < 0 || m.x >= 8 || m.y < 0 || m.y >= 8 || wallsLeft[turn] <= 0)
    {
        return false;
    }

    const int index = m.y * 8 + m.x;
    // Au meme ancrage : un mur identique ferait doublon, l'autre orientation le croiserait.
    const auto mask = std::uint64_t{1} << index;
    if (((horizontal | vertical) & mask) != 0)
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

    return true;
}

bool GameState::wallGain(Move m, const std::array<GoalPath,2>& paths, int& gain) const
{
    if (winner() >= 0 || !availableAnchor(m))
    {
        return false;
    }

    const auto mask = std::uint64_t{1} << (8*m.y+m.x);
    GameState trial = *this;
    (m.type == 'H' ? trial.horizontal : trial.vertical) |= mask;
    int added[2]{};
    for (int p=0; p<2; ++p)
    {
        const auto& path = paths[p];
        if (path.distance < 0)
        {
            return false;
        }

        if (((m.type == 'H' ? path.horizontal : path.vertical) & mask) == 0)
        {
            continue;
        }

        const int distance = trial.distanceToGoal(p);
        if (distance < 0)
        {
            return false;
        }

        added[p] = distance - path.distance;
    }

    gain = added[1-turn] - added[turn];
    return true;
}

// Enumere les pions puis les 128 candidats murs (2 orientations x 8 x 8).
// Le filtrage isLegal() est complet, mais ses BFS representent un cout de recherche.
LegalMoveList GameState::legalMoves() const
{
    LegalMoveList result;
    for (auto move : pawnMoves())
    {
        result.push_back(move);
    }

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
// sans validation. Les coups internes deja generes utilisent applyLegalMove().
void GameState::play(Move m)
{
    if (!isLegal(m))
    {
        throw std::invalid_argument("Illegal move");
    }

    applyLegalMove(m);
}

// L'appelant garantit la legalite. On conserve une verification complete en Debug
// pour detecter une erreur du MCTS, mais pas dans la boucle rapide Release.
void GameState::applyLegalMove(Move m)
{
    assert(isLegal(m));

    if (m.type == 'P')
    {
        pawns[turn] = { m.x, m.y };
    }

    else
    {
        (m.type == 'H' ? horizontal : vertical) |= std::uint64_t{1} << (m.y * 8 + m.x);
        --wallsLeft[turn];
    }

    // Alterner le trait apres avoir consomme le mur ou deplace le pion du joueur courant.
    turn = 1-turn;
}
}