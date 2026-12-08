#include "MCTS.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>
#include <mutex>

namespace quoridor 
{

namespace 
{

// Horloge monotone : un changement d'heure systeme ne modifie pas le budget.
using Clock = std::chrono::steady_clock;
// Noeud de l'arbre : copie du plateau, coup entrant et statistiques.
// parent/children sont des indices dans tree, stables meme si le vector se realloue.
// Les noeuds sont contigus sur le tas ; pending et children ont leurs propres buffers.
struct Node
{
    GameState state;
    Move incoming;
    int parent = -1;
    // N = nombre de simulations passees ici ; W = total, vu par le joueur RACINE.
    // Q = W/N lorsque N > 0. Le signe est adapte seulement lors de la selection.
    int visits = 0;
    double total = 0;
	int inFlight = 0;
    bool expanded = false;
    std::vector<Move> pending;
    std::vector<int> children;
};

// Choisit le deplacement de pion minimisant la distance restante. Sert a la fois
// de secours si le temps manque et de politique simple pour les simulations.
// Ne regarde pas les murs a poser ni les reponses adverses ; ce n'est pas un minimax.
Move forwardMove(const GameState& state) 
{
    const auto moves = state.pawnMoves();
    if (moves.empty())
    {
        throw std::logic_error("No legal pawn move");
    }

    auto best = moves.front();
    int bestDistance = 100;
    for (auto move : moves)
    {
        auto next = state;
        next.play(move);
        // play() a change le trait : mesurer le joueur initial, pas next.turn.
        const int NextDistanceToGoal = next.distanceToGoal(state.turn);
        if (NextDistanceToGoal < bestDistance)
        {
            bestDistance = NextDistanceToGoal; best = move;
        }
    }

    return best;
}

// Convertit l'evaluation du joueur au trait vers celle du joueur racine.
// Une vraie fin de partie vaut +/-1 sans heuristique. Rejeter NaN/inf protege UCT ;
// clamp borne les estimations. Une valeur bornee n'est pas une preuve de resultat.
double valueForRoot(const GameState& state, int root, const Evaluator& eval)
{
    if (state.winner() >= 0)
    {
        return state.winner() == root ? 1.0 : -1.0;
    }

    const double value = eval(state);
    if (!std::isfinite(value))
    {
        throw std::runtime_error("Non-finite evaluator output");
    }
    return std::clamp(value, -1.0, 1.0) * (state.turn == root ? 1.0 : -1.0);
}
}

// Plus l'adversaire est loin et plus nous conservons de murs, plus le score augmente.
// Les poids 0.18/0.03 sont heuristiques ; tanh borne le score entre -1 et +1.
// Les distances ignorent les pions et ne prevoient pas les futurs murs.
double distanceEvaluation(const GameState& state)
{
    const int me = state.turn, other = 1-me;
    if (state.winner() >= 0)
    {
        return state.winner() == me ? 1.0 : -1.0;
    }

    return std::tanh(0.18 * (state.distanceToGoal(other) - state.distanceToGoal(me)) + 0.03 * (state.wallsLeft[me] - state.wallsLeft[other]));
}

void RunWorker(const int threadId, std::vector<Node>& tree, const SearchOptions& opt,
    const std::chrono::steady_clock::time_point& deadline, const GameState& initial, SearchResult& result,
    const Evaluator& eval, std::mutex& m, std::exception_ptr& WorkerException)
{

    std::mt19937 rng(opt.seed + threadId);
	std::unique_lock<std::mutex> lock(m, std::defer_lock);
    bool end = false;

    try {
        while (end != true)
        {	
            lock.lock();
            
            if (result.iterations >= opt.maxIterations || Clock::now() >= deadline)
	    	{
	    		end = true;
	    		lock.unlock();
	    		break;
	    	}
            tree[0].inFlight += 1;
            int index = 0, depth = 0;
            while (tree[index].state.winner() < 0 && depth < opt.maxDepth && Clock::now() < deadline)
            {
                if (!tree[index].expanded)
                {
                    tree[index].pending = tree[index].state.legalMoves();
                    std::shuffle(tree[index].pending.begin(), tree[index].pending.end(), rng);
                    std::stable_partition(tree[index].pending.begin(), tree[index].pending.end(), [](Move m) { return m.type != 'P'; });
                    tree[index].expanded = true;
                }

                if (Clock::now() >= deadline)
                {
                    break;
                }

                if (!tree[index].pending.empty() && tree.size() < opt.maxNodes)
                {
                    auto move = tree[index].pending.back();
                    tree[index].pending.pop_back();
                    Node child;
                    child.state = tree[index].state;
                    child.state.play(move);
                    child.incoming = move;
                    child.parent = index;
	    			child.inFlight = 1;
                    const int next = static_cast<int>(tree.size());
	    			
                    tree.push_back(std::move(child));
                    tree[index].children.push_back(next);
                    index = next;
                    ++depth;
                    break;
                }

                if (tree[index].children.empty())
                {
                    break;
                }

                const double sign = tree[index].state.turn == initial.turn ? 1.0 : -1.0;
                double best = -std::numeric_limits<double>::infinity();
                int chosen = tree[index].children.front();
                for (int children : tree[index].children)
                {
                    const auto& child = tree[children];
                    double score = 0.0;
                    if (child.visits == 0)
                    {
                        score = (child.inFlight == 0)
                            ? std::numeric_limits<double>::infinity() : -static_cast<double>(child.inFlight) * 0.1;
                    }
                    else
                    {
                        score = sign * child.total / child.visits
                            + opt.exploration * std::sqrt(std::log(static_cast<double>(tree[index].visits) + 1) / child.visits)
                            - child.inFlight * 0.1;
                    }

                    if (score > best)
                    {
                        best = score;
                        chosen = children;
                    }
                }

                index = chosen;
	    		tree[index].inFlight += 1;
                ++depth;
            }
            auto rollout = tree[index].state;
            lock.unlock();

            for (int i = 0; i < opt.rolloutPlies && rollout.winner() < 0 && Clock::now() < deadline; ++i)
            {
                auto move = forwardMove(rollout);
                if (rng() % 5 == 0)
                {
                    const auto moves = rollout.pawnMoves();
                    move = moves[rng() % moves.size()];
                }

                rollout.play(move);
            }

            const double value = valueForRoot(rollout, initial.turn, eval);
            lock.lock();
            for (int n = index; n >= 0; n = tree[n].parent)
            {
                ++tree[n].visits;
                tree[n].total += value;
	    		tree[n].inFlight -= 1;
            }
            ++result.iterations;
            lock.unlock();
        }
    }
	catch (...) {
        if (!lock.owns_lock())
        {
            lock.lock();
        }
		if (!WorkerException)
            WorkerException = std::current_exception();
        lock.unlock();
	}
}

SearchResult search(const GameState& initial, const SearchOptions& opt, const Evaluator& eval)
{
    if (opt.budgetMs <= 0 || opt.maxIterations < 0 || opt.rolloutPlies < 0 || opt.maxDepth <= 0 || opt.maxNodes < 1 || !std::isfinite(opt.exploration) || opt.exploration < 0 || !eval)
    {
        throw std::invalid_argument("Invalid search options");
    }

    if (initial.winner() >= 0)
    {
        throw std::invalid_argument("Game already finished");
    }

    const auto begin = Clock::now();
    const int margin = std::min(20, std::max(1, opt.budgetMs / 10));
    const auto deadline = begin + std::chrono::milliseconds(std::max(0, opt.budgetMs - margin));
    std::mutex m;
    std::exception_ptr WorkerException = nullptr;
	std::vector<std::jthread> threads;
    SearchResult result;
    result.move = forwardMove(initial);
    auto first = initial;
    first.play(result.move);

    if (first.winner() == initial.turn)
    {
        result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now()-begin).count();
        return result;
    }
    
    std::vector<Node> tree;
	threads.reserve(opt.Cores);
    tree.reserve(std::min<std::size_t>(opt.maxNodes, 4096));
    Node root;
    root.state = initial;
    tree.push_back(std::move(root));
    if (opt.Cores > 1) {
        for (int i = 0; i < opt.Cores; i++) {
            threads.emplace_back(RunWorker, i, std::ref(tree), opt, std::cref(deadline),
                std::cref(initial), std::ref(result), std::cref(eval),
                std::ref(m), std::ref(WorkerException));
        }

        for (int i = 0; i < opt.Cores; i++) {
            threads[i].join();
        }

        
    }
    else {
		RunWorker(0, tree, opt, deadline, initial, result, eval, m, WorkerException);
    }

    if (WorkerException) {
        std::rethrow_exception(WorkerException);
    }
    int bestVisits = -1;
    double bestMean = -2;
    for (int c : tree[0].children)
    {
        const auto& child = tree[c];
        const double mean = child.visits ? child.total / child.visits : -2;
        if (child.visits > bestVisits || (child.visits == bestVisits && mean > bestMean))
        {
            bestVisits = child.visits;
            bestMean = mean;
            result.move = child.incoming;
        }
    }

    // Les mesures sont prises avant la destruction de tree et de ses buffers.
    // Aucun arbre n'est conserve pour le prochain coup.
    result.nodes = tree.size();
    result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now()-begin).count();
    return result;
}
}