#include "Protocol.h"

void Board::ReadInfo(Player& player)
{
	if (player.IsMyTurn) {
		return;
	}
	std::string line, type;
	int x, y;
	while (std::getline(std::cin, line)) {
		
		std::istringstream stream(line);

		std::string command;
		stream >> command;
		if (command == "move") {
			stream >> type;
			if (type == "P") {
				stream >> x >> y;
				this->SetAdverseNewPos(x, y);
			}
			else if (type == "H") {
				stream >> x >> y;
				this->PlaceHWall(x, y);
				this->_AdversesWallNbr--;
			}
			else if (type == "V") {
				stream >> x >> y;
				this->PlaceVWall(x, y);
				this->_AdversesWallNbr--;
			}
			player.SetTurn(true);
			return;
		}
	}
}

void Player::Play(Board& board)
{
	if (this->IsMyTurn) { 
		std::cerr << " nbr wall " << this->nbrWalls << std::endl;
		if (this->nbrWalls > 0) {
			std::cerr << "pos adverse " << board._AdversesPosY << std::endl;
			if (board._AdversesPosY == 1) {
				if (board.CanPlaceHWall(board._AdversesPosX, 0)) {
					board.PlaceHWall(board._AdversesPosX, 0);
					std::cout << "H " << board._AdversesPosX << " " << 0 << std::endl;
					this->SetTurn(false);
					return;
				}
				else if (board.CanPlaceHWall(board._AdversesPosX - 1, 0)) {
				
					board.PlaceHWall(board._AdversesPosX - 1, 0);
					std::cout << "H " << board._AdversesPosX - 1 << " " << 0 << std::endl;
					this->SetTurn(false);
					return;
				}
			}
		}
		this->checkMove(board);
		if (this->CanMoveDown == true) {
			this->SetNewPos(this->x, this->y + 1);
		}
		else if (this->CanMoveLeft == true) {
			this->SetNewPos(this->x - 1, this->y);
		}
		else if (this->CanMoveRight == true) {
			this->SetNewPos(this->x + 1, this->y);
		}
		else if (this->CanMoveUp == true) {
			this->SetNewPos(this->x, this->y - 1);
		}
		std::cout << "P " << this->x << " " << this->y << std::endl;
		this->SetTurn(false);
		this->CanMoveDown = false;
		this->CanMoveLeft = false;
		this->CanMoveUp = false;
		this->CanMoveRight = false;
		return;
	}
}

void Player::checkMove(Board& board)
{	
	if (this->y == 8 || board._AdversesPosX == this->x && board._AdversesPosY == this->y + 1) {
		this->CanMoveDown = false;
	}
	else if (board.HWalls[this->x][this->y] == false) {
		this->CanMoveDown = true;
	}
	if (this->x == 0 || board._AdversesPosX == this->x - 1 && board._AdversesPosY == this->y) {
		this->CanMoveLeft = false;
	} else if (board.VWalls[this->x - 1][this->y] == false) {
		this->CanMoveLeft = true;
	}
	if (this->y == 0 || board._AdversesPosX == this->x && board._AdversesPosY == this->y - 1) {
		this->CanMoveUp = false;
	}
	else if (board.HWalls[this->x][this->y - 1] == false) {
		this->CanMoveUp = true;
	}
	if (this->x == 8 || board._AdversesPosX == this->x + 1 && board._AdversesPosY == this->y) {
		this->CanMoveRight = false;
	} else if (board.VWalls[this->x][this->y] == false) {
		this->CanMoveRight = true;
	}
}

void InitData(Board& board, Player& player)
{
	std::string line;

	while (std::getline(std::cin, line)) {
		std::istringstream stream(line);

		std::string command;
		stream >> command;
		int id;

		if (command == "init") {
			stream >> board.threadsCount >> board.budgetMs;
		}
		else if (command == "start") {
			stream >> id;
			player.SetId(id);
			if (player._id == 0) {
				board.SetAdverseNewPos(4, 8);
				player.SetTurn(true);
			}
			else {
				board.SetAdverseNewPos(4, 0);
				player.SetTurn(false);
			}
			board._AdversesWallNbr = 10;

			board.IsRunning = true;
			return;
		}
	}
}

int main()
{
	Board board;
	Player player;
	InitData(board, player);
	while (board.IsRunning) {
		if ((player._id == 0 && player.y == 8) || (player._id == 1 && player.y == 0)) {
			board.IsRunning = false;
		}
		board.ReadInfo(player);
		player.Play(board);
	}
	return 0;
}