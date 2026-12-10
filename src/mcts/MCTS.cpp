#include "MCTS.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <mutex>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace quoridor
{
namespace
{
using Clock = std::chrono::steady_clock;

// Aucun vector par noeud : les enfants sont une liste chainee d'INDICES dans
// tree. Les coups non developpes occupent une tranche de l'arene commune moves.
// Les indices restent valides quand les vecteurs se reallouent ; aucune reference
// vers leurs elements ne doit survivre a un push_back().
struct Node
{
    GameState state;
    Move incoming;
    int parent = -1;
    int firstChild = -1;
    int nextSibling = -1;
    std::uint64_t visits = 0;
    double total = 0;
    int inFlight = 0;
    bool expanded = false;
    std::size_t movesOffset = 0;
    std::uint16_t pendingCount = 0;
};

// Synchronisation d'UN appel a search(). Les reservations sont distinctes des
// simulations terminees pour respecter maxIterations meme avec plusieurs threads.
// mutex protege l'arbre, les arenes, started/completed et error. stop est atomique
// car les simulations le consultent sans prendre le mutex.
struct SearchContext
{
    std::mutex mutex;
    std::atomic<bool> stop{false};
    std::exception_ptr error;
    int started = 0;
    int completed = 0;
};

// Choisit un pion sur le plus court chemin parmi une liste DEJA validee.
// Sert au coup de secours et aux rollouts, sans regenerer ni revalider la liste.
Move forwardMove(const GameState& state, const PawnMoveList& moves)
{
    if (moves.empty())
    {
        throw std::logic_error("No legal pawn move");
    }

    Move best = moves.front();
    int bestDistance = 100;
    for (auto move : moves)
    {
        auto next = state;
        next.applyLegalMove(move);
        // L'application change le trait ; mesurer le joueur qui vient de jouer.
        const int distance = next.distanceToGoal(state.turn);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = move;
        }
    }

    return best;
}

// Convention STABLE pour la reutilisation : W est toujours vu par le joueur 0,
// jamais par le joueur racine. Promouvoir une branche ne demande donc pas de
// retourner le signe de tous les noeuds. L'evaluateur reste vu par le joueur au trait.
double valueForPlayerZero(const GameState& state, const Evaluator& eval)
{
    if (state.winner() >= 0)
    {
        return state.winner() == 0 ? 1.0 : -1.0;
    }

    const double value = eval(state);
    if (!std::isfinite(value))
    {
        throw std::runtime_error("Non-finite evaluator output");
    }

    return std::clamp(value, -1.0, 1.0) * (state.turn == 0 ? 1.0 : -1.0);
}
}

// Estimation heuristique, pas preuve : avantage de distance et de stock de murs.
// tanh borne la sortie ; les poids sont inchanges pour isoler les optimisations.
double distanceEvaluation(const GameState& state)
{
    const int me = state.turn, other = 1-me;
    if (state.winner() >= 0)
    {
        return state.winner() == me ? 1.0 : -1.0;
    }

    return std::tanh(0.18 * (state.distanceToGoal(other) - state.distanceToGoal(me)) + 0.03 * (state.wallsLeft[me] - state.wallsLeft[other]));
}

struct MCTS::Impl
{
    Evaluator evaluator;
    std::vector<Node> tree;
    std::vector<Move> moves;
    int root = -1;
    bool needsCompaction = false;

    explicit Impl(Evaluator eval) : evaluator(std::move(eval))
    {
        if (!evaluator)
        {
            throw std::invalid_argument("Missing evaluator");
        }
    }

    // Oublie les donnees logiques mais garde les capacites allouees pour la suite.
    // A appeler uniquement quand aucun travailleur n'utilise l'arbre.
    void clear()
    {
        tree.clear();
        moves.clear();
        root = -1;
        needsCompaction = false;
    }

    void resetTo(const GameState& state)
    {
        clear();
        Node node;
        node.state = state;
        tree.push_back(node);
        root = 0;
    }

    // Apres promotion, ne garder que les descendants accessibles depuis root.
    // Rebatir les indices et les tranches de coups libere le budget maxNodes pour
    // la prochaine recherche. N/W sont conserves ; inFlight doit etre nul apres join.
    // Le travail se fait hors threads, une seule fois au debut du prochain search().
    void compact()
    {
        if (!needsCompaction)
        {
            return;
        }

        std::vector<Node> kept;
        std::vector<Move> keptMoves;
        std::vector<int> oldIndices;

        kept.reserve(tree.size());
        oldIndices.reserve(tree.size());
        auto append = [&](int oldIndex, int parent)
        {
            Node node = tree[oldIndex];
            assert(node.inFlight == 0);
            node.parent = parent;
            node.firstChild = node.nextSibling = -1;
            node.movesOffset = keptMoves.size();

            const auto offset = tree[oldIndex].movesOffset;
            keptMoves.insert(keptMoves.end(), moves.begin() + offset, moves.begin() + offset + node.pendingCount);
            const int newIndex = static_cast<int>(kept.size());
            kept.push_back(node);
            oldIndices.push_back(oldIndex);

            return newIndex;
        };

        append(root, -1);
        for (std::size_t i = 0; i < oldIndices.size(); ++i)
        {
            int previous = -1;
            for (int child = tree[oldIndices[i]].firstChild; child >= 0; child = tree[child].nextSibling)
            {
                const int next = append(child, static_cast<int>(i));
                if (previous < 0)
                {
                    kept[i].firstChild = next;
                }

                else
                {
                    kept[previous].nextSibling = next;
                }

                previous = next;
            }
        }

        tree.swap(kept);
        moves.swap(keptMoves);
        root = 0;
        needsCompaction = false;
    }

    // Genere les coups dans un tampon fixe puis les copie dans l'arene commune.
    // partition (non stable) ne demande pas le tampon temporaire de stable_partition.
    // Les pions restent en fin de tranche pour etre pris avant les murs.
    void expand(int index, std::mt19937& rng)
    {
        auto pending = tree[index].state.legalMoves();
        std::shuffle(pending.begin(), pending.end(), rng);
        std::partition(pending.begin(), pending.end(), [](Move m)
        {
                return m.type != 'P';
        });

        const auto offset = moves.size();
        moves.insert(moves.end(), pending.begin(), pending.end());

        tree[index].movesOffset = offset;
        tree[index].pendingCount = static_cast<std::uint16_t>(pending.size());
        tree[index].expanded = true;
    }

    // Chaque travailleur reserve une iteration sous mutex, selectionne un chemin,
    // puis libere le verrou pour simuler/evaluer sa copie locale du plateau.
    // inFlight est une penalite temporaire pour diversifier les chemins simultanes.
    void runWorker(int id, const SearchOptions& opt, Clock::time_point deadline, SearchContext& context)
    {
        std::mt19937 rng(opt.seed + static_cast<unsigned>(id));
        std::unique_lock<std::mutex> lock(context.mutex, std::defer_lock);
        int index = -1;
        bool active = false;
        // Annule la reservation de chemin meme si l'evaluateur leve une exception.
        // Appeler sous mutex ; les parents ne changent jamais pendant une recherche.
        auto releasePath = [&]
        {
            if (!active)
            {
                return;
            }

            for (int n = index; n >= 0; n = tree[n].parent)
            {
                assert(tree[n].inFlight > 0);
                --tree[n].inFlight;
            }

            active = false;
        };

        try
        {
            while (true)
            {
                lock.lock();
                if (context.stop.load() || context.started >= opt.maxIterations || Clock::now() >= deadline)
                {
                    break;
                }

                // Reserve AVANT de relacher le mutex : les simulations en cours
                // consomment aussi la limite. Aucun depassement avec maxIterations=1.
                ++context.started;
                index = root;
                ++tree[index].inFlight;
                active = true;
                int depth = 0;
                while (tree[index].state.winner() < 0 && depth < opt.maxDepth && Clock::now() < deadline && !context.stop.load())
                {
                    if (!tree[index].expanded)
                    {
                        expand(index, rng);
                    }

                    if (Clock::now() >= deadline)
                    {
                        break;
                    }

                    if (tree[index].pendingCount > 0 && tree.size() < opt.maxNodes)
                    {
                        const auto move = moves[tree[index].movesOffset + tree[index].pendingCount - 1];
                        Node child;
                        child.state = tree[index].state;
                        child.state.applyLegalMove(move);
                        child.incoming = move;
                        child.parent = index;
                        child.nextSibling = tree[index].firstChild;
                        child.inFlight = 1;
                        const int next = static_cast<int>(tree.size());
                        tree.push_back(child);
                        // Retrouver le parent par indice apres une possible reallocation.
                        tree[index].firstChild = next;
                        --tree[index].pendingCount;
                        index = next;
                        ++depth;
                        break;
                    }

                    if (tree[index].firstChild < 0)
                    {
                        break;
                    }

                    const double sign = tree[index].state.turn == 0 ? 1.0 : -1.0;
                    double best = -std::numeric_limits<double>::infinity();
                    int chosen = tree[index].firstChild;
                    for (int c = tree[index].firstChild; c >= 0; c = tree[c].nextSibling)
                    {
                        const auto& child = tree[c];
                        // UCT : moyenne du bon joueur + exploration - penalite temporaire.
                        const double score = child.visits == 0 ? (child.inFlight == 0 ? std::numeric_limits<double>::infinity() : -0.1 * child.inFlight)
                            : sign * child.total / static_cast<double>(child.visits)
                            + opt.exploration * std::sqrt(std::log(static_cast<double>(tree[index].visits) + 1) / static_cast<double>(child.visits)) - 0.1 * child.inFlight;

                        if (score > best)
                        {
                            best = score;
                            chosen = c;
                        }
                    }

                    index = chosen;
                    ++tree[index].inFlight;
                    ++depth;
                }

                auto rollout = tree[index].state;
                lock.unlock();

                // Une seule liste fixe par demi-coup ; pas de vector ni de seconde
                // validation. Les murs sont explores dans l'arbre, pas dans ce rollout.
                for (int i = 0; i < opt.rolloutPlies && rollout.winner() < 0 && Clock::now() < deadline && !context.stop.load(); ++i)
                {
                    const auto choices = rollout.pawnMoves();
                    const auto move = rng() % 5 == 0 ? choices[rng() % choices.size()] : forwardMove(rollout, choices);
                    rollout.applyLegalMove(move);
                }

                // Ne pas lancer un evaluateur supplementaire si un autre thread a echoue.
                if (context.stop.load())
                {
                    lock.lock();
                    releasePath();
                    break;
                }

                const double value = valueForPlayerZero(rollout, evaluator);
                lock.lock();
                for (int n = index; n >= 0; n = tree[n].parent)
                {
                    ++tree[n].visits;
                    tree[n].total += value;
                }

                releasePath();
                ++context.completed;
                lock.unlock();
            }
        }

        catch (...)
        {
            if (!lock.owns_lock())
            {
                lock.lock();
            }

            releasePath();
            if (!context.error)
            {
                context.error = std::current_exception();
            }

            context.stop.store(true);
        }
        // unique_lock libere le mutex sur tous les chemins de sortie.
    }

    // Prepare/recentre le cache, lance un budget de nouvelles simulations et
    // choisit le coup. La compaction fait partie du temps mesure. Toute exception
    // annule le cache seulement APRES la jonction des travailleurs.
    SearchResult search(const GameState& initial, const SearchOptions& opt)
    {
        if (opt.budgetMs <= 0 || opt.Cores < 1 || opt.Cores > 255 || opt.maxIterations < 0
            || opt.rolloutPlies < 0 || opt.maxDepth <= 0 || opt.maxNodes < 1
            || opt.maxNodes > static_cast<std::size_t>(std::numeric_limits<int>::max())
            || !std::isfinite(opt.exploration) || opt.exploration < 0)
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
        SearchResult result;
        result.move = forwardMove(initial, initial.pawnMoves());

        try
        {
            // Un plateau inattendu invalide le cache, sans risque de jouer un ancien coup.
            bool reused = root >= 0 && tree[root].state == initial;
            if (!reused)
            {
                resetTo(initial);
            }

            compact();
            if (tree.size() > opt.maxNodes)
            {
                resetTo(initial);
                reused = false;
            }

            if (reused)
            {
                result.reusedNodes = tree.size();
                result.reusedVisits = tree[root].visits;
            }

            auto first = initial;
            first.applyLegalMove(result.move);
            if (first.winner() == initial.turn)
            {
                result.nodes = tree.size();
                result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now()-begin).count();
                return result;
            }

            tree.reserve(std::min<std::size_t>(opt.maxNodes, 4096));
            SearchContext context;
            // Declare APRES toutes les donnees partagees. En cas d'exception,
            // ses jthread sont detruits/joints AVANT context, result et l'arbre.
            std::vector<std::jthread> threads;
            const int workerCount = std::min(opt.Cores, opt.maxIterations);
            threads.reserve(static_cast<std::size_t>(workerCount));
            if (Clock::now() < deadline && workerCount > 0)
            {
                if (workerCount == 1)
                {
                    runWorker(0, opt, deadline, context);
                }

                else
                {
                    try
                    {
                        for (int i = 0; i < workerCount && !context.stop.load() && Clock::now() < deadline; ++i)
                        {
                            threads.emplace_back([&, i] { runWorker(i, opt, deadline, context); });
                        }
                    }

                    catch (...)
                    {
                        // Un lancement peut echouer alors que d'autres threads tournent.
                        // Les prevenir et les joindre avant de laisser remonter l'erreur.
                        context.stop.store(true);
                        for (auto& thread : threads)
                        {
                            if (thread.joinable())
                            {
                                thread.join();
                            }
                        }

                        throw;
                    }

                    for (auto& thread : threads)
                    {
                        thread.join();
                    }
                }
            }

            if (context.error)
            {
                std::rethrow_exception(context.error);
            }

            result.iterations = context.completed;

            // Choix final sans bonus d'exploration : N, puis Q du joueur courant.
            // Les visites conservees font partie de la decision, pas du budget de cet appel.
            int chosen = -1;
            double bestMean = -2;
            const double sign = initial.turn == 0 ? 1.0 : -1.0;
            for (int c = tree[root].firstChild; c >= 0; c = tree[c].nextSibling)
            {
                const auto& child = tree[c];
                const double mean = child.visits ? sign * child.total / static_cast<double>(child.visits) : -2;
                if (chosen < 0 || child.visits > tree[chosen].visits || (child.visits == tree[chosen].visits && mean > bestMean))
                {
                    chosen = c;
                    bestMean = mean;
                    result.move = child.incoming;
                }
            }

            result.nodes = tree.size();
            result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now()-begin).count();
            return result;
        }

        catch (...)
        {
            // Tous les travailleurs sont deja joints a cette hauteur. Une recherche
            // interrompue ne doit pas laisser un arbre partiellement modifie reutilisable.
            clear();
            throw;
        }
    }
};

MCTS::MCTS(Evaluator evaluator) : impl(std::make_unique<Impl>(std::move(evaluator))) {}
MCTS::~MCTS() = default;
SearchResult MCTS::search(const GameState& state, const SearchOptions& options)
{
    return impl->search(state, options);
}

// Promotion O(nombre d'enfants). Ne pas compacter apres chaque coup : notre coup
// puis celui de l'adversaire peuvent avancer deux fois avant le prochain search().
void MCTS::advance(Move move, const GameState& resultingState)
{
    if (impl->root >= 0)
    {
        for (int c = impl->tree[impl->root].firstChild; c >= 0; c = impl->tree[c].nextSibling)
        {
            if (impl->tree[c].incoming == move && impl->tree[c].state == resultingState)
            {
                impl->root = c;
                impl->tree[c].parent = -1;
                impl->needsCompaction = true;
                return;
            }
        }
    }

    impl->resetTo(resultingState);
}

void MCTS::reset() { impl->clear(); }

// Une instance temporaire preserve le comportement des anciens appels search().
SearchResult search(const GameState& state, const SearchOptions& options, const Evaluator& evaluator)
{
    MCTS engine(evaluator);
    return engine.search(state, options);
}
}