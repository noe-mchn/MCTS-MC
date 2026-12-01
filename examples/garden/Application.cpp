#include "Application.h"
#include "NeuralNetwork.h"
#include "Garden.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

namespace
{
// Description d'une experience : architecture, donnees et reglages d'apprentissage.
struct Demo
{
    std::vector<std::size_t> topology;
    std::vector<Activation> activations;
    Loss loss = Loss::SquaredError;
    std::vector<TrainingSample> training;
    std::vector<TrainingSample> test;
    TrainingOptions options;
};

// Argmax : choisit la classe dont la sortie est la plus grande (vecteur non vide attendu).
std::size_t ClassOf(const std::vector<double>& values)
{
    return static_cast<std::size_t>(std::max_element(values.begin(), values.end()) - values.begin());
}

// Genere trois nuages de points avec un bruit gaussien, etiquetes par vecteurs one-hot.
// Des graines distinctes permettent de creer les ensembles d'apprentissage et de test.
std::vector<TrainingSample> MakeClasses(std::size_t perClass, unsigned int seed)
{
    const std::array<std::array<double, 2>, 3> centers{{{-.65, -.45}, {.65, -.45}, {0, .65}}};
    std::mt19937 generator(seed);
    std::normal_distribution<double> noise(0.0, .18);
    std::vector<TrainingSample> samples;
    for (std::size_t c = 0; c < centers.size(); ++c)
    {
        for (std::size_t i = 0; i < perClass; ++i)
        {
            std::vector<double> target(3, 0.0);
            target[c] = 1.0;
            samples.push_back({{centers[c][0] + noise(generator), centers[c][1] + noise(generator)}, target});
        }
    }

    return samples;
}

// Configure XOR, la regression ou la classification. Les activations de sortie et la perte
// correspondent a la tache ; les exemples de test sont distincts, sauf la table complete de XOR.
Demo MakeDemo(const std::string& name)
{
    Demo demo;
    if (name == "xor")
    {
        demo.topology = {2, 4, 1};
        demo.activations = {Activation::Sigmoid, Activation::Sigmoid};
        demo.training = {{{0, 0}, {0}}, {{0, 1}, {1}}, {{1, 0}, {1}}, {{1, 1}, {0}}};
        demo.options.batchSize = 2;
        demo.options.targetLoss = .0005;
    }

    else if (name == "regression")
    {
        demo.topology = {1, 8, 1};
        demo.activations = {Activation::Tanh, Activation::Linear};
        auto target = [](double x)
        {
            return 2.0 * x + .5 + .3 * std::sin(3.0 * x);
        };

        for (int i = 0; i <= 50; ++i)
        {
            const double x = -1.0 + 2.0 * i / 50.0;
            demo.training.push_back({{x}, {target(x)}});
        }

        for (int i = 0; i < 50; ++i)
        {
            const double x = -1.0 + 2.0 * (i + .5) / 50.0;
            demo.test.push_back({{x}, {target(x)}});
        }

        demo.options.batchSize = 8;
        demo.options.learningRate = .03;
        demo.options.maxEpochs = 10000;
        demo.options.targetLoss = .0001;
    }

    else if (name == "classification")
    {
        demo.topology = {2, 8, 3};
        demo.activations = {Activation::ReLU, Activation::Softmax};
        demo.loss = Loss::CrossEntropy;
        demo.training = MakeClasses(60, 11);
        demo.test = MakeClasses(30, 29);
        demo.options.batchSize = 12;
        demo.options.learningRate = .05;
        demo.options.maxEpochs = 1500;
        demo.options.targetLoss = .025;
    }

    else
    {
        throw std::invalid_argument("Demo inconnue : choisir xor, regression ou classification.");
    }

    return demo;
}

// Mesure sans entrainer : MSE pour la regression, proportion correcte pour la classification.
// Avec une seule sortie, MSE = 2 * MeanLoss, car notre perte quadratique inclut un facteur 1/2.
void ShowMetrics(const NeuralNetwork& network, const std::vector<TrainingSample>& samples, const std::string& demo, const char* label)
{
    std::cout << label << " (" << samples.size() << " exemples) : ";
    if (demo == "regression")
    {
        std::cout << "MSE = " << 2.0 * network.MeanLoss(samples) << '\n';
    }

    else
    {
        std::size_t correct = 0;
        for (const auto& sample : samples)
        {
            const auto output = network.Predict(sample.inputs);
            if (demo == "xor")
            {
                correct += (output[0] >= .5) == (sample.expected[0] >= .5) ? 1 : 0;
            }

            else
            {
                correct += ClassOf(output) == ClassOf(sample.expected) ? 1 : 0;
            }
        }

        std::cout << correct << '/' << samples.size() << " corrects, cout = " << network.MeanLoss(samples) << '\n';
    }
}

// Charge ou entraine un reseau, controle sa compatibilite avec la demonstration,
// puis affiche les mesures et quelques predictions. Le mode --load ne modifie pas les poids.
void RunDemo(const std::string& name, bool load, const std::filesystem::path& path)
{
    const Demo demo = MakeDemo(name);
    NeuralNetwork network = load ? NeuralNetwork::Load(path) : NeuralNetwork(demo.topology, demo.activations, demo.loss, 42);
    const auto topology = network.Topology();

    if (topology.front() != demo.topology.front() || topology.back() != demo.topology.back() || network.LossFunction() != demo.loss || network.Activations().back() != demo.activations.back())
    {
        throw std::invalid_argument("Le modele charge ne correspond pas aux entrees/sorties de cette demo.");
    }

    std::cout << "\n=== " << name << " ===\nArchitecture : ";
    for (std::size_t i = 0; i < topology.size(); ++i)
    {
        std::cout << (i == 0 ? "" : " -> ") << topology[i];
    }

    std::cout << '\n';
    if (!load)
    {
        ShowMetrics(network, demo.training, name, "Avant apprentissage");
        const auto result = network.Fit(demo.training, demo.options, [](std::size_t epoch, double loss)
        {
            if (epoch % 1000 == 0)
            {
                std::cout << "Epoque " << std::setw(5) << epoch << " | cout : " << loss << '\n';
            }
        });

        std::cout << (result.targetReached ? "Objectif atteint" : "Limite d'epoques atteinte") << " apres " << result.epochs << " epoques.\n";
        network.Save(path);
        std::cout << "Sauvegarde : " << std::filesystem::absolute(path).string() << '\n';
    }

    else
    {
        std::cout << "Modele charge sans nouvel entrainement.\n";
    }

    ShowMetrics(network, demo.training, name, "Apprentissage");
    if (!demo.test.empty())
    {
        ShowMetrics(network, demo.test, name, "Test (jamais presente a Fit)");
    }

    else
    {
        std::cout << "XOR : les quatre cas sont appris ; pas de jeu de test distinct.\n";
    }

    const auto& examples = demo.test.empty() ? demo.training : demo.test;
    for (std::size_t i = 0; i < (std::min)(std::size_t{4}, examples.size()); ++i)
    {
        const auto& sample = examples[i];
        std::cout << "  Entree : ";
        for (double value : sample.inputs)
        {
            std::cout << value << ' ';
        }

        std::cout << " | sortie : ";
        for (double value : network.Predict(sample.inputs))
        {
            std::cout << value << ' ';
        }

        std::cout << " | cible : ";
        for (double value : sample.expected)
        {
            std::cout << value << ' ';
        }

        std::cout << '\n';
    }
}
}

// Ancienne logique de main : route les commandes vers le jardin ou les demonstrations.
// Centralise aussi l'affichage des exceptions et les codes de retour du programme.
int Application::Run(int argc, char* argv[])
{
    try
    {
        if (argc == 1 || (argc >= 2 && std::string(argv[1]) == "--garden")) return Garden::Run(argc, argv);
        std::string demo = "xor";
        std::filesystem::path path;
        bool load = false;
        bool actionSet = false;
        bool demoSet = false;
        for (int i = 1; i < argc; ++i)
        {
            const std::string option = argv[i];
            if (option == "--help" && argc == 2)
            {
                std::cout << "--garden help : entrainer et simuler le jardin intelligent.\n"
                          << "Sans arguments : demonstration du jardin (apprentissage au premier lancement).\n"
                          << "--demo xor|regression|classification|all\n"
                          << "--train fichier : entrainer et sauvegarder (remplace le fichier)\n"
                          << "--load fichier  : charger sans entrainer\n"
                          << "Exemple : Neuronne.exe --demo regression --train regression.nn\n"
                          << "          Neuronne.exe --demo regression --load regression.nn\n";
                return 0;
            }

            if (i + 1 >= argc)
            {
                throw std::invalid_argument("Argument manquant ; utiliser --help.");
            }

            if (option == "--demo" && !demoSet)
            {
                demo = argv[++i];
                demoSet = true;
            }

            else if ((option == "--train" || option == "--load") && !actionSet)
            {
                load = option == "--load";
                path = argv[++i];
                actionSet = true;
            }

            else
            {
                throw std::invalid_argument("Argument inconnu ou repete ; utiliser --help.");
            }
        }

        std::cout << std::fixed << std::setprecision(6);
        if (demo == "all")
        {
            if (actionSet)
            {
                throw std::invalid_argument("--demo all utilise un fichier par demonstration, sans --train/--load.");
            }

            for (const std::string name : {"xor", "regression", "classification"})
            {
                RunDemo(name, false, name + ".nn");
            }
        }

        else
        {
            RunDemo(demo, load, path.empty() ? std::filesystem::path(demo + ".nn") : path);
        }

        return 0;
    }

    catch (const std::exception& error)
    {
        std::cerr << "Erreur : " << error.what() << '\n';
        return 1;
    }
}

