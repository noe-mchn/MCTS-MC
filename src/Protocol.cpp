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
				std::cerr << "adverse place H wall at: " << x << ", " << y << std::endl;
				this->PlaceHWall(x, y);
				this->_AdversesWallNbr--;
			}
			else if (type == "V") {
				stream >> x >> y;
				std::cerr << "adverse place V wall at: " << x << ", " << y << std::endl;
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

		// ajouter la pose des murs
		std::cerr << "player in: " << this->_id << ": " << " pos: " << this->x << ", " << this->y << std::endl;
		/*std::cerr << "wall in: " << " pos: " << this->x << ", " << this->y << " " << board.HWalls[this->x][this->y] << std::endl;
		std::cerr << "wall in: " << " pos: " << this->x << ", " << this->y << " " << board.HWalls[this->x + 1][this->y] << std::endl;*/
		if (board.HWalls[this->x][this->y] == true) {
			if (board.VWalls[this->x][this->y] == true) {
				this->SetNewPos(this->x, this->y - 1);
			}
			else {

				this->SetNewPos(this->x + 1, this->y);
			}
		}
		 else {
			this->SetNewPos(this->x, this->y + 1);
		}



		std::cout << "P " << this->x << " " << this->y << std::endl;
		this->SetTurn(false);
		return;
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
	std::cerr << "start boucle" << std::endl;
	while (board.IsRunning) {
		if ((player._id == 0 && player.y == 8) || (player._id == 1 && player.y == 0)) {
			board.IsRunning = false;
		}
		board.ReadInfo(player);
		if (player.IsMyTurn) {
			std::cerr << "player in: " << player._id << ": " <<  " c est mon tour" << std::endl;
		}
		player.Play(board);
	}
	return 0;
}