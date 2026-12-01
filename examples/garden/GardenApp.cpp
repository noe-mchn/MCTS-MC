#include "Garden.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <random>
#include <sstream>
#include <stdexcept>

namespace Garden
{
namespace
{
namespace fs = std::filesystem;
using Rows = std::vector<TrainingSample>;
// Situation supervisee : un etat, une meteo et une action dont le simulateur donnera les effets.
struct Scenario { Plant plant; Weather weather; double dose; };
// Tirages separes : apprentissage pour les gradients, validation pour choisir les poids,
// test pour mesurer le resultat apres ce choix.
constexpr unsigned TrainSeed = 1101, ValidationSeed = 2202, TestSeed = 3303;

// Echantillonne des situations dans le domaine du simulateur avec une graine reproductible.
std::vector<Scenario> Scenarios(std::size_t count, unsigned seed)
{
    std::mt19937 generator(seed);
    std::uniform_real_distribution<double> unit(0, 1);
    std::vector<Scenario> scenarios;
    for (std::size_t i = 0; i < count; ++i)
    {
        Plant plant{static_cast<Species>(i % 3), 100 * unit(generator), 80, 1 + 119 * unit(generator)};
        Weather weather{5 + 35 * unit(generator), 16 * unit(generator)};
        scenarios.push_back({plant, weather, Doses[(i / 3) % Doses.size()]});
    }

    return scenarios;
}

// Transforme les situations en paires (x,y) : entrees normalisees et cibles du simulateur.
// Les deux sorties sont humidite/100 et variation potentielle de sante/12.
Rows Samples(const std::vector<Scenario>& scenarios)
{
    Rows rows;
    for (const auto& scenario : scenarios)
    {
        const auto result = Simulate(scenario.plant, scenario.weather, scenario.dose);
        rows.push_back({Inputs(scenario.plant, scenario.weather, scenario.dose), {result.moisture / 100, result.healthChange / 12}});
    }

    return rows;
}

// Charge les poids et verifie que leur architecture/format correspondent au jardin actuel.
NeuralNetwork Load(const fs::path& folder)
{
    std::ifstream info(folder / "garden.txt");
    std::string magic;
    unsigned version = 0;
    if (!(info >> magic >> version) || magic != "NEURONNE_GARDEN" || version != 1)
    {
        throw std::runtime_error("Modele jardin absent ou incompatible. Utiliser --garden train nouveau-dossier.");
    }

    info >> std::ws;
    if (!info.eof())
    {
        throw std::runtime_error("Metadonnees jardin invalides.");
    }

    auto network = NeuralNetwork::Load(folder / "network.nn");
    if (network.Topology() != std::vector<std::size_t>{8, 32, 16, 2} || network.Activations() != std::vector<Activation>{Activation::Tanh, Activation::Tanh, Activation::Linear} || network.LossFunction() != Loss::SquaredError)
    {
        throw std::runtime_error("Architecture du modele jardin incompatible.");
    }

    return network;
}

// Mesure les erreurs et compare les doses choisies au meilleur score du simulateur.
// Utilise uniquement Predict : les situations evaluees ne provoquent aucune mise a jour.
void Evaluate(const NeuralNetwork& network, unsigned seed)
{
    const auto scenarios = Scenarios(450, seed);
    double moistureError = 0, healthError = 0, regret = 0;
    std::size_t agrees = 0;
    for (const auto& scenario : scenarios)
    {
        const auto actual = Simulate(scenario.plant, scenario.weather, scenario.dose);
        const auto predicted = network.Predict(Inputs(scenario.plant, scenario.weather, scenario.dose));
        moistureError += std::abs(actual.moisture - predicted[0] * 100);
        healthError += std::abs(actual.healthChange - predicted[1] * 12);
        const double water = ChooseWater(network, scenario.plant, scenario.weather);
        double bestScore = -1e100, bestDose = 0;
        for (double dose : Doses)
        {
            const double score = Simulate(scenario.plant, scenario.weather, dose).healthChange - .015 * dose;
            if (score > bestScore)
            {
                bestScore = score; bestDose = dose;
            }
        }

        agrees += water == bestDose;
        regret += bestScore - (Simulate(scenario.plant, scenario.weather, water).healthChange - .015 * water);
    }

    const double n = static_cast<double>(scenarios.size());
    std::cout << "\nTest synthetique separe (" << scenarios.size() << " situations, graine " << seed << ")\n" << "Erreur absolue moyenne : humidite " << moistureError / n << " points ; variation de sante " << healthError / n << " points.\n" << "Meme dose que le meilleur choix du simulateur : " << agrees << '/' << scenarios.size() << " ; perte moyenne de score : " << regret / n << "\n";
}

// Cree un reseau ou reprend ses poids, puis appelle Fit une epoque a la fois.
// Seul training fournit des gradients. validation choisit le meilleur instant a sauvegarder
// et declenche l'arret anticipe ; le test final n'intervient dans aucun de ces choix.
// Une reprise repart des poids appris, avec de nouveaux compteurs locaux de session.
void Train(const fs::path& folder, const fs::path& source = {}, unsigned maxEpochs = 350)
{
    if (fs::exists(folder))
    {
        throw std::runtime_error("Le dossier modele existe deja. Choisir un nouveau nom pour reentrainer.");
    }

    NeuralNetwork network = source.empty()
        ? NeuralNetwork({8, 32, 16, 2}, {Activation::Tanh, Activation::Tanh, Activation::Linear}, Loss::SquaredError, 42)
        : Load(source);
    if (!source.empty())
    {
        std::cout << "Reprise depuis les poids appris : " << fs::absolute(source).string()
            << "\nMaximum " << maxEpochs << " epoques supplementaires ; le modele source est conserve.\n";
    }
    const auto training = Samples(Scenarios(2400, TrainSeed));
    const auto validation = Samples(Scenarios(450, ValidationSeed));
    // Copie des meilleurs poids : l'etat initial reste candidat si apprendre degrade la validation.
    auto best = network;
    double bestLoss = network.MeanLoss(validation), significantLoss = bestLoss;
    std::size_t bestEpoch = 0, stale = 0;
    TrainingOptions options;
    options.maxEpochs = 1; options.batchSize = 32; options.learningRate = .03; options.targetLoss = 0;
    std::ostringstream history;
    history.imbue(std::locale::classic());
    history << std::setprecision(17) << "epoch,train_loss,validation_loss\n0," << network.MeanLoss(training) << ',' << bestLoss << '\n';
    std::cout << "Apprentissage du jardin : 2400 situations ; validation : 450.\nArchitecture : 8 -> 32 -> 16 -> 2\n";
    for (std::size_t epoch = 1; epoch <= maxEpochs; ++epoch)
    {
        options.shuffleSeed = 4000 + static_cast<unsigned>(epoch);
        const auto result = network.Fit(training, options);
        const double loss = network.MeanLoss(validation);
        history << epoch << ',' << result.loss << ',' << loss << '\n';
        // Memorise le minimum exact, independamment du seuil qui remet la patience a zero.
        if (loss < bestLoss)
        {
            bestLoss = loss; best = network; bestEpoch = epoch;
        }

        // Une amelioration cumulee suffisante remet la patience a zero ; sinon elle augmente.
        if (loss < significantLoss - .00001)
        {
            significantLoss = loss; stale = 0;
        }
        
        else
        {
            ++stale;
        }

        if (epoch == 1 || epoch % 25 == 0)
        {
            std::cout << "Epoque " << epoch << " | cout apprentissage " << result.loss << " | validation " << loss << '\n';
        }

        if (stale >= 45)
        {
            std::cout << "Arret sur validation apres 45 epoques sans amelioration significative.\n";
            break;
        }

        if (epoch == maxEpochs)
        {
            std::cout << "Limite de " << maxEpochs << " epoques atteinte.\n";
        }
    }

    network = std::move(best);
    if (!fs::create_directory(folder))
    {
        throw std::runtime_error("Creation du dossier modele impossible.");
    }

    network.Save(folder / "network.nn");
    std::ofstream metadata(folder / "garden.txt"), curve(folder / "history.csv");
    metadata << "NEURONNE_GARDEN 1\n"; curve << history.str();
    metadata.close(); curve.close();
    if (!metadata || !curve)
    {
        throw std::runtime_error("Ecriture du modele jardin incomplete.");
    }

    std::cout << "Meilleurs poids restaures : epoque " << bestEpoch << " de cette session. Modele : " << fs::absolute(folder).string() << '\n';
    if (!source.empty() && bestEpoch == 0)
    {
        std::cout << "Aucune amelioration sur validation : les poids du modele source ont ete conserves.\n";
    }
    Evaluate(network, TestSeed);
}

// Meteo synthetique variable mais reproductible ; ce n'est pas une prevision apprise par le MLP.
Weather Forecast(std::mt19937& random, int day)
{
    std::uniform_real_distribution<double> noise(-1, 1);
    return {std::clamp(24 + 7 * std::sin(day * .25) + noise(random) * 4, 5.0, 40.0), std::clamp(9 + 4 * std::sin(day * .4 + 1) + noise(random) * 2, 0.0, 16.0)};
}

// Point de depart commun aux strategies pour comparer leur comportement equitablement.
std::array<Plant, 3> InitialPlants()
{
    return {{{Species::Succulent, 35, 80, 20}, {Species::Leaf, 55, 80, 20}, {Species::Fruit, 65, 80, 20}}};
}

// Reference sans reseau : arrose quand l'humidite descend sous le seuil du profil.
double Rule(const Plant& plant)
{
    constexpr std::array<double, 3> thresholds{25, 45, 55};
    return plant.health > 0 && plant.moisture < thresholds[static_cast<std::size_t>(plant.species)] ? 25 : 0;
}

// Fait evoluer les jardins avec la meme meteo : IA/joueur, regle simple et aucun arrosage.
// Le MLP conseille ; Simulate calcule les effets reels du monde fictif. Jouer ne reentraine pas.
void Simulation(const NeuralNetwork& network, int days, unsigned seed, bool interactive)
{
    auto plants = InitialPlants(), baseline = plants, unattended = plants;
    std::array<double, 3> waterUsed{}, baselineWater{};
    std::mt19937 random(seed);
    std::cout << "\nJardin simule : " << days << " jours, graine meteo " << seed << ". Eau en points d'humidite (pas en ml).\n";
    if (interactive)
    {
        std::cout << "Chaque jour : Entree = conseil IA ; trois doses 0/10/25 = choix manuel ; q = quitter.\n";
    }

    int completed = 0;
    for (int day = 1; day <= days; ++day)
    {
        const auto weather = Forecast(random, day);
        std::array<double, 3> doses{};
        std::cout << "\nJour " << day << " | " << weather.temperature << " C | lumiere " << weather.light << " h\n";
        for (std::size_t i = 0; i < plants.size(); ++i)
        {
            doses[i] = ChooseWater(network, plants[i], weather);
            const auto predicted = network.Predict(Inputs(plants[i], weather, doses[i]));
            std::cout << std::setw(11) << Name(plants[i].species) << " | humidite " << std::setw(6) << plants[i].moisture
                << " | sante " << std::setw(6) << plants[i].health << " | conseil +" << std::setw(2) << doses[i]
                << " | humidite prevue " << std::clamp(predicted[0] * 100, 0.0, 100.0)
                << " | variation sante prevue " << (plants[i].health == 0 ? 0.0 :
                    std::clamp(plants[i].health + std::clamp(predicted[1] * 12, -12.0, 3.0), 0.0, 100.0) - plants[i].health) << '\n';
        }

        if (interactive)
        {
            for (;;)
            {
                std::cout << "Arrosage (Succulente Feuillage Fruit) > " << std::flush;
                std::string line;
                if (!std::getline(std::cin, line) || line == "q")
                {
                    return;
                }

                if (line.empty())
                {
                    break;
                }

                std::istringstream input(line);
                std::array<double, 3> manual{};
                std::string extra;

                if ((input >> manual[0] >> manual[1] >> manual[2]) && !(input >> extra) && std::all_of(manual.begin(), manual.end(), [](double v) { return std::find(Doses.begin(), Doses.end(), v) != Doses.end(); }))
                {
                    doses = manual;
                    break;
                }

                std::cout << "Saisir trois doses parmi 0, 10, 25 ; par exemple : 0 10 25.\n";
            }
        }

        for (std::size_t i = 0; i < plants.size(); ++i)
        {
            const auto outcome = Simulate(plants[i], weather, doses[i]);
            Advance(plants[i], outcome);
            waterUsed[i] += doses[i];
            const double ruleWater = Rule(baseline[i]);
            Advance(baseline[i], Simulate(baseline[i], weather, ruleWater));
            baselineWater[i] += ruleWater;
            Advance(unattended[i], Simulate(unattended[i], weather, 0));
            std::cout << "  " << Name(plants[i].species) << " : eau +" << doses[i] << " -> humidite " << plants[i].moisture << ", sante " << plants[i].health << (plants[i].health == 0 ? " (morte)" : "") << '\n';
        }

        ++completed;
    }

    std::cout << "\nBilan apres " << completed << " jours, meme meteo et memes etats initiaux pour les trois strategies.\n" << (interactive ? "Jardin pilote (tes choix ou IA)" : "Jardin pilote par IA") << " / regle d'humidite / sans arrosage\n";
    for (std::size_t i = 0; i < plants.size(); ++i)
    {
        std::cout << Name(plants[i].species) << " : sante " << plants[i].health << " / " << baseline[i].health << " / " << unattended[i].health << " ; eau " << waterUsed[i] << " / " << baselineWater[i] << " / 0\n";
    }
}

// Lit un entier de commande en controlant les caracteres et l'intervalle autorise.
unsigned Number(const char* text, unsigned low, unsigned high)
{
    const std::string value(text);
    if (value.empty() || !std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; }))
    {
        throw std::invalid_argument("Argument numerique entier attendu.");
    }

    const auto result = std::stoul(value);
    if (result < low || result > high)
    {
        throw std::invalid_argument("Argument numerique hors limites.");
    }

    return static_cast<unsigned>(result);
}

// Resume les commandes disponibles sans lancer de simulation ni d'apprentissage.
void Help()
{
    std::cout << "Jardin intelligent C++ - simulation pedagogique, pas de capteurs requis\n"
        << "Sans arguments : entrainer/charger jardin-modele, puis simuler 30 jours.\n"
        << "--garden demo [dossier-modele] : meme demonstration\n"
        << "--garden train nouveau-dossier [epoques 1..5000] : apprendre depuis zero\n"
        << "--garden resume modele-source nouveau-dossier [epoques 1..5000] : continuer depuis les poids appris\n"
        << "train/resume : 350 epoques maximum par defaut, arret anticipe sur validation.\n"
        << "--garden simulate modele [jours 1..90] [graine 0..1000000]\n"
        << "--garden play modele [jours 1..90] [graine 0..1000000] : choisir l'arrosage\n"
        << "--garden evaluate modele [graine] : mesurer l'erreur sur 450 situations\n"
        << "Dans play : Entree = IA, ou trois doses 0/10/25, ou q pour quitter.\n"
        << "Voir JARDIN-LIRE-MOI.txt. Les anciennes demos restent accessibles avec --demo.\n";
}
}

// Interprete les sous-commandes du jardin ; l'application principale traite les exceptions.
int Run(int argc, char* argv[])
{
    std::cout << std::fixed << std::setprecision(3);
    const std::string command = argc == 1 ? "demo" : argc >= 3 ? argv[2] : "help";
    if ((command == "help" || command == "--help") && argc <= 3)
    {
        Help();
        return 0;
    }

    if (command == "demo" && (argc == 1 || argc == 3 || argc == 4))
    {
        const fs::path folder = argc == 4 ? argv[3] : "jardin-modele";
        if (!fs::exists(folder))
        {
            Train(folder);
        }

        else
        {
            std::cout << "Chargement du jardin deja entraine : " << folder.string() << '\n';
        }

        Simulation(Load(folder), 30, 5050, false);
        return 0;
    }

    if (command == "train" && (argc == 4 || argc == 5))
    {
        Train(argv[3], {}, argc == 5 ? Number(argv[4], 1, 5000) : 350);
        return 0;
    }

    if (command == "resume" && (argc == 5 || argc == 6))
    {
        Train(argv[4], argv[3], argc == 6 ? Number(argv[5], 1, 5000) : 350);
        return 0;
    }

    if ((command == "simulate" || command == "play") && argc >= 4 && argc <= 6)
    {
        const int days = argc >= 5 ? static_cast<int>(Number(argv[4], 1, 90)) : 30;
        const unsigned seed = argc == 6 ? Number(argv[5], 0, 1000000) : 5050;
        Simulation(Load(argv[3]), days, seed, command == "play");
        return 0;
    }

    if (command == "evaluate" && (argc == 4 || argc == 5))
    {
        const unsigned seed = argc == 5 ? Number(argv[4], 0, 1000000) : TestSeed;
        if (seed == TrainSeed || seed == ValidationSeed)
        {
            throw std::invalid_argument("Utiliser une graine distincte de 1101 et 2202 pour l'evaluation.");
        }

        Evaluate(Load(argv[3]), seed);
        return 0;
    }

    throw std::invalid_argument("Commande jardin invalide : utiliser --garden help.");
}
}
