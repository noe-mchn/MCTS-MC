#include "GameState.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace quoridor 
{

namespace 
{

bool inside(Position position)
{
    return position.x >= 0 && position.x < 9 && position.y >= 0 && position.y < 9;
}

bool wallAt(const std::array<bool, 64>& walls, int x, int y)
{
    return x >= 0 && x < 8 && y >= 0 && y < 8 && walls[y * 8 + x];
}

constexpr std::array<Position, 4> directions{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

Position plus(Position a, Position b) 
{
    return {a.x + b.x, a.y + b.y};
}
}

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

bool GameState::connected(Position a, Position b) const
{
    if (!inside(a) || !inside(b) || std::abs(a.x - b.x) + std::abs(a.y - b.y) != 1)
    {
        return false;
    }

    if (a.x == b.x)
    {
        const int y = std::min(a.y, b.y);
        return !wallAt(horizontal, a.x, y) && !wallAt(horizontal, a.x-1, y);
    }

    const int x = std::min(a.x, b.x);
    return !wallAt(vertical, x, a.y) && !wallAt(vertical, x, a.y-1);
}

int GameState::distanceToGoal(int player) const
{
    if (player < 0 || player > 1 || !inside(pawns[player]))
    {
        throw std::invalid_argument("Invalid player/position");
    }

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

            nd = d + 1;
            queue[tail++] = next;
        }
    }

    return -1;
}

std::vector<Move> GameState::pawnMoves() const
{
    std::vector<Move> result;
    if (winner() >= 0)
    {
        return result;
    }

    const auto me = pawns[turn], other = pawns[1-turn];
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

        if (!(next == other))
        {
            append(next);
            continue;
        }

        const auto beyond = plus(other, dir);
        if (connected(other, beyond))
        {
            append(beyond);
            continue;
        }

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
    if (horizontal[index] || vertical[index])
    {
        return false;
    }

    if (m.type == 'H' && (wallAt(horizontal, m.x - 1, m.y) || wallAt(horizontal, m.x + 1, m.y)))
    {
        return false;
    }

    if (m.type == 'V' && (wallAt(vertical, m.x, m.y - 1) || wallAt(vertical, m.x, m.y + 1)))
    {
        return false;
    }

    GameState trial = *this;
    (m.type == 'H' ? trial.horizontal : trial.vertical)[index] = true;
    return trial.distanceToGoal(0) >= 0 && trial.distanceToGoal(1) >= 0;
}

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

    turn = 1-turn;
}
}