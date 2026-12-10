#include "ValueDataset.h"
#include "ValueModel.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>

namespace
{

// Meme echelle que la valeur MCTS : -1 defaite, +1 victoire du joueur au trait.
// L'exactitude du signe n'est PAS un taux de victoire en match.
struct Metrics
{
    double mse=0,accuracy=0;
};

template<class Predict>
Metrics measure(const std::vector<TrainingSample>& samples, Predict predict)
{
    Metrics result;
    for (const auto& sample : samples)
    {
        const double value=predict(sample.inputs), target=sample.expected[0];
        result.mse+=(value-target)*(value-target);
        result.accuracy+=(value>=0)==(target>0) ? 1.0 : 0.0;
    }

    result.mse/=samples.size(); result.accuracy/=samples.size();
    return result;
}

// Verifier aussi les rapports : un modele sans provenance serait difficile a comparer.
void write(const std::filesystem::path& path, const std::string& content)
{
    std::ofstream file(path);
    file<<content;
    file.close();
    if (!file)
    {
        throw std::runtime_error("Could not write " + path.string());
    }
}
}

int main(int argc, char* argv[])
{
    using namespace quoridor;
    try
    {
        // Le CSV historique reste compatible. L'autojeu utilise un autre schema
        // et un reseau neuf : les poids HF12 ne sont pas compatibles avec 141 entrees.
        const bool selfplay = argc>1 && std::string(argv[1])=="--selfplay";
        if (selfplay)
        {
            --argc;
            ++argv;
        }

        if (argc < 3 || argc>4)
        {
            throw std::invalid_argument("Usage: TrainValue [--selfplay] dataset NEW_model_directory [epochs=60]");
        }

        const std::filesystem::path output=argv[2];
        if (std::filesystem::exists(output))
        {
            throw std::runtime_error("Choose a NEW model directory (no overwrite)");
        }

        int epochs=60;
        if (argc==4)
        {
            std::size_t end=0;
            epochs=std::stoi(argv[3],&end);
            if (argv[3][end] != '\0' || epochs < 1 || epochs>500)
            {
                throw std::invalid_argument("Epochs must be in [1,500]");
            }
        }

        auto dataset=selfplay ? loadSelfPlayDataset(argv[1]) : loadValueDataset(argv[1]);
        constexpr unsigned Seed=2026;
        std::mt19937 random(Seed);
        // Les doublons sont deja retires. Une partie entiere appartient a un seul
        // groupe, sinon les positions voisines donneraient un test trop optimiste.
        std::shuffle(dataset.games.begin(),dataset.games.end(),random);
        const auto holdout=(dataset.games.size()+9)/10;
        const auto trainGames=dataset.games.size()-2*holdout;
        std::vector<TrainingSample> train, validation, test;
        std::ostringstream splits;
        splits<<"game_id,partition\n";
        for (std::size_t i=0;i<dataset.games.size();++i)
        {
            auto& destination=i<trainGames ? train : (i<trainGames+holdout ? validation : test);
            const auto& game=dataset.games[i];
            destination.insert(destination.end(),game.samples.begin(),game.samples.end());
            splits<<game.id<<','<<(i<trainGames ? "train" : (i<trainGames+holdout ? "validation" : "test"))<<'\n';
        }

        std::cout<<dataset.originalGames<<" games -> "<<dataset.games.size()<<" distinct; " <<trainGames<<'/'<<holdout<<'/'<<holdout<<" train/validation/test\n";
        NeuralNetwork network({selfplay ? 141u : 12u,selfplay ? 64u : 32u,16,1},{Activation::Tanh,Activation::Tanh,Activation::Tanh},Loss::SquaredError,Seed);
        auto best=network;
        double bestLoss=network.MeanLoss(validation);
        int bestEpoch=0;
        TrainingOptions options;
        options.maxEpochs=1; options.batchSize=64; options.learningRate=0.03; options.targetLoss=0;
        std::ostringstream history;
        history<<"epoch,train_mse,validation_mse\n";
        // Seule la validation choisit les poids et l'arret anticipe. Le test reste
        // reserve au bilan final ; aucune decision d'apprentissage ne l'utilise.
        for (int epoch=1;epoch<=epochs;++epoch)
        {
            options.shuffleSeed=Seed+static_cast<unsigned>(epoch);
            const auto result=network.Fit(train,options);
            const double loss=network.MeanLoss(validation);
            history<<epoch<<','<<2*result.loss<<','<<2*loss<<'\n';
            if (loss<bestLoss)
            {
                best=network;
                bestLoss=loss;
                bestEpoch=epoch;
            }

            std::cout<<"Epoch "<<epoch<<" train MSE="<<2*result.loss<<" validation MSE="<<2*loss<<std::endl;
            if (epoch - bestEpoch >= 12)
            {
                break;
            }
        }

        auto predict=[&](const std::vector<double>& x)
        {
            return best.Predict(x)[0];
        };

        const auto trainMetrics=measure(train,predict), valMetrics=measure(validation,predict), testMetrics=measure(test,predict);
        const auto baseline=measure(test,[](const std::vector<double>& x) { return std::tanh(0.18*20*(x[1]-x[0])+0.03*10*(x[3]-x[4])); });
        std::ostringstream report;
        report<<(selfplay ? "FULL141 absolute coordinates; topology 141-64-16-1, tanh, squared error\n" : "HF12 absolute coordinates; topology 12-32-16-1, tanh, squared error\n")
              <<"Seed="<<Seed<<" batch=64 learningRate=0.03 patience=12 maxEpochs="<<epochs<<" selectedEpoch="<<bestEpoch<<'\n'
              <<"Original games="<<dataset.originalGames<<" rows="<<dataset.originalRows<<" duplicate games removed="<<dataset.duplicateGames<<'\n'
              <<"Distinct games="<<dataset.games.size()<<" split="<<trainGames<<'/'<<holdout<<'/'<<holdout<<'\n';

        auto row=[&](const char* name, std::size_t count, Metrics m)
        {
            report<<name<<" rows="<<count<<" MSE="<<m.mse<<" signAccuracy="<<m.accuracy<<'\n';
        };

        row("Train",train.size(),trainMetrics);
        row("Validation",validation.size(),valMetrics);
        row("Test MLP",test.size(),testMetrics);
        row("Test distance heuristic",test.size(),baseline);

        if (selfplay)
        {
            report << "Full board replay validated by GameState. Only completed wins; interrupted games excluded.\n"
                "Fresh weights; candidate never replaces the incumbent automatically.\n";
        }

        else
        {
            report << "No wall positions. Outcome convention inferred from alternating labels and final winning move.\n"
                "Excluded inputs: game_id, turn, game_phase, all move/action/progress columns, label.\n"
                "Sign accuracy is not a match win rate. Compare agents in matches before claiming improvement.\n"
                "See data/README.txt for dataset provenance and SHA256.\n";
        }

        report<<"Source="<<std::filesystem::absolute(argv[1]).string()<<'\n';

        ValueModel(best).save(output);
        write(output/"training.txt",report.str()); write(output/"split.csv",splits.str()); write(output/"history.csv",history.str());
        std::cout<<report.str()<<"Saved: "<<output.string()<<'\n';
        return 0;
    }

    catch (const std::exception& e)
    {
        std::cerr<<"TrainValue: "<<e.what()<<'\n';
        return 1;
    }
}