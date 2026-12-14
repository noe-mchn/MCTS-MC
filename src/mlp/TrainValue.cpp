#include "ValueDataset.h"
#include "ValueModel.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>

namespace
{
using namespace quoridor;
void write(const std::filesystem::path& path, const std::string& content)
{
    std::ofstream file(path); file<<content; file.close();
    if (!file) throw std::runtime_error("Could not write "+path.string());
}
int integer(const std::string& text, int low, int high)
{
    std::size_t end=0; const int n=std::stoi(text,&end);
    if (end!=text.size() || n<low || n>high) throw std::invalid_argument("Invalid integer: "+text);
    return n;
}
// La trajectoire complete identifie une partie sans collision de hash.
// Une partition sauvegardee prime toujours sur un nouveau tirage aleatoire.
using Partitions=std::map<std::string,std::string>;
bool validPartition(const std::string& p) { return p=="train" || p=="validation" || p=="test"; }
void readPartitions(const std::filesystem::path& path, Partitions& partitions)
{
    std::ifstream file(path); std::string line;
    if (!std::getline(file,line) || line!="QUORIDOR_PARTITIONS_V1") throw std::runtime_error("Invalid partitions.txt");
    while (std::getline(file,line))
    {
        const auto tab=line.find('\t');
        if (tab==std::string::npos || !validPartition(line.substr(0,tab))) throw std::runtime_error("Invalid partition row");
        const auto [it,inserted]=partitions.emplace(line.substr(tab+1),line.substr(0,tab));
        if (!inserted && it->second!=line.substr(0,tab)) throw std::runtime_error("Conflicting partitions");
    }
    if (!file.eof()) throw std::runtime_error("Partitions read failure");
}
// Migration du modele initial : retrouver les trajectoires a partir du journal
// Source= et appliquer son split.csv. Ne jamais inventer un historique absent.
void importLegacy(const std::filesystem::path& model, Partitions& partitions,
                  std::vector<std::filesystem::path>& sources)
{
    std::ifstream report(model/"training.txt"); std::string line, source;
    while (std::getline(report,line)) if (line.rfind("Source=",0)==0) source=line.substr(7);
    if (source.empty() || !std::filesystem::exists(source)) throw std::runtime_error("Legacy training source missing; keep training.txt, split.csv and source journal, or explicitly use --weights-only");
    auto old=loadSelfPlayDataset(source);
    std::map<std::string,std::string> byId;
    for (const auto& game:old.games) byId.emplace(game.id,game.trajectory);
    std::ifstream split(model/"split.csv");
    if (!std::getline(split,line) || line!="game_id,partition") throw std::runtime_error("Legacy split.csv missing/invalid");
    while (std::getline(split,line))
    {
        const auto comma=line.find(',');
        if (comma==std::string::npos || !validPartition(line.substr(comma+1)) || !byId.contains(line.substr(0,comma)))
            throw std::runtime_error("Invalid legacy split row");
        if (!partitions.emplace(byId.at(line.substr(0,comma)),line.substr(comma+1)).second) throw std::runtime_error("Duplicate legacy split row");
    }
    if (!split.eof() || partitions.size()!=old.games.size()) throw std::runtime_error("Incomplete legacy split");
    sources.push_back(source);
}
}

int main(int argc, char* argv[])
{
    using namespace quoridor;
    try
    {
        int arg=1; bool selfplay=false, weightsOnly=false;
        if (arg<argc && std::string(argv[arg])=="--selfplay") { selfplay=true; ++arg; }
        if (argc-arg<2) throw std::invalid_argument("Usage: TrainValue [--selfplay] dataset NEW_output [epochs] [--resume model] [--replay file] [--seed n] [--learning-rate x] [--weights-only]");
        const std::filesystem::path input=argv[arg++], output=argv[arg++];
        if (std::filesystem::exists(output)) throw std::runtime_error("Output directory must be new");
        int epochs=60; unsigned seed=2026; double rate=0.03;
        std::filesystem::path resume;
        std::vector<std::filesystem::path> sources{input};
        if (arg<argc && std::string(argv[arg]).rfind("--",0)!=0) epochs=integer(argv[arg++],1,500);
        while (arg<argc)
        {
            const std::string option=argv[arg++];
            if (option=="--weights-only") { weightsOnly=true; continue; }
            if (arg>=argc) throw std::invalid_argument("Missing option value");
            const std::string value=argv[arg++];
            if (option=="--resume") resume=value;
            else if (option=="--replay") sources.emplace_back(value);
            else if (option=="--seed") seed=static_cast<unsigned>(integer(value,0,1000000000));
            else if (option=="--learning-rate")
            {
                std::size_t end=0; rate=std::stod(value,&end);
                if (end!=value.size() || !std::isfinite(rate) || rate<=0 || rate>1) throw std::invalid_argument("Learning rate must be in (0,1]");
            }
            else throw std::invalid_argument("Unknown option: "+option);
        }
        if (!selfplay && (!resume.empty() || sources.size()>1 || weightsOnly)) throw std::invalid_argument("Resume/replay require --selfplay");
        if (weightsOnly && resume.empty()) throw std::invalid_argument("--weights-only requires --resume");
        bool unknownHistory=weightsOnly;
        if (!resume.empty())
        {
            std::ifstream parentReport(resume/"training.txt"); std::string line;
            while (std::getline(parentReport,line))
                if (line=="Weights-only unknown history=1") unknownHistory=true;
        }
        // Reprise exacte de l'architecture et des poids valides, sur une copie.
        NeuralNetwork network=resume.empty()
            ? NeuralNetwork({selfplay ? 141u : 12u,selfplay ? 64u : 32u,16,1},{Activation::Tanh,Activation::Tanh,Activation::Tanh},Loss::SquaredError,seed)
            : ValueModel::load(resume).trainingCopy();
        if (selfplay && network.Topology().front()!=141) throw std::runtime_error("Cannot resume HF12 on FULL141 data; use a FULL141 model or fresh weights");
        Partitions partitions;
        if (!resume.empty() && !weightsOnly)
        {
            if (std::filesystem::exists(resume/"partitions.txt"))
            {
                readPartitions(resume/"partitions.txt",partitions);
                if (!std::filesystem::exists(resume/"replay.qgames")) throw std::runtime_error("Resume replay.qgames missing");
                sources.push_back(resume/"replay.qgames");
            }
            else importLegacy(resume,partitions,sources);
        }
        auto dataset=selfplay ? loadSelfPlayDatasets(sources) : loadValueDataset(input);
        if (dataset.games.size()<10) throw std::runtime_error("Need at least 10 distinct completed games");
        std::set<std::string> present;
        for (const auto& game:dataset.games) present.insert(game.trajectory);
        for (const auto& [trajectory,part]:partitions)
            if (!present.contains(trajectory)) throw std::runtime_error("Parent replay does not contain every saved partition");
        // Melanger uniquement les parties nouvelles. Les anciens holdouts restent
        // exclus du gradient, meme quand leur trajectoire reapparait dans un fichier.
        std::mt19937 random(seed);
        std::shuffle(dataset.games.begin(),dataset.games.end(),random);
        std::vector<std::size_t> fresh;
        for (std::size_t i=0;i<dataset.games.size();++i)
            if (!partitions.contains(dataset.games[i].trajectory)) fresh.push_back(i);
        const auto holdout=fresh.size()>=10 ? (fresh.size()+9)/10 : 0;
        std::vector<TrainingSample> train, validation, test;
        std::ostringstream splits, savedPartitions, replay;
        splits<<"game_id,partition\n"; savedPartitions<<"QUORIDOR_PARTITIONS_V1\n"; replay<<"QUORIDOR_SELFPLAY_V1\n";
        // Le CSV HF n'a pas de trajectoires ; conserver son split historique par index.
        std::size_t freshIndex=0, counts[3]={0,0,0};
        for (std::size_t i=0;i<dataset.games.size();++i)
        {
            const auto& game=dataset.games[i];
            std::string part;
            if (selfplay && partitions.contains(game.trajectory)) part=partitions.at(game.trajectory);
            else
            {
                part=selfplay
                    ? (freshIndex<holdout ? "validation" : (freshIndex<2*holdout ? "test" : "train"))
                    : (freshIndex<fresh.size()-2*holdout ? "train" : (freshIndex<fresh.size()-holdout ? "validation" : "test"));
                ++freshIndex;
            }
            auto& target=part=="train" ? train : (part=="validation" ? validation : test);
            ++counts[part=="train" ? 0 : (part=="validation" ? 1 : 2)];
            target.insert(target.end(),game.samples.begin(),game.samples.end());
            splits<<i<<','<<part<<'\n';
            if (selfplay) { savedPartitions<<part<<'\t'<<game.trajectory<<'\n'; replay<<"game "<<i<<' '<<game.trajectory<<'\n'; }
        }
        if (train.empty() || validation.empty() || test.empty()) throw std::runtime_error("Empty split; provide more new games or valid parent history");
        const double initialLoss=network.MeanLoss(validation);
        double bestLoss=initialLoss; int bestEpoch=0;
        auto best=network;
        TrainingOptions options; options.maxEpochs=1; options.batchSize=64; options.learningRate=rate; options.targetLoss=0;
        std::ostringstream history;
        history<<"epoch,train_mse,validation_mse\n0,"<<2*network.MeanLoss(train)<<','<<2*initialLoss<<'\n';
        std::cout<<"Distinct games="<<dataset.games.size()<<" split="<<counts[0]<<'/'<<counts[1]<<'/'<<counts[2]<<" resumed="<<!resume.empty()<<std::endl;
        for (int epoch=1;epoch<=epochs;++epoch)
        {
            options.shuffleSeed=seed+static_cast<unsigned>(epoch);
            const auto result=network.Fit(train,options);
            const double loss=network.MeanLoss(validation);
            history<<epoch<<','<<2*result.loss<<','<<2*loss<<'\n';
            if (loss<bestLoss) { best=network; bestLoss=loss; bestEpoch=epoch; }
            std::cout<<"Epoch "<<epoch<<" train MSE="<<2*result.loss<<" validation MSE="<<2*loss<<std::endl;
            if (epoch-bestEpoch>=12) break;
        }
        std::ostringstream report;
        report<<"Encoding="<<(selfplay ? "FULL141" : "HF12")<<"\nParent="<<resume.string()<<"\nSeed="<<seed
              <<" learningRate="<<rate<<" maxEpochs="<<epochs<<" selectedEpoch="<<bestEpoch
              <<"\nInitial validation MSE="<<2*initialLoss<<"\nTrain MSE="<<2*best.MeanLoss(train)
              <<"\nValidation MSE="<<2*bestLoss<<"\nTest MSE="<<2*best.MeanLoss(test)
              <<"\nOriginal games="<<dataset.originalGames<<" distinct="<<dataset.games.size()<<" duplicates="<<dataset.duplicateGames
              <<"\nSplit games="<<counts[0]<<'/'<<counts[1]<<'/'<<counts[2]
              <<"\nWeights-only unknown history="<<unknownHistory
              <<"\nHoldout metrics are diagnostic; repeated model selection is not an independent strength test.\n"
                "Only reserved matches measure playing strength. No automatic promotion.\n";
        for (const auto& source:sources) report<<"Source="<<std::filesystem::absolute(source).string()<<'\n';
        ValueModel(best).save(output);
        write(output/"training.txt",report.str()); write(output/"split.csv",splits.str()); write(output/"history.csv",history.str());
        if (selfplay) { write(output/"partitions.txt",savedPartitions.str()); write(output/"replay.qgames",replay.str()); }
        if (!resume.empty()) ValueModel::load(resume).save(output/"parent");
        std::cout<<report.str()<<"Saved: "<<output.string()<<'\n';
        return 0;
    }
    catch (const std::exception& e) { std::cerr<<"TrainValue: "<<e.what()<<'\n'; return 1; }
}
