#pragma once

#include <cstddef>
#include <random>
#include <filesystem>
#include <functional>
#include <vector>
#include <span>

// Transformation appliquee apres la somme ponderee d'un neurone.
// Les activations non lineaires permettent d'apprendre autre chose qu'une fonction affine.
// Softmax traite toute une couche pour produire une distribution de probabilites.
enum class Activation
{
    Sigmoid,
    Tanh,
    ReLU,
    Linear,
    Softmax
};

// Fonction de perte : mesure l'ecart entre prediction et cible.
// SquaredError = demi-somme des erreurs au carre ; CrossEntropy accompagne Softmax.
enum class Loss
{
    SquaredError,
    CrossEntropy
};

// Un exemple supervise : les entrees x et la reponse attendue y, connue a l'entrainement.
struct TrainingSample
{
    std::vector<double> inputs;
    std::vector<double> expected;
};

// Reglages de la descente de gradient ; ils ne font pas partie des poids appris.
struct TrainingOptions
{
    // Une epoque parcourt tous les exemples ; batchSize exemples partagent une mise a jour.
    std::size_t maxEpochs = 20000;
    std::size_t batchSize = 4;

    // learningRate (eta) regle le pas ; targetLoss est un seuil sur la perte d'APPRENTISSAGE.
    double learningRate = 0.5;
    double targetLoss = 0.001;

    // Graine du melange des exemples, independante de celle d'initialisation des poids.
    unsigned int shuffleSeed = 123;
};

// Bilan de Fit : epoques effectuees, perte finale et indication du seuil atteint.
struct TrainingResult
{
    std::size_t epochs = 0;
    double loss = 0.0;
    bool targetReached = false;
};

// MLP dense : chaque neurone est relie a toutes les sorties de la couche precedente.
// Lecture conseillee dans le .cpp : Forward -> SampleLoss -> AccumulateGradient -> TrainBatch -> Fit.
class NeuralNetwork
{
public:
    // Version simple : sigmoid partout et perte quadratique. Ex. {2, 4, 1} pour XOR.
    explicit NeuralNetwork(const std::vector<std::size_t>& topology, unsigned int seed = 42);

    // Une activation par couche calculee (pas pour l'entree). seed fixe les poids initiaux.
    NeuralNetwork(const std::vector<std::size_t>& topology, const std::vector<Activation>& activations, Loss loss, unsigned int seed = 42);

    // Inference seule : calcule les sorties sans apprendre ni modifier les poids.
    // Sortie scalaire pour le jeu. Les tampons ne sont pas partages entre threads.
    double PredictScalar(std::span<const double> inputs) const;
    std::vector<double> Predict(const std::vector<double>& inputs) const;

    // Une mise a jour sur un exemple ; renvoie la perte AVANT cette correction.
    double Train(const std::vector<double>& inputs, const std::vector<double>& expected, double learningRate);
    // Une correction avec le gradient moyen du lot ; renvoie sa perte moyenne avant correction.
    double TrainBatch(const std::vector<TrainingSample>& samples, double learningRate);
    // Evaluation sans apprentissage : moyenne des pertes sur les exemples fournis.
    double MeanLoss(const std::vector<TrainingSample>& samples) const;

    // Organise les epoques et mini-lots ; progress recoit (epoque, perte), dont l'etat initial a 0.
    TrainingResult Fit(const std::vector<TrainingSample>& samples, const TrainingOptions& options = {}, const std::function<void(std::size_t, double)>& progress = {});

    // Tailles des couches, entree comprise ; ex. {8, 32, 16, 2} pour le jardin.
    std::vector<std::size_t> Topology() const;
    // Activations des seules couches calculees, dans l'ordre de propagation.
    const std::vector<Activation>& Activations() const
    {
        return activationTypes;
    }

    // Perte utilisee par l'entrainement et l'evaluation.
    Loss LossFunction() const
    {
        return lossType;
    }

    // Ecrit l'architecture et les parametres appris, pas les donnees ni l'etat de Fit.
    void Save(const std::filesystem::path& path) const;
    // Reconstruit le reseau depuis un fichier valide, y compris les anciens modeles v1.
    static NeuralNetwork Load(const std::filesystem::path& path);

private:
    // Un neurone calcule z = somme_i(w_i * a_i) + b, puis a = activation(z).
    struct Neuron
    {
        // weights[i] multiplie la sortie i de la couche precedente.
        std::vector<double> weights;
        // Le biais decale z independamment des entrees ; il est lui aussi appris.
        double bias = 0.0;
    };

    // Neurones recevant tous le meme vecteur d'entree.
    using Layer = std::vector<Neuron>;

    // layers exclut l'entree : layers[0] est la premiere couche calculee.
    std::size_t inputCount;
    std::vector<Layer> layers;
    std::vector<Activation> activationTypes;
    Loss lossType = Loss::SquaredError;

    void ComputeLayer(std::size_t l, std::span<const double> previous, std::vector<double>& current, std::vector<double>* outputLogits) const;
    static double Sigmoid(double value);
    static double Activate(double value, Activation type);
    static double Derivative(double activation, Activation type);

    static void ValidateConfiguration(const std::vector<std::size_t>& topology, const std::vector<Activation>& activations, Loss loss);
    std::vector<std::vector<double>> Forward(const std::vector<double>& inputs, std::vector<double>* outputLogits = nullptr) const;
    double SampleLoss(const std::vector<double>& output, const std::vector<double>& expected, const std::vector<double>& logits) const;
    void ValidateSample(const TrainingSample& sample) const;
    // Ajoute les derivees d'un exemple au gradient du lot, sans modifier les poids.
    // Les details de la regle de la chaine sont expliques au-dessus de l'implementation.
    double AccumulateGradient(const TrainingSample& sample, std::vector<Layer>& gradient) const;
};