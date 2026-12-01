#include "Protocol.h"

 ParsingMove(std::istringstream& stream, Player& player)
{
	
	std::string type;
	int x, y;
	stream >> type;
	if (type == ActionType::PMove) {
		stream >> x >> y;
		player.SetAdverseNewPos(x, y);
	}
	else if (type == ActionType::HWall) {
		stream >> x >> y;
		player.AddHorizontalWall(x, y);
	}
	else if (type == ActionType::VWall) {
		stream >> x >> y;
		player.AddVerticalWall(x, y);
	}
	player.SetTurn(true);
}

void Player::ReadInfo()
{
	std::string line;
	
	while (std::getline(std::cin, line)) {
		std::istringstream stream(line);

		std::string command;
		stream >> command;

		if (command == "init") {
			stream >> threadsCount >> budgetMs;
		}
		else if (command == "start") {
			stream >> this->SetId(id);
		}
		else if (command == "move") {
			ParsingMove(stream, this);
		}
	}
}