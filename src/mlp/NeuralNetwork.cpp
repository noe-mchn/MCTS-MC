#include "NeuralNetwork.h"

#include <cmath>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <numeric>
#include <stdexcept>
#include <string>

// Delegue au constructeur configurable avec sigmoid sur toutes les couches et perte quadratique.
NeuralNetwork::NeuralNetwork(const std::vector<std::size_t>& topology, unsigned int seed)
    : NeuralNetwork(topology, std::vector<Activation>(topology.empty() ? 0 : topology.size() - 1, Activation::Sigmoid), Loss::SquaredError, seed)
{
}

// Verifie que chaque couche calculee a son activation. Ici, softmax est reserve a la
// sortie et doit etre associe a CrossEntropy : le gradient de ce couple est traite a part.
void NeuralNetwork::ValidateConfiguration(const std::vector<std::size_t>& topology, const std::vector<Activation>& activations, Loss loss)
{
    if (topology.size() < 2 || activations.size() != topology.size() - 1)
    {
        throw std::invalid_argument("Il faut une activation par couche calculee.");
    }

    for (std::size_t l = 0; l < activations.size(); ++l)
    {
        const int type = static_cast<int>(activations[l]);
        if (type < 0 || type > static_cast<int>(Activation::Softmax) || (activations[l] == Activation::Softmax && l + 1 != activations.size()))
        {
            throw std::invalid_argument("Activation invalide ; softmax est reserve a la sortie.");
        }
    }

    if (loss != Loss::SquaredError && loss != Loss::CrossEntropy)
    {
        throw std::invalid_argument("Fonction de perte inconnue.");
    }

    if ((activations.back() == Activation::Softmax) != (loss == Loss::CrossEntropy) || (loss == Loss::CrossEntropy && topology.back() < 2))
    {
        throw std::invalid_argument("Utiliser softmax avec l'entropie croisee et au moins 2 sorties.");
    }
}

// Construit les couches denses et leurs connexions, apres controle des dimensions.
// Les poids aleatoires brisent la symetrie entre neurones ; les biais commencent a zero.
// Initialisation He uniforme pour ReLU (variance 2/fanIn), Xavier uniforme sinon
// (variance 2/(fanIn+fanOut)), pour limiter l'amplification ou l'attenuation initiale du signal.
NeuralNetwork::NeuralNetwork(const std::vector<std::size_t>& topology, const std::vector<Activation>& activations, Loss loss, unsigned int seed)
    : inputCount(0), activationTypes(activations), lossType(loss)
{
    ValidateConfiguration(topology, activations, loss);
    if (topology.size() < 2 || topology.size() > 64)
    {
        throw std::invalid_argument("L'architecture doit contenir entre 2 et 64 couches.");
    }

    for (const auto size : topology)
    {
        if (size == 0 || size > 65536)
        {
            throw std::invalid_argument("Une couche doit contenir entre 1 et 65536 neurones.");
        }
    }

    std::size_t parameters = 0;
    for (std::size_t l = 1; l < topology.size(); ++l)
    {
        if (topology[l] > (1000000 - parameters) / (topology[l - 1] + 1))
        {
            throw std::invalid_argument("Limite d'un million de parametres depassee.");
        }

        parameters += topology[l] * (topology[l - 1] + 1);
    }

    inputCount = topology.front();
    std::mt19937 generator(seed);
    for (std::size_t l = 1; l < topology.size(); ++l)
    {
        const double denominator = activationTypes[l - 1] == Activation::ReLU ? static_cast<double>(topology[l - 1]) : static_cast<double>(topology[l - 1]) + static_cast<double>(topology[l]);
        const double limit = std::sqrt(6.0 / denominator);
        std::uniform_real_distribution<double> randomWeight(-limit, limit);
        Layer layer(topology[l]);

        for (auto& neuron : layer)
        {
            neuron.weights.resize(topology[l - 1]);
            for (double& weight : neuron.weights)
            {
                weight = randomWeight(generator);
            }
        }

        layers.push_back(layer);
    }
}

// sigmoid(z) = 1/(1+exp(-z)), sortie entre 0 et 1.
// Deux expressions equivalentes selon le signe evitent de calculer exp d'un tres grand positif.
double NeuralNetwork::Sigmoid(double value)
{
    if (value >= 0.0)
    {
        return 1.0 / (1.0 + std::exp(-value));
    }

    const double exponential = std::exp(value);
    return exponential / (1.0 + exponential);
}

// Transforme une somme ponderee z en activation a = f(z).
// Softmax ne peut pas etre calcule neurone par neurone : il est applique dans Forward.
double NeuralNetwork::Activate(double value, Activation type)
{
    switch (type)
    {
    case Activation::Sigmoid:
        return Sigmoid(value);

    case Activation::Tanh:
        return std::tanh(value);

    case Activation::ReLU:
        return (std::max)(0.0, value);

    case Activation::Linear:
        return value;

    default:
        throw std::logic_error("Softmax s'applique au vecteur complet.");
    }
}

// Calcule f'(z), la pente de l'activation par rapport a sa somme ponderee.
// L'argument est a = f(z), PAS z : pour ces fonctions, a suffit a retrouver la derivee.
// Sigmoid : a*(1-a) ; tanh : 1-a*a ; ReLU : 1 si a>0, sinon 0 ; lineaire : 1.
// ReLU n'est pas derivable en zero : on choisit ici la convention f'(0)=0.
double NeuralNetwork::Derivative(double activation, Activation type)
{
    switch (type)
    {
    case Activation::Sigmoid:
        return activation * (1.0 - activation);

    case Activation::Tanh:
        return 1.0 - activation * activation;

    case Activation::ReLU:
        return activation > 0.0 ? 1.0 : 0.0;

    case Activation::Linear:
        return 1.0;

    default:
        throw std::logic_error("Utiliser le gradient combine softmax/entropie croisee.");
    }
}

// Propagation avant : pour chaque couche, z_j = b_j + somme_i(w_ji * a_precedent_i),
// puis a_j = f(z_j). Conserve toutes les activations pour la retropropagation.
// Convention d'indices : activations[0] = entrees ; activations[l+1] = sortie de layers[l].
// outputLogits recoit les z de la derniere couche, utiles au calcul stable de l'entropie croisee.
std::vector<std::vector<double>> NeuralNetwork::Forward(const std::vector<double>& inputs, std::vector<double>* outputLogits) const
{
    if (inputs.size() != inputCount)
    {
        throw std::invalid_argument("Nombre d'entrees incorrect.");
    }

    for (double input : inputs)
    {
        if (!std::isfinite(input))
        {
            throw std::invalid_argument("Les entrees doivent etre finies.");
        }
    }

    std::vector<std::vector<double>> activations{inputs};
    for (std::size_t l = 0; l < layers.size(); ++l)
    {
        std::vector<double> current;
        ComputeLayer(l,activations.back(),current,outputLogits);
        activations.push_back(std::move(current));
    }

    return activations;
}

// Meme ordre de calcul pendant le jeu et l'apprentissage, y compris Softmax.
void NeuralNetwork::ComputeLayer(std::size_t l, std::span<const double> previous, std::vector<double>& current, std::vector<double>* outputLogits) const
{
    const auto& layer = layers[l];
    current.clear();
    current.reserve(layer.size());
    for (const auto& neuron : layer)
    {
        double sum = neuron.bias;
        for (std::size_t i = 0; i < previous.size(); ++i)
        {
            sum += neuron.weights[i] * previous[i];
        }

        if (!std::isfinite(sum))
        {
            throw std::overflow_error("Somme non finie : normaliser les entrees ou les parametres.");
        }

        current.push_back(sum);
    }

    if (outputLogits && l + 1 == layers.size())
    {
        *outputLogits = current;
    }

    if (activationTypes[l] == Activation::Softmax)
    {
        // softmax(z)_j = exp(z_j-max(z)) / somme_k(exp(z_k-max(z))).
        // Soustraire le maximum ne change pas le resultat et evite les debordements.
        const double maximum = *std::max_element(current.begin(), current.end());
        double total = 0.0;
        for (double& value : current)
        {
            value = std::exp(value - maximum);
            total += value;
        }

        for (double& value : current)
        {
            value /= total;
        }
    }

    else
    {
        for (double& value : current)
        {
            value = Activate(value, activationTypes[l]);
        }
    }
}

// Seule la couche precedente est necessaire en inference. Apres le premier
// appel, les deux vecteurs conservent leur capacite pour chaque travailleur.
double NeuralNetwork::PredictScalar(std::span<const double> inputs) const
{
    if (inputs.size() != inputCount || layers.empty() || layers.back().size() != 1)
    {
        throw std::invalid_argument("Invalid scalar inference dimensions");
    }

    for (double value : inputs)
    {
        if (!std::isfinite(value))
        {
            throw std::invalid_argument("Non-finite network input");
        }
    }

    thread_local std::vector<double> buffers[2];
    for (std::size_t l=0;l<layers.size();++l)
    {
        auto& next=buffers[l%2];
        ComputeLayer(l,inputs,next,nullptr);
        inputs=next;
    }

    return inputs.front();
}

// Utilise la propagation avant et ne renvoie que la derniere couche : aucune mise a jour.
std::vector<double> NeuralNetwork::Predict(const std::vector<double>& inputs) const
{
    return Forward(inputs).back();
}

// Verifie dimensions, valeurs finies et compatibilite des cibles avec l'activation de sortie.
// En classification softmax, les cibles forment une distribution de somme 1 (souvent one-hot).
void NeuralNetwork::ValidateSample(const TrainingSample& sample) const
{
    if (sample.inputs.size() != inputCount)
    {
        throw std::invalid_argument("Nombre d'entrees incorrect.");
    }

    for (double value : sample.inputs)
    {
        if (!std::isfinite(value))
        {
            throw std::invalid_argument("Les entrees doivent etre finies.");
        }
    }

    if (sample.expected.size() != layers.back().size())
    {
        throw std::invalid_argument("Nombre de sorties attendues incorrect.");
    }

    double total = 0.0;
    const auto outputType = activationTypes.back();
    for (double value : sample.expected)
    {
        const bool invalidRange = ((outputType == Activation::Sigmoid || outputType == Activation::Softmax) && (value < 0.0 || value > 1.0)) || (outputType == Activation::Tanh && (value < -1.0 || value > 1.0)) || (outputType == Activation::ReLU && value < 0.0);
        if (!std::isfinite(value) || invalidRange)
        {
            throw std::invalid_argument("Cible non finie ou incompatible avec l'activation de sortie.");
        }

        total += value;
    }

    if (lossType == Loss::CrossEntropy && std::abs(total - 1.0) > 1e-9)
    {
        throw std::invalid_argument("Les cibles softmax doivent former une distribution de somme 1.");
    }
}

// Perte C pour UN exemple : 1/2 * somme_j((a_j-y_j)^2), ou -somme_j(y_j*log(p_j)).
// Le facteur 1/2 simplifie la derivee quadratique en a-y. On somme sur les sorties ;
// TrainBatch et MeanLoss font ensuite la moyenne sur les exemples, pas sur les neurones.
// Pour l'entropie croisee, log(p_j) est calcule depuis les logits (log-softmax),
// afin d'eviter log(0) lorsqu'une probabilite s'arrondit numeriquement a zero.
double NeuralNetwork::SampleLoss(const std::vector<double>& output, const std::vector<double>& expected, const std::vector<double>& logits) const
{
    double cost = 0.0;
    if (lossType == Loss::CrossEntropy)
    {
        const double maximum = *std::max_element(logits.begin(), logits.end());
        double exponentialSum = 0.0;
        for (double z : logits)
        {
            exponentialSum += std::exp(z - maximum);
        }

        const double logSum = std::log(exponentialSum);
        for (std::size_t j = 0; j < expected.size(); ++j)
        {
            if (expected[j] != 0.0)
            {
                cost += expected[j] * ((maximum - logits[j]) + logSum);
            }
        }
    }

    else
    {
        for (std::size_t j = 0; j < output.size(); ++j)
        {
            const double error = output[j] - expected[j];
            cost += 0.5 * error * error;
        }
    }

    if (!std::isfinite(cost))
    {
        throw std::overflow_error("Cout non fini : normaliser les donnees ou diminuer le taux.");
    }

    return cost;
}

// Retropropagation (backpropagation) : derive la perte C par rapport a chaque poids et biais.
// Un gradient indique comment C varie si on augmente legerement un parametre ;
// TrainBatch avance dans le sens OPPOSE a ce gradient pour chercher a reduire C.
// Notations : z = somme ponderee, a = f(z), y = cible, delta = dC/dz.
// La regle de la chaine propage les derivees de la sortie vers l'entree.
// gradient a la meme forme que layers, mais stocke des sommes de derivees, pas des poids.
// Les poids restent constants pendant ce calcul et pour tous les exemples du meme lot.
double NeuralNetwork::AccumulateGradient(const TrainingSample& sample, std::vector<Layer>& gradient) const
{
    const auto& expected = sample.expected;
    std::vector<double> logits;

    // 1. Recalcule les activations avec les poids actuels et garde les valeurs intermediaires.
    const auto activations = Forward(sample.inputs, &logits);
    std::vector<std::vector<double>> deltas(layers.size());
    const std::size_t last = layers.size() - 1;
    deltas[last].resize(expected.size());
    const double cost = SampleLoss(activations.back(), expected, logits);

    // 2. Delta de sortie : dC/dz = (dC/da) * f'(z) pour la perte quadratique.
    // Donc delta_j = (a_j-y_j)*f'(z_j).
    // Pour softmax + entropie croisee, le calcul vectoriel se simplifie en p_j-y_j.
    // La forme exacte p_j*somme(y)-y_j gere aussi la petite tolerance acceptee sur somme(y).
    const double targetSum = std::accumulate(expected.begin(), expected.end(), 0.0);

    for (std::size_t j = 0; j < expected.size(); ++j)
    {
        const double activation = activations.back()[j];
        const double error = activation - expected[j];
        deltas[last][j] = lossType == Loss::CrossEntropy ? activation * targetSum - expected[j] : error * Derivative(activation, activationTypes[last]);
    }

    // 3. Deltas caches : delta_l[j] = f'(z_l[j]) * somme_k(w_suivant[k][j]*delta_suivant[k]).
    // Chaque neurone influence tous les neurones suivants : leurs contributions s'ajoutent.
    // Le poids [k][j] relie le neurone j de cette couche au neurone k de la suivante.
    for (std::size_t next = last; next > 0; --next)
    {
        const std::size_t l = next - 1;
        deltas[l].resize(layers[l].size());
        for (std::size_t j = 0; j < layers[l].size(); ++j)
        {
            double influence = 0.0;
            for (std::size_t k = 0; k < layers[next].size(); ++k)
            {
                influence += layers[next][k].weights[j] * deltas[next][k];
            }

            const double activation = activations[l + 1][j];
            deltas[l][j] = influence * Derivative(activation, activationTypes[l]);
        }
    }

    for (std::size_t l = 0; l < layers.size(); ++l)
    {
        for (std::size_t j = 0; j < layers[l].size(); ++j)
        {
            // 4. Gradients des parametres : dC/dw_ji = delta_j * a_precedent_i ; dC/db_j = delta_j.
            // En effet, dz_j/dw_ji = a_precedent_i et dz_j/db_j = 1.
            // activations[l] est bien l'ENTREE de layers[l] ; sa sortie est activations[l+1].
            // += accumule la contribution de cet exemple dans le lot.
            auto& neuron = gradient[l][j];
            for (std::size_t i = 0; i < neuron.weights.size(); ++i)
            {
                neuron.weights[i] += deltas[l][j] * activations[l][i];
            }

            neuron.bias += deltas[l][j];
        }
    }

    return cost;
}

// Cas particulier de SGD : un seul exemple par mise a jour. Delegue au meme code que les lots.
double NeuralNetwork::Train(const std::vector<double>& inputs, const std::vector<double>& expected, double learningRate)
{
    return TrainBatch({{inputs, expected}}, learningRate);
}

// Une etape de descente de gradient mini-batch : pour m exemples et un parametre theta,
// theta_nouveau = theta_actuel - (learningRate/m) * somme_exemples(dC/dtheta).
// Le signe moins suit la direction de diminution locale ; un pas trop grand peut augmenter la perte.
// On calcule tous les gradients AVANT de changer les poids, sinon les exemples du lot
// ne seraient plus evalues avec le meme reseau. La perte renvoyee est celle d'avant correction.
double NeuralNetwork::TrainBatch(const std::vector<TrainingSample>& samples, double learningRate)
{
    if (samples.empty())
    {
        throw std::invalid_argument("Le lot ne peut pas etre vide.");
    }

    if (!std::isfinite(learningRate) || learningRate <= 0.0)
    {
        throw std::invalid_argument("Le taux d'apprentissage doit etre positif et fini.");
    }

    for (const auto& sample : samples)
    {
        ValidateSample(sample);
    }

    // Copie seulement pour obtenir les bonnes dimensions, puis met tous les accumulateurs a zero.
    auto gradient = layers;
    for (auto& layer : gradient)
    {
        for (auto& neuron : layer)
        {
            std::fill(neuron.weights.begin(), neuron.weights.end(), 0.0);
            neuron.bias = 0.0;
        }
    }

    double cost = 0.0;
    for (const auto& sample : samples)
    {
        cost += AccumulateGradient(sample, gradient) / static_cast<double>(samples.size());
    }

    // Prepare la correction sur une copie : en cas de valeur non finie, aucun poids du reseau
    // n'est partiellement modifie. La division par m moyenne les gradients du lot.
    auto updated = layers;
    const double scale = learningRate / static_cast<double>(samples.size());
    for (std::size_t l = 0; l < layers.size(); ++l)
    {
        for (std::size_t j = 0; j < layers[l].size(); ++j)
        {
            auto& neuron = updated[l][j];
            for (std::size_t i = 0; i < neuron.weights.size(); ++i)
            {
                neuron.weights[i] -= scale * gradient[l][j].weights[i];
                if (!std::isfinite(neuron.weights[i]))
                {
                    throw std::overflow_error("Poids non fini : diminuer le taux ou normaliser les entrees.");
                }
            }

            neuron.bias -= scale * gradient[l][j].bias;
            if (!std::isfinite(neuron.bias))
            {
                throw std::overflow_error("Biais non fini : diminuer le taux d'apprentissage.");
            }
        }
    }

    // Valide ensemble les nouveaux poids et biais seulement une fois toutes les valeurs verifiees.
    layers.swap(updated);
    return cost;
}

// Mesure la perte moyenne sans apprendre. Sert a suivre les progres et a evaluer des donnees separees.
double NeuralNetwork::MeanLoss(const std::vector<TrainingSample>& samples) const
{
    if (samples.empty())
    {
        throw std::invalid_argument("Le jeu de donnees ne peut pas etre vide.");
    }

    double loss = 0.0;
    for (const auto& sample : samples)
    {
        ValidateSample(sample);
        std::vector<double> logits;
        const auto values = Forward(sample.inputs, &logits);
        loss += SampleLoss(values.back(), sample.expected, logits) / static_cast<double>(samples.size());
    }

    return loss;
}

// Boucle d'apprentissage : melange les indices a chaque epoque, traite les mini-lots,
// y compris le dernier incomplet, puis mesure la perte sur toutes les donnees fournies.
// Arret sur seuil de perte d'apprentissage ou limite d'epoques. La validation et la
// restauration des meilleurs poids sont une responsabilite separee, geree dans GardenApp.cpp.
TrainingResult NeuralNetwork::Fit(const std::vector<TrainingSample>& samples, const TrainingOptions& options, const std::function<void(std::size_t, double)>& progress)
{
    if (options.maxEpochs == 0 || options.batchSize == 0 || !std::isfinite(options.targetLoss) || options.targetLoss < 0.0 || !std::isfinite(options.learningRate) || options.learningRate <= 0.0)
    {
        throw std::invalid_argument("Options d'entrainement invalides.");
    }

    TrainingResult result{0, MeanLoss(samples), false};
    std::vector<std::size_t> order(samples.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::mt19937 generator(options.shuffleSeed);

    if (progress)
    {
        progress(0, result.loss);
    }

    while (result.epochs < options.maxEpochs && result.loss > options.targetLoss)
    {
        std::vector<TrainingSample> batch;

        std::shuffle(order.begin(), order.end(), generator);
        for (std::size_t start = 0; start < order.size();)
        {
            const auto count = (std::min)(options.batchSize, order.size() - start);
            batch.clear();
            batch.reserve(count);
            for (std::size_t i = 0; i < count; ++i)
            {
                batch.push_back(samples[order[start + i]]);
            }

            TrainBatch(batch, options.learningRate);
            start += count;
        }

        ++result.epochs;
        result.loss = MeanLoss(samples);

        if (progress)
        {
            progress(result.epochs, result.loss);
        }
    }

    result.targetReached = result.loss <= options.targetLoss;
    return result;
}

// Reconstruit la liste des tailles en ajoutant l'entree, qui n'est pas stockee dans layers.
std::vector<std::size_t> NeuralNetwork::Topology() const
{
    std::vector<std::size_t> topology{inputCount};
    for (const auto& layer : layers)
    {
        topology.push_back(layer.size());
    }

    return topology;
}

// Serialise architecture, activations, perte, poids et biais en texte.
// max_digits10 permet de relire exactement les doubles ; la locale fixe le separateur decimal.
// Ni les exemples, ni le generateur de melange, ni la progression de Fit ne sont sauvegardes.
void NeuralNetwork::Save(const std::filesystem::path& path) const
{
    std::ofstream file(path);
    if (!file)
    {
        throw std::runtime_error("Impossible de creer le fichier modele.");
    }

    file.imbue(std::locale::classic());
    file << std::setprecision(std::numeric_limits<double>::max_digits10);
    const auto topology = Topology();
    file << "NEURONNE 2\n" << topology.size() << '\n';

    for (auto size : topology)
    {
        file << size << ' ';
    }

    file << '\n' << static_cast<int>(lossType) << '\n';
    for (auto type : activationTypes)
    {
        file << static_cast<int>(type) << ' ';
    }

    file << '\n';
    for (const auto& layer : layers)
    {
        for (const auto& neuron : layer)
        {
            for (double weight : neuron.weights)
            {
                file << weight << ' ';
            }

            file << neuron.bias << '\n';
        }
    }

    file.close();
    if (!file)
    {
        throw std::runtime_error("Echec de l'ecriture du modele.");
    }
}

// Valide le format et les tailles avant allocation, reconstruit le reseau puis remplace ses
// parametres initiaux par les valeurs du fichier. Rejette les donnees manquantes/non finies/en trop.
// Les fichiers v1 ne stockaient pas d'activations : ils correspondent a sigmoid + perte quadratique.
NeuralNetwork NeuralNetwork::Load(const std::filesystem::path& path)
{
    std::ifstream file(path);
    file.imbue(std::locale::classic());
    std::string magic;
    int version = 0;
    std::size_t count = 0;

    if (!(file >> magic >> version >> count) || magic != "NEURONNE" || (version != 1 && version != 2) || count < 2 || count > 64)
    {
        throw std::runtime_error("Fichier modele absent, invalide ou version incompatible.");
    }

    std::vector<std::size_t> topology(count);
    std::size_t parameters = 0;
    for (std::size_t l = 0; l < count; ++l)
    {
        if (!(file >> topology[l]) || topology[l] == 0 || topology[l] > 65536)
        {
            throw std::runtime_error("Architecture du fichier invalide.");
        }

        if (l > 0)
        {
            if (topology[l] > (1000000 - parameters) / (topology[l - 1] + 1))
            {
                throw std::runtime_error("Le modele depasse la limite d'un million de parametres.");
            }

            parameters += topology[l] * (topology[l - 1] + 1);
        }
    }

    std::vector<Activation> types(count - 1, Activation::Sigmoid);
    Loss loss = Loss::SquaredError;
    if (version == 2)
    {
        int value = 0;
        if (!(file >> value) || value < 0 || value > static_cast<int>(Loss::CrossEntropy))
        {
            throw std::runtime_error("Fonction de perte du fichier invalide.");
        }

        loss = static_cast<Loss>(value);
        for (auto& type : types)
        {
            if (!(file >> value) || value < 0 || value > static_cast<int>(Activation::Softmax))
            {
                throw std::runtime_error("Activation du fichier invalide.");
            }

            type = static_cast<Activation>(value);
        }
    }

    NeuralNetwork network(topology, types, loss);
    auto readValue = [&](double& value)
    {
        if (!(file >> value) || !std::isfinite(value))
        {
            throw std::runtime_error("Parametre manquant ou non fini dans le modele.");
        }
    };

    for (auto& layer : network.layers)
    {
        for (auto& neuron : layer)
        {
            for (double& weight : neuron.weights)
            {
                readValue(weight);
            }

            readValue(neuron.bias);
        }
    }

    file >> std::ws;
    if (!file.eof())
    {
        throw std::runtime_error("Donnees inattendues apres les parametres du modele.");
    }

    return network;
}