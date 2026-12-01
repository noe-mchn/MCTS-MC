#pragma once
#include "NeuralNetwork.h"
#include <array>
#include <string>

namespace Garden
{
// Profils de plantes fictifs, chacun avec ses propres parametres dans le simulateur.
enum class Species
{
    Succulent,
    Leaf, Fruit
};

// Etat courant : humidite/sante en points de 0 a 100, age en jours (1 a 120).
struct Plant
{
    Species species = Species::Leaf;
    double moisture = 50;
    double health = 80;
    double age = 20;
};

// Conditions d'une journee : temperature en degres C, duree de lumiere en heures.
struct Weather
{
    double temperature = 22;
    double light = 8;
};

// Resultat du simulateur : humidite suivante et variation POTENTIELLE de sante.
// Advance applique ensuite les bornes de sante et empeche une plante morte de ressusciter.
struct Outcome
{
    double moisture;
    double healthChange;
};

// Actions possibles : apports en points d'humidite dans la simulation, pas en millilitres.
constexpr std::array<double, 3> Doses{0, 10, 25};

const char* Name(Species species);
std::vector<double> Inputs(const Plant& plant, const Weather& weather, double water);
Outcome Simulate(const Plant& plant, const Weather& weather, double water);
void Advance(Plant& plant, const Outcome& outcome);
double ChooseWater(const NeuralNetwork& network, const Plant& plant, const Weather& weather);
int Run(int argc, char* argv[]);
}