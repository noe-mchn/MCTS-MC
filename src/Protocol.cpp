#include "Protocol.h"

void Board::ReadInfo()
{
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
	else if (this->collisionUp == true && board.HWalls[this->x][this->y - 2] == true) {
		if (this->x > 0 && board.VWalls[this->x - 1][this->y - 1] == false) {
			this->SetNewPos(this->x - 1, this->y - 1);
		}
		else if (this->x < 8 && board.VWalls[this->x][this->y - 1] == false) {
			this->SetNewPos(this->x + 1, this->y - 1);
		}
	}
	else if (this->collisionLeft == true && board.VWalls[this->x - 2][this->y] == true) {
		std::cerr << "collisionLeft in diagonal jump" << std::endl;
			std::cerr << "pos x: " << this->x << " pos y: " << this->y << std::endl;
			std::cerr << "new pos x: " << this->x - 1 << "new pos y: " << this->y - 1 << std::endl;
		if (this->y > 0 && board.HWalls[this->x - 1][this->y - 1] == false) {
			this->SetNewPos(this->x - 1, this->y - 1);
		}
		else if (this->y < 8 && board.HWalls[this->x - 1][this->y] == false) {
			this->SetNewPos(this->x - 1, this->y + 1);
		}
	}
	else if (this->collisionRight == true && board.VWalls[this->x + 1][this->y] == true) {
		if (this->y > 0 && board.HWalls[this->x + 1][this->y - 1] == false) {
			this->SetNewPos(this->x + 1, this->y - 1);
		}
		else if (this->y < 8 && board.HWalls[this->x + 1][this->y] == false) {
			this->SetNewPos(this->x + 1, this->y + 1);
		}
	}
	std::cerr << "end of diagonal jump" << std::endl;
}

void Player::Move(Board& board)
{
	if (this->_id == 0) {
		if (this->collisionDown == true || this->collisionLeft == true || this->collisionRight == true || this->collisionUp == true) {
			
			if (this->y < 7 && this->collisionDown == true) {
				std::cerr << "checkjumpdown" << std::endl;
				if (board.HWalls[this->x][this->y + 1] == false) {
					this->JumpDown();
					std::cerr << "JumpDown" << std::endl;
					return;
				}
			}
			if (this->x > 1 && this->collisionLeft == true) {
				std::cerr << "checkjumpleft" << std::endl;
				if (board.VWalls[this->x - 2][this->y] == false) {
					this->JumpLeft();
					std::cerr << "JumpLeft" << std::endl;
					return;
				}
			}
			if (this->x < 7 && this->collisionRight == true) {
				std::cerr << "checkjumpright" << std::endl;
				if (board.VWalls[this->x + 1][this->y] == false) {
					this->JumpRight();
					std::cerr << "JumpRight" << std::endl;
					return;
				}
			}
			if (this->y > 1 && this->collisionUp == true) {
				std::cerr << "checkjumpup" << std::endl;
				if (board.HWalls[this->x][this->y - 2] == false) {
					this->JumpUp();
					std::cerr << "JumpUp" << std::endl;
					return;
				}
			}
			if (this->CanDiagonalJump == true) {
				std::cerr << "checkdiagonaljump" << std::endl;
				this->DiagonalJump(board);
				std::cerr << "DiagonalJump finished" << std::endl;
				return;
			}

		}
		
		if (this->CanMoveDown == true) {
			this->MoveDown();
			std::cerr << "MoveDown" << std::endl;
		}
		else if (this->CanMoveLeft == true) {
			this->MoveLeft();
			std::cerr << "MoveLeft" << std::endl;
		}
		else if (this->CanMoveRight == true) {
			this->MoveRight();
			std::cerr << "MoveRight" << std::endl;
		}
		else if (this->CanMoveUp == true) {
			this->MoveUp();
			std::cerr << "MoveUp" << std::endl;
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
		else if (this->CanDiagonalJump == true) {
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
			if (board._AdversesPosY == 2) {
				if (board.CanPlaceHWall(board._AdversesPosX, 1)) {
					this->AddHWall(board, board._AdversesPosX, 1);
					std::cout << "H " << board._AdversesPosX << " " << 1 << std::endl;
					return;
				}
			}
			if (board.CanPlaceVWall(board._AdversesPosX, 0)) {
				this->AddVWall(board, board._AdversesPosX, 0);
				std::cout << "V " << board._AdversesPosX << " " << 0 << std::endl;
				return;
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
		std::cerr << "CanMoveDown" << std::endl;
	}
	if (this->x == 0) {
		this->CanMoveLeft = false;
	}
	else if (board.VWalls[this->x - 1][this->y] == false) {
		this->CanMoveLeft = true;
		std::cerr << "CanMoveLeft" << std::endl;
	}
	if (this->y == 0) {
		this->CanMoveUp = false;
	}
	else if (board.HWalls[this->x][this->y - 1] == false) {
		this->CanMoveUp = true;
		std::cerr << "CanMoveUp" << std::endl;
	}
	if (this->x == 8) {
		this->CanMoveRight = false;
	}
	else if (board.VWalls[this->x][this->y] == false) {
		this->CanMoveRight = true;
		std::cerr << "CanMoveRight" << std::endl;
	}

	if (board._AdversesPosX == this->x && board._AdversesPosY == this->y + 1 && board.HWalls[this->x][this->y] == false) {
		this->CanMoveDown = false;
		this->collisionDown = true;
		std::cerr << "collisionDown" << std::endl;
	}
	else if (board._AdversesPosX == this->x - 1 && board._AdversesPosY == this->y && board.VWalls[this->x - 1][this->y] == false) {
		this->CanMoveLeft = false;
		this->collisionLeft = true;
		std::cerr << "collisionLeft" << std::endl;
	}
	else if (board._AdversesPosX == this->x && board._AdversesPosY == this->y - 1 && board.HWalls[this->x][this->y - 1] == false) {
		this->CanMoveUp = false;
		this->collisionUp = true;
		std::cerr << "collisionUp" << std::endl;
	}
	else if (board._AdversesPosX == this->x + 1 && board._AdversesPosY == this->y && board.VWalls[this->x][this->y] == false) {
		this->CanMoveRight = false;
		this->collisionRight = true;
		std::cerr << "collisionRight" << std::endl;
	}
	if (this->collisionDown == true || this->collisionUp == true || this->collisionLeft == true || this->collisionRight == true) {
		if (this->collisionDown == true && (board.VWalls[this->x - 1][this->y + 1] == false
			|| board.VWalls[this->x][this->y + 1] == false)) {
			this->CanDiagonalJump = true;
			std::cerr << "CanDiagonalJump" << std::endl;
		}
		if (this->collisionUp == true && (board.VWalls[this->x - 1][this->y - 1] == false
			|| board.VWalls[this->x][this->y - 1] == false)) {
			this->CanDiagonalJump = true;
			std::cerr << "CanDiagonalJump" << std::endl;
		}
		
		if (this->collisionLeft == true && (board.HWalls[this->x - 1][this->y - 1] == false
			|| board.HWalls[this->x - 1][this->y] == false)) {
			this->CanDiagonalJump = true;
			std::cerr << "CanDiagonalJump" << std::endl;
		}
		if (this->collisionRight == true && (board.HWalls[this->x][this->y - 1] == false
			|| board.HWalls[this->x][this->y] == false)) {
			this->CanDiagonalJump = true;
			std::cerr << "CanDiagonalJump" << std::endl;
		}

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
				board.TimeStart();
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
		if (player.IsMyTurn == true) {
			player.Play(board);
		}
		else {
			board.ReadInfo();
			player.SetTurn(true);
		}
	}
	return 0;
}