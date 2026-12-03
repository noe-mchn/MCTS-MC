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

void Player::DiagonalJump(Board& board)
{
	if (this->collisionDown == true && board.HWalls[this->x][this->y + 1] == true) {
		if (this->x > 0 && board.VWalls[this->x - 1][this->y + 1] == false) {
			this->SetNewPos(this->x - 1, this->y + 1);
		}
		else if (this->x < 8 && board.VWalls[this->x][this->y + 1] == false) {
			this->SetNewPos(this->x + 1, this->y + 1);
		}
	}
	else if (this->collisionUp == true && board.HWalls[this->x][this->y - 1] == true) {
		if (this->x > 0 && board.VWalls[this->x - 1][this->y - 1] == false) {
			this->SetNewPos(this->x - 1, this->y - 1);
		}
		else if (this->x < 8 && board.VWalls[this->x][this->y - 1] == false) {
			this->SetNewPos(this->x + 1, this->y - 1);
		}
	}
	else if (this->collisionLeft == true && board.VWalls[this->x - 1][this->y] == true) {
		if (this->y > 0 && board.HWalls[this->x - 1][this->y - 1] == false) {
			this->SetNewPos(this->x - 1, this->y - 1);
		}
		else if (this->y < 8 && board.HWalls[this->x - 1][this->y] == false) {
			this->SetNewPos(this->x - 1, this->y + 1);
		}
	}
	else if (this->collisionRight == true && board.VWalls[this->x][this->y] == true) {
		if (this->y > 0 && board.HWalls[this->x + 1][this->y - 1] == false) {
			this->SetNewPos(this->x + 1, this->y - 1);
		}
		else if (this->y < 8 && board.HWalls[this->x + 1][this->y] == false) {
			this->SetNewPos(this->x + 1, this->y + 1);
		}
	}
}

void Player::Move(Board& board)
{
	if (this->_id == 0) {
		if (this->collisionDown == true && board.HWalls[this->x][this->y + 1] == false && this->y < 7) {
			this->JumpDown();
		}
		else if (this->collisionLeft == true && board.VWalls[this->x - 2][this->y] == false && this->x > 1) {
			this->JumpLeft();
		}
		else if (this->collisionRight == true && board.VWalls[this->x + 1][this->y] == false && this->x < 7) {
			this->JumpRight();
		}
		else if (this->collisionUp == true && board.HWalls[this->x][this->y - 2] == false && this->y > 1) {
			this->JumpUp();
		}
		else if (this->collisionDown == true || this->collisionUp == true || this->collisionLeft == true || this->collisionRight == true) {
			this->DiagonalJump(board);
		}
		else if (this->CanMoveDown == true) {
			this->MoveDown();
			
		}
		else if (this->CanMoveLeft == true) {
			this->MoveLeft();
		}
		else if (this->CanMoveRight == true) {
			this->MoveRight();
		}
		else if (this->CanMoveUp == true) {
			this->MoveUp();
		}
	}

	if (this->_id == 1) {
	    if (this->collisionUp == true && board.HWalls[this->x][this->y - 2] == false && this->y > 1) {
		   this->JumpUp();
	    }
		else if (this->collisionDown == true && board.HWalls[this->x][this->y + 1] == false && this->y < 7) {
			this->JumpDown();
		}
		else if (this->collisionLeft == true && board.VWalls[this->x - 2][this->y] == false && this->x > 1) {
			this->JumpLeft();
		}
		else if (this->collisionRight == true && board.VWalls[this->x + 1][this->y] == false && this->x < 7) {
			this->JumpRight();
		}
		
		else if (this->collisionDown == true || this->collisionUp == true || this->collisionLeft == true || this->collisionRight == true) {
			this->DiagonalJump(board);
		}
		else if (this->CanMoveUp == true) {
			this->MoveUp();
		}
		else if (this->CanMoveLeft == true) {
			this->MoveLeft();
		}
		else if (this->CanMoveRight == true) {
			this->MoveRight();
		}
		else if (this->CanMoveDown == true) {
			this->MoveDown();
		}
	}
}

void Player::Play(Board& board)
{
	if (this->IsMyTurn) { 
		if (this->nbrWalls > 0) {
			if (board._AdversesPosY == 1) {
				if (board.CanPlaceHWall(board._AdversesPosX, 0)) {
					board.PlaceHWall(board._AdversesPosX, 0);
					std::cout << "H " << board._AdversesPosX << " " << 0 << std::endl;
					this->nbrWalls--;
					this->SetTurn(false);
					return;
				}
				else if (board.CanPlaceHWall(board._AdversesPosX - 1, 0)) {
					board.PlaceHWall(board._AdversesPosX - 1, 0);
					std::cout << "H " << board._AdversesPosX - 1 << " " << 0 << std::endl;
					this->nbrWalls--;
					this->SetTurn(false);
					return;
				}
			}
		}
		this->checkMove(board);
		this->Move(board);
		std::cout << "P " << this->x << " " << this->y << std::endl;
		this->ResetAfterTurn();
		
		return;
	}
}

void Player::checkMove(Board& board)
{	
	if (this->y == 8) {
		this->CanMoveDown = false;
	}
	else if (board.HWalls[this->x][this->y] == false) {
		this->CanMoveDown = true;
	}
	if (this->x == 0) {
		this->CanMoveLeft = false;
	}
	else if (board.VWalls[this->x - 1][this->y] == false) {
		this->CanMoveLeft = true;
	}
	if (this->y == 0) {
		this->CanMoveUp = false;
	}
	else if (board.HWalls[this->x][this->y - 1] == false) {
		this->CanMoveUp = true;
	}
	if (this->x == 8) {
		this->CanMoveRight = false;
	}
	else if (board.VWalls[this->x][this->y] == false) {
		this->CanMoveRight = true;
	}

	if (board._AdversesPosX == this->x && board._AdversesPosY == this->y + 1 && board.HWalls[this->x][this->y] == false) {
		this->CanMoveDown = false;
		this->collisionDown = true;
	}
	else if (board._AdversesPosX == this->x - 1 && board._AdversesPosY == this->y && board.VWalls[this->x - 1][this->y] == false) {
		this->CanMoveLeft = false;
		this->collisionLeft = true;
	}
	else if (board._AdversesPosX == this->x && board._AdversesPosY == this->y - 1 && board.HWalls[this->x][this->y - 1] == false) {
		this->CanMoveUp = false;
		this->collisionUp = true;
	}
	else if (board._AdversesPosX == this->x + 1 && board._AdversesPosY == this->y && board.VWalls[this->x][this->y] == false) {
		this->CanMoveRight = false;
		this->collisionRight = true;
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
				player.SetNewPos(4, 0);
				player.SetTurn(true);
			}
			else {
				board.SetAdverseNewPos(4, 0);
				player.SetNewPos(4, 8);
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