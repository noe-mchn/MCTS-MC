#include <iostream>
#include <sstream>
#include <vector>

uint8_t threadsCount = 0;
uint32_t budgetMs = 0;

enum class ActionType {
	PMove = 'P',
	HWall = 'H',
	VWall = 'V'
};

class Player
{
public:
	Player() : IsMyTurn(false);
	~Player();

	void SetId(int id)
	{
		this->_id = id;
		if (id == 0)
			this->SetTurn(true);
	}
	
	void SetNewPos(int x, int y)
	{
		this->x = x;
		this->y = y;
	}

	void SetAdverseNewPos(int x, int y)
	{
		this->_AdversesPosX = x;
		this->_AdversesPosY = y;
	}

	void AddHorizontalWall(int x, int y)
	{
		this->HorizontalwallPositions.push_back(std::make_tuple(x, y));
	}

	void AddVerticalWall(int x, int y)
	{
		this->VerticalwallPositions.push_back(std::make_tuple(x, y));
	}
	
	void SetTurn(bool turn) {
		this->IsMyTurn = turn;
	}

	void ReadInfo();
private:
	int nbrWalls = 10;
	int _id;
	int x;
	int y;
	bool IsMyTurn;
	std::vector<std::tuple<int, int>> HorizontalwallPositions;
	std::vector<std::tuple<int, int>> VerticalwallPositions;
	
	int _AdversesPosX;
	int _AdversesPosY;
};