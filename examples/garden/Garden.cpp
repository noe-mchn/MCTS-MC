#include "Garden.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Garden
{
namespace
{
// Garde les valeurs dans le domaine defini pour l'apprentissage et la simulation.
void Validate(const Plant& plant, const Weather& weather, double water)
{
    if (static_cast<int>(plant.species) < 0 || static_cast<int>(plant.species) > 2
        || !std::isfinite(plant.moisture) || plant.moisture < 0 || plant.moisture > 100
        || !std::isfinite(plant.health) || plant.health < 0 || plant.health > 100
        || !std::isfinite(plant.age) || plant.age < 1 || plant.age > 120
        || !std::isfinite(weather.temperature) || weather.temperature < 5 || weather.temperature > 40
        || !std::isfinite(weather.light) || weather.light < 0 || weather.light > 16
        || !std::isfinite(water) || water < 0 || water > 25)
    {
        throw std::invalid_argument("Etat du jardin invalide (humidite/sante 0..100, age 1..120, temperature 5..40, lumiere 0..16, eau 0..25).");
    }
}
}

// Libelle lisible d'un profil de plante pour la console.
const char* Name(Species species)
{
    switch (species)
    {
    case Species::Succulent:
        return "Succulente";

    case Species::Leaf:
        return "Feuillage";

    case Species::Fruit:
        return "Fruit";

    default:
        throw std::invalid_argument("Espece inconnue.");
    }
}

// Encode les 8 entrees du MLP : humidite, temperature, lumiere, age, profil one-hot, dose.
// Divise par des bornes fixes pour ramener les valeurs entre 0 et 1, sans exploiter le test.
std::vector<double> Inputs(const Plant& plant, const Weather& weather, double water)
{
    Validate(plant, weather, water);
    return {plant.moisture / 100, (weather.temperature - 5) / 35, weather.light / 16, (plant.age - 1) / 119, plant.species == Species::Succulent ? 1.0 : 0.0, plant.species == Species::Leaf ? 1.0 : 0.0, plant.species == Species::Fruit ? 1.0 : 0.0, water / 25};
}

// Produit les reponses cibles d'apprentissage : ajoute l'eau, retire l'evaporation, puis
// calcule le stress hydrique/thermique et son effet sur la sante. Ces lois sont fictives.
// Le MLP apprend a approcher cette fonction ; il ne l'appelle pas pour choisir une dose.
Outcome Simulate(const Plant& plant, const Weather& weather, double water)
{
    Validate(plant, weather, water);
    const auto species = static_cast<std::size_t>(plant.species);
    constexpr std::array<double, 3> optimum{28, 55, 65};
    constexpr std::array<double, 3> tolerance{23, 26, 25};
    constexpr std::array<double, 3> consumption{.65, 1.0, 1.25};
    constexpr std::array<double, 3> idealTemperature{26, 22, 25};

    const double supplied = std::min(100.0, plant.moisture + water);
    const double maturity = .65 + .35 * std::min(plant.age / 50, 1.0);
    const double evaporation = (2 + .19 * (weather.temperature - 5) + .45 * weather.light) * consumption[species] * maturity * (.7 + .3 * supplied / 100);
    const double remaining = std::clamp(supplied - evaporation, 0.0, 100.0);
    const double wetness = .5 * (supplied + remaining);
    const double stress = (wetness - optimum[species]) / tolerance[species];
    const double thermalStress = (weather.temperature - idealTemperature[species]) / 18;
    const double lowLight = std::max(0.0, 4 - weather.light) * .2;
    const double gain = std::clamp(2.8 - 3.2 * stress * stress - thermalStress * thermalStress - lowLight, -12.0, 3.0);

    return {remaining, gain};
}

// Applique une journee au jardin : met a jour l'humidite, borne la sante et incremente l'age.
// Une sante nulle est definitive ; cette fonction ne fait aucun apprentissage.
void Advance(Plant& plant, const Outcome& outcome)
{
    Validate(plant, {22, 8}, 0);
    if (!std::isfinite(outcome.moisture) || outcome.moisture < 0 || outcome.moisture > 100 || !std::isfinite(outcome.healthChange) || outcome.healthChange < -12 || outcome.healthChange > 3)
    {
        throw std::invalid_argument("Transition du jardin invalide.");
    }

    plant.moisture = outcome.moisture;
    if (plant.health > 0)
    {
        plant.health = std::clamp(plant.health + outcome.healthChange, 0.0, 100.0);
    }

    plant.age = std::min(120.0, plant.age + 1);
}

// Essaie les trois doses dans le MLP et choisit le meilleur score predit a un jour :
// variation potentielle de sante - petit cout en eau. C'est de l'inference, sans gradients.
// Le score utilise la variation potentielle meme si la sante est deja au plafond.
double ChooseWater(const NeuralNetwork& network, const Plant& plant, const Weather& weather)
{
    Validate(plant, weather, 0);
    if (plant.health == 0)
    {
        return 0;
    }

    double bestScore = -1e100;
    double bestWater = 0;
    for (double dose : Doses)
    {
        const auto prediction = network.Predict(Inputs(plant, weather, dose));
        if (prediction.size() != 2)
        {
            throw std::invalid_argument("Le modele jardin doit avoir deux sorties.");
        }

        const double score = std::clamp(prediction[1] * 12, -12.0, 3.0) - .015 * dose;
        if (score > bestScore)
        {
            bestScore = score; bestWater = dose;
        }
    }

    return bestWater;
}
}