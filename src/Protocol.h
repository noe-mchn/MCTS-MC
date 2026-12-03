#include <iostream>
#include <sstream>
#include <vector>
#include <array>

class Board;

class Player
{
public:
	Player() : IsMyTurn(false) {};
	~Player() = default;

	void SetId(int id)
	{
		this->_id = id;
	}

	void SetNewPos(int x, int y)
	{
		this->x = x;
		this->y = y;
	}

	void SetTurn(bool turn) {
		this->IsMyTurn = turn;
	}

	void MoveDown()
	{
		this->SetNewPos(this->x, this->y + 1);
	}
	void MoveUp()
	{
		this->SetNewPos(this->x, this->y - 1);
	}
	void MoveLeft()
	{
		this->SetNewPos(this->x - 1, this->y);
	}
	void MoveRight()
	{
		this->SetNewPos(this->x + 1, this->y);
	}

	void JumpDown()
	{
		this->SetNewPos(this->x, this->y + 2);
	}
	void JumpUp()
	{
		this->SetNewPos(this->x, this->y - 2);
	}
	void JumpLeft()
	{
		this->SetNewPos(this->x - 2, this->y);
	}
	void JumpRight()
	{
		this->SetNewPos(this->x + 2, this->y);
	}

	void AddHWall(Board& board, int x, int y)
	{
		board.PlaceHWall(x, y);
		this->nbrWalls--;
		this->SetTurn(false);
	}

	void AddVWall(Board& board, int x, int y)
	{
		board.PlaceVWall(x, y);
		this->nbrWalls--;
		this->SetTurn(false);
	}


	void checkMove(Board& board);
	void Move(Board& board);
	void Play(Board& board);
	void DiagonalJump(Board& board);

	void ResetAfterTurn()
	{
		this->SetTurn(false);
		this->CanMoveDown = false;
		this->CanMoveLeft = false;
		this->CanMoveUp = false;
		this->CanMoveRight = false;
		this->collisionDown = false;
		this->collisionLeft = false;
		this->collisionUp = false;
		this->collisionRight = false;
	}

	bool CanMoveDown = false;
	bool CanMoveUp = false;
	bool CanMoveLeft = false;
	bool CanMoveRight = false;

	bool collisionDown = false;
	bool collisionUp = false;
	bool collisionLeft = false;
	bool collisionRight = false;

	int nbrWalls = 10;
	int _id;
	int x;
	int y;
	bool IsMyTurn;

};

class Board {
public:

	void SetAdverseNewPos(int x, int y)
	{
		_AdversesPosX = x;
		_AdversesPosY = y;
	}

	bool CanPlaceHWall(int x, int y) {
		if (x < 0 || x >= 8 || y < 0 || y >= 8 ||
			this->HWalls[x][y] || this->VWalls[x][y] ||
			(x < 7 && this->HWalls[x + 1][y]) ||
			(x > 0 && this->HWalls[x - 1][y])) {
			std::cerr << "false" << std::endl;
			return false;
		}
		
		return true;
	}
	bool CanPlaceVWall(int x, int y) {
		if (x < 0 || x >= 8 || y < 0 || y >= 8 ||
			this->VWalls[x][y] || this->HWalls[x][y] ||
			(y < 7 && this->VWalls[x][y + 1]) ||
			(y > 0 && this->VWalls[x][y - 1])) {
			return false;
		}
		return true;
	}

	void PlaceHWall(int x, int y)
	{
		this->HWalls[x][y] = true;
		this->HWalls[x + 1][y] = true;
	}

	void PlaceVWall(int x, int y)
	{
		this->VWalls[x][y] = true;
		this->VWalls[x][y + 1] = true;
	}


	void ReadInfo(Player& player);


	Board() = default;
	~Board() = default;
	int threadsCount = 0;
	int budgetMs = 0;

	std::array<std::array<bool, 9>, 9> HWalls{false};
	std::array<std::array<bool, 9>, 9> VWalls{false};

	int _AdversesPosX;
	int _AdversesPosY;
	int _AdversesWallNbr;
	
	
	bool IsRunning = false;
};

class GameState {};
