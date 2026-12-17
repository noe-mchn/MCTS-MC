#pragma once
#include "NeuralNetwork.h"
#include "game/GameState.h"
#include <array>
#include <filesystem>
#include <vector>

namespace quoridor
{

// Ordre identique dans le CSV et en partie. Les coordonnees restent ABSOLUES,
// comme dans le dataset : pas de rotation quand le joueur 1 a le trait.
inline constexpr std::array<const char*, 12> ValueFeatureNames{{
    "my_dist_before", "opp_dist_before", "dist_advantage_before",
    "my_walls_before", "opp_walls_before", "wall_advantage_before",
    "my_row_before", "my_col_before", "opp_row_before", "opp_col_before",
    "my_center_distance_before", "opp_center_distance_before"
}};

using RawValueFeatures = std::array<double, 12>;

// Normalisation fixe, versionnee avec le modele, sans estimation sur le jeu test.
// Cette fonction commune empeche un decalage entre l'entrainement et l'inference.
std::vector<double> normalizeValueFeatures(const RawValueFeatures& raw);
RawValueFeatures valueFeatures(const GameState& state);
// 12 features historiques + joueur au trait + 64 bits H + 64 bits V.
// Ce schema conserve les murs et la direction cible de chaque joueur.
std::vector<double> fullValueFeatures(const GameState& state);

// Adaptateur du MLP generique vers une valeur Quoridor, vue par le joueur au trait.
// HF12 resume les murs par les distances ; FULL141 conserve leurs emplacements.
// Le schema est controle au chargement, sans casser les modeles HF historiques.
class ValueModel
{
public:
    explicit ValueModel(NeuralNetwork network);
    static ValueModel load(const std::filesystem::path& directory);
    void save(const std::filesystem::path& directory) const;
    // Copie independante pour l'apprentissage hors partie : jamais de poids
    // modifiables exposes aux travailleurs qui utilisent ce modele en inference.
    NeuralNetwork trainingCopy() const { return network; }
    // Lecture seule : PredictScalar utilise des tampons par thread. Une meme instance
    // const peut donc etre partagee entre les travailleurs, sans entrainement concurrent.
    double evaluate(const GameState& state) const;
private:
    NeuralNetwork network;
    bool fullBoard = false;
};
}
