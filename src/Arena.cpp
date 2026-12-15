#include "mcts/MCTS.h"
#include "mlp/ValueModel.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace
{
using namespace quoridor;
// Limites explicites pour refuser une faute de frappe avant de lancer une campagne.
int number(const char* text, int low, int high)
{
    std::size_t end=0;
    int value=std::stoi(text,&end);
    if (text[end] || value<low || value>high)
    {
        throw std::invalid_argument("Numeric argument outside allowed range");
    }

    return value;
}
// Un modele est immuable durant toute la campagne et partage entre recherches.
Evaluator evaluator(const std::string& path)
{
    if (path == "heuristic")
    {
        return distanceEvaluation;
    }

    auto model=std::make_shared<const ValueModel>(ValueModel::load(path));
    return [model](const GameState& state){ return model->evaluate(state); };
}
}

int main(int argc, char* argv[])
{
    using namespace quoridor;
    try
    {
        if (argc < 8 || argc>13)
        {
            throw std::invalid_argument(
                "Usage: Arena A B NEW_directory games budget_ms threads seed [max_plies=300] [iterations=100000] [opening_plies=4] [reference_B=0] [classic_walls_B=0]\n"
                "A/B: heuristic or model directory. Games must be even. Openings are paired and colours swapped.");
        }

        const int games=number(argv[4],2,100000), budget=number(argv[5],1,60000), threads=number(argv[6],1,64);
        const unsigned seed=static_cast<unsigned>(number(argv[7],0,1000000000));
        const int maxPlies=argc>8 ? number(argv[8],10,10000) : 300;
        const int iterations=argc>9 ? number(argv[9],1,10000000) : 100000;
        const int openingPlies=argc>10 ? number(argv[10],0,8) : 4;
        const bool referenceB=argc>11 && number(argv[11],0,1)!=0;
        const bool classicB=referenceB || (argc>12 && number(argv[12],0,1)!=0);

        if (games % 2)
        {
            throw std::invalid_argument("Use an even number of games for paired colours");
        }

        const auto evalA=evaluator(argv[1]), evalB=evaluator(argv[2]);
        const std::filesystem::path output=argv[3];

        if (std::filesystem::exists(output))
        {
            throw std::runtime_error("Output directory must be new");
        }

        std::filesystem::create_directories(output);
        std::ofstream results(output/"matches.csv"), records(output/"games.qgames"), positions(output/"positions.csv"), manifest(output/"settings.txt"), timings(output/"timings.csv");

        for (auto file : { &results,&records,&positions,&manifest,&timings })
        {
            file->exceptions(std::ios::badbit | std::ios::failbit);
        }

        manifest<<"A="<<argv[1]<<"\nB="<<argv[2]<<"\ngames="<<games<<"\nbudget_ms="<<budget<<"\nthreads="<<threads
                <<"\nseed="<<seed<<"\nmax_plies="<<maxPlies<<"\niterations="<<iterations<<"\nopening_plies="<<openingPlies
                <<"\nreference_B="<<referenceB
                <<"\nstrategic_walls_A=1\nstrategic_walls_B="<<!classicB
                <<"\nIn-process matches; no process/protocol isolation. Overtime is recorded, not forfeited.\n";

        // Copier les poids exacts rend le resultat interpretable si le dossier
        // original est remplace plus tard. Ce ne sont jamais des poids modifies.
        if (std::string(argv[1]) != "heuristic")
        {
            ValueModel::load(argv[1]).save(output / "agent-a");
        }

        if (std::string(argv[2]) != "heuristic")
        {
            ValueModel::load(argv[2]).save(output / "agent-b");
        }

        results<<"game,pair,a_color,winner_agent,status,plies,overtime_a,overtime_b,max_ms_a,max_ms_b\n";
        records<<"QUORIDOR_SELFPLAY_V1\n";
        positions<<"game,ply,turn,p0x,p0y,p1x,p1y,walls0,walls1,horizontal,vertical,label,status\n";
        timings << "game,ply,agent,elapsed_ms,budget_ms,iterations,reserve_ms,proven_winner,move,x,y\n";
        int winsA=0,winsB=0,repeated=0,truncated=0,errors=0;
        long long overA=0,overB=0;
        for (int game=0;game<games;++game)
        {
            const int aColor=game%2;
            // Une meme ouverture pour les deux couleurs d'une paire. Les graines
            // changent entre paires ; les threads restent non deterministes.
            std::mt19937 rng(seed+static_cast<unsigned>(game/2));
            GameState state;
            std::vector<GameState> before;
            std::vector<Move> moves;
            for (int ply=0;ply<openingPlies;++ply)
            {
                const auto legal=state.pawnMoves();
                const Move move=legal[rng()%legal.size()];
                before.push_back(state); moves.push_back(move); state.play(move);
            }

            MCTS player0(aColor==0 ? evalA : evalB), player1(aColor==1 ? evalA : evalB);
            SearchOptions options;
            options.budgetMs=budget; options.Cores=threads; options.maxIterations=iterations;
            int overtime[2]={0,0}; double maxMs[2]={0,0};
            std::string status="max_plies";
            while (static_cast<int>(moves.size())<maxPlies && state.winner()<0)
            {
                const int agent=state.turn==aColor ? 0 : 1;
                try
                {
                    options.seed=seed+static_cast<unsigned>(game/2)*100003u+static_cast<unsigned>(moves.size());
                    options.referenceMode = referenceB && agent==1;
                    options.strategicWalls = !(classicB && agent==1);
                    const auto begin=std::chrono::steady_clock::now();
                    const auto result=(state.turn==0 ? player0 : player1).search(state,options);
                    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
                    maxMs[agent]=std::max(maxMs[agent],ms);
                    timings << game << ',' << moves.size() << ',' << (agent==0 ? 'A' : 'B') << ',' << ms << ',' << budget << ',' << result.iterations << ',' << result.reserveMs << ',' << result.provenWinner << ',' << result.move.type << ',' << result.move.x << ',' << result.move.y << '\n';
                    if (ms > budget)
                    {
                        ++overtime[agent];
                    }

                    if (!state.isLegal(result.move))
                    {
                        status="illegal_move";
                        break;
                    }

                    before.push_back(state); moves.push_back(result.move); state.play(result.move);
                    player0.advance(result.move,state); player1.advance(result.move,state);

                    if (state.winner()>=0)
                    {
                        status="win";
                        break;
                    }

                    // Troisieme occurrence : arret experimental de la campagne,
                    // pas une regle ajoutee au moteur ni un label de victoire.
                    if (std::count(before.begin(),before.end(),state)>=2)
                    {
                        status="repetition";
                        break;
                    }
                }

                catch (const std::exception& e)
                {
                    status="error";
                    std::cerr<<"Game "<<game<<": "<<e.what()<<'\n';
                    break;
                }
            }

            const int winner=state.winner();
            const bool completed=status=="win";
            const std::string winningAgent=completed ? (winner==aColor ? "A" : "B") : "none";

            if (completed)
            {
                if (winner == aColor)
                {
                    ++winsA;
                }

                else
                {
                    ++winsB;
                }
            }

            else if (status == "repetition")
            {
                ++repeated;
            }

            else if (status == "max_plies")
            {
                ++truncated;
            }

            else
            {
                ++errors;
            }

            overA+=overtime[0]; overB+=overtime[1];
            results<<game<<','<<game/2<<','<<aColor<<','<<winningAgent<<','<<status<<','<<moves.size()<<',' <<overtime[0]<<','<<overtime[1]<<','<<maxMs[0]<<','<<maxMs[1]<<'\n';

            // Tous les etats sont exportes pour l'analyse ; une cible n'existe
            // que si une vraie victoire a ete observee. Jamais de faux -1 au cap.
            for (std::size_t ply=0;ply<before.size();++ply)
            {
                const auto& s=before[ply];
                positions<<game<<','<<ply<<','<<s.turn<<','<<s.pawns[0].x<<','<<s.pawns[0].y<<','<<s.pawns[1].x<<','<<s.pawns[1].y <<','<<s.wallsLeft[0]<<','<<s.wallsLeft[1]<<','<<s.horizontal<<','<<s.vertical<<',';
                if (completed)
                {
                    positions << (s.turn == winner ? 1 : -1);
                }

                positions<<','<<status<<'\n';
            }

            if (completed)
            {
                records<<"game "<<game<<' '<<winner<<' '<<moves.size();
                for (auto move : moves)
                {
                    records << ' ' << move.type << ' ' << move.x << ' ' << move.y;
                }

                records<<'\n';
            }

            results.flush(); records.flush(); positions.flush(); timings.flush();
            std::cout<<"Game "<<game+1<<'/'<<games<<": "<<status<<" winner="<<winningAgent<<" plies="<<moves.size()<<std::endl;
        }

        std::ofstream summary(output/"summary.txt");
        summary.exceptions(std::ios::badbit|std::ios::failbit);
        summary<<"A wins="<<winsA<<" B wins="<<winsB<<" repetition="<<repeated<<" max_plies="<<truncated<<" errors="<<errors
               <<"\nA wins / all games="<<static_cast<double>(winsA)/games
               <<"\nOvertime moves A="<<overA<<" B="<<overB
               <<"\nUnfinished games are not wins/losses and are excluded from training.\n"
               <<"No automatic model promotion. Assess completed results, unresolved games and timing together.\n";

        summary.close(); results.close(); records.close(); positions.close(); manifest.close(); timings.close();
        return errors ? 2 : 0;
    }

    catch (const std::exception& e)
    {
        std::cerr<<"Arena: "<<e.what()<<'\n';
        return 1;
    }
}
