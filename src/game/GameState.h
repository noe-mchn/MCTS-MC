#pragma once
#include <array>
#include <vector>

namespace quoridor
{

struct Position
{
    int x = 0, y = 0;
    bool operator==(const Position&) const = default;
};

struct Move
{
    char type = 'P';
    int x = 0, y = 0;
    bool operator==(const Move&) const = default;
};

struct GameState
{
    std::array<Position, 2> pawns{{{4, 0}, {4, 8}}};
    std::array<int, 2> wallsLeft{{10, 10}};
    std::array<bool, 64> horizontal{};
    std::array<bool, 64> vertical{};
    int turn = 0;

    int winner() const;
    bool connected(Position a, Position b) const;
    int distanceToGoal(int player) const;
    std::vector<Move> pawnMoves() const;
    std::vector<Move> legalMoves() const;
    bool isLegal(Move move) const;
    void play(Move move);
};

}