#pragma once
#include "NeuralNetwork.h"
#include <filesystem>
#include <string>
#include <vector>

namespace quoridor
{

struct ValueGame
{
    std::string id;
    std::vector<TrainingSample> samples;
    // Issue et coups canoniques, independants du nom du fichier et de game_id.
    // Sert a dedoublonner et a conserver les partitions entre generations.
    std::string trajectory;
};

struct ValueDataset
{
    std::vector<ValueGame> games;
    std::size_t originalGames=0, originalRows=0, duplicateGames=0;
};

// Lit le CSV HF, controle les features et la coherence des resultats, puis retire
// les parties ayant la meme sequence d'entrees/cibles avant de separer les groupes.
ValueDataset loadValueDataset(const std::filesystem::path& csv);
// Rejoue chaque trajectoire legale depuis le plateau initial. Seules les vraies
// victoires sont presentes : une partie interrompue n'est pas une cible de defaite.
ValueDataset loadSelfPlayDataset(const std::filesystem::path& path);
ValueDataset loadSelfPlayDatasets(const std::vector<std::filesystem::path>& paths);
}
