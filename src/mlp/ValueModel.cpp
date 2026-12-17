#include "ValueModel.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace quoridor
{
namespace
{
// A changer si l'ordre, les unites, la perspective ou la normalisation changent.
constexpr const char* Schema = "QUORIDOR_VALUE_HF12_ABSOLUTE_V1";
constexpr const char* FullSchema = "QUORIDOR_VALUE_FULL141_ABSOLUTE_V1";
constexpr std::array<double, 12> Scales{{20,20,20,10,10,10,8,8,8,8,8,8}};
}

static RawValueFeatures normalized(const RawValueFeatures& raw)
{
    for (double value : raw)
    {
        if (!std::isfinite(value))
        {
            throw std::invalid_argument("Non-finite value feature");
        }
    }

    auto range = [&](int i, double low, double high)
    {
        if (raw[i] < low || raw[i] > high)
        {
            throw std::invalid_argument("Value feature outside board bounds");
        }
    };

    range(0,0,80); range(1,0,80);
    range(3,0,10); range(4,0,10);
    for (int i = 6; i < 12; ++i)
    {
        range(i, 0, 8);
    }

    // Verifier les colonnes derivees detecte aussi une inversion ligne/colonne
    // ou un changement de convention du CSV avant de commencer l'apprentissage.
    if (std::abs(raw[2] - (raw[1] - raw[0])) > 1e-9
        || std::abs(raw[5] - (raw[3] - raw[4])) > 1e-9
        || std::abs(raw[10] - (std::abs(raw[6] - 4) + std::abs(raw[7] - 4))) > 1e-9
        || std::abs(raw[11] - (std::abs(raw[8] - 4) + std::abs(raw[9] - 4))) > 1e-9)
    {
        throw std::invalid_argument("Inconsistent derived value features");
    }

    RawValueFeatures result;
    for (std::size_t i = 0; i < 12; ++i)
    {
        result[i] = raw[i] / Scales[i];
    }

    return result;
}

std::vector<double> normalizeValueFeatures(const RawValueFeatures& raw)
{
    const auto data=normalized(raw);
    return {data.begin(),data.end()};
}

// Memes 12 valeurs que les colonnes *_before, avant de choisir un coup.
// BFS ignore les pions ; row=y, col=x ; centre=distance de Manhattan a (4,4).
RawValueFeatures valueFeatures(const GameState& state)
{
    if (state.turn < 0 || state.turn > 1)
    {
        throw std::invalid_argument("Invalid player to move");
    }

    const int me=state.turn, other=1-me;
    const double d=state.distanceToGoal(me), od=state.distanceToGoal(other);
    const auto p=state.pawns[me], q=state.pawns[other];
    return {{d,od,od-d,static_cast<double>(state.wallsLeft[me]),static_cast<double>(state.wallsLeft[other]),
             static_cast<double>(state.wallsLeft[me]-state.wallsLeft[other]),
             static_cast<double>(p.y),static_cast<double>(p.x),static_cast<double>(q.y),static_cast<double>(q.x),
             static_cast<double>(std::abs(p.x-4)+std::abs(p.y-4)),
             static_cast<double>(std::abs(q.x-4)+std::abs(q.y-4))}};
}

// Encodage commun aux journaux et au jeu. Les 141 entrees tiennent sur la pile.
static std::array<double,141> encodeFull(const GameState& state)
{
    std::array<double,141> features;
    const auto base=normalized(valueFeatures(state));
    std::copy(base.begin(),base.end(),features.begin());
    features[12]=state.turn;
    for (int bit=0;bit<64;++bit)
    {
        features[13+bit]=static_cast<double>((state.horizontal>>bit)&1);
        features[77+bit]=static_cast<double>((state.vertical>>bit)&1);
    }

    return features;
}

std::vector<double> fullValueFeatures(const GameState& state)
{
    const auto data=encodeFull(state);
    return {data.begin(),data.end()};
}

ValueModel::ValueModel(NeuralNetwork valueNetwork) : network(std::move(valueNetwork))
{
    const auto topology=network.Topology();
    fullBoard = topology.front() == 141;
    if ((!fullBoard && topology.front() != 12) || topology.back() != 1 || network.Activations().back() != Activation::Tanh || network.LossFunction() != Loss::SquaredError)
    {
        throw std::invalid_argument("Expected 12 or 141 inputs and one tanh value output");
    }
}

ValueModel ValueModel::load(const std::filesystem::path& directory)
{
    std::ifstream metadata(directory / "value.meta");
    std::string schema, extra;
    if (!(metadata >> schema) || (schema != Schema && schema != FullSchema) || (metadata >> extra))
    {
        throw std::runtime_error("Missing/incompatible value.meta (HF12 or FULL141 required)");
    }

    ValueModel result(NeuralNetwork::Load(directory / "network.nn"));
    if (result.fullBoard != (schema == FullSchema))
    {
        throw std::runtime_error("Model schema and input count disagree");
    }

    return result;
}

// Le dossier doit etre nouveau : ne pas ecraser silencieusement un modele valide.
void ValueModel::save(const std::filesystem::path& directory) const
{
    if (std::filesystem::exists(directory))
    {
        throw std::runtime_error("Model directory already exists");
    }

    std::filesystem::create_directories(directory);
    network.Save(directory / "network.nn");
    std::ofstream metadata(directory / "value.meta");
    metadata << (fullBoard ? FullSchema : Schema) << '\n';
    metadata.close();
    if (!metadata)
    {
        throw std::runtime_error("Could not write model metadata");
    }
}

double ValueModel::evaluate(const GameState& state) const
{
    // Une vraie fin de partie est connue, meme si le reseau la predit mal.
    if (state.winner() >= 0)
    {
        return state.winner() == state.turn ? 1.0 : -1.0;
    }

    const auto prediction=fullBoard ? network.PredictScalar(encodeFull(state))
                                    : network.PredictScalar(normalized(valueFeatures(state)));
    if (!std::isfinite(prediction))
    {
        throw std::runtime_error("Non-finite network prediction");
    }

    return std::clamp(prediction,-1.0,1.0);
}
}