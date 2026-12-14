#include "MCTS.h"
#include <algorithm>
#include <atomic>
#include <bit>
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
    std::uint16_t childCount = 0;
    std::array<Position,2> previous{{{-1,-1},{-1,-1}}};
    bool reversal = false;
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
Move forwardMove(const GameState& state, const PawnMoveList& moves, Position previous = {-1,-1})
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
        if (distance < bestDistance || (distance == bestDistance && Position{best.x,best.y} == previous))
        {
            bestDistance = distance;
            best = move;
        }
    }

    return best;
}

using History = std::array<Position,2>;
void remember(History& history, const GameState& state, Move move)
{
    if (move.type == 'P')
    {
        history[state.turn] = state.pawns[state.turn];
    }

    else
    {
        history = { { { -1,-1 },{ -1,-1 } } };
    }
}

// Detecte aussi les sauts et diagonales gagnants. Les distances BFS les ignorent.
bool canFinish(const GameState& s)
{
    if (std::abs(s.pawns[s.turn].y - (s.turn ? 0 : 8)) > 2)
    {
        return false;
    }

    for (auto m : s.pawnMoves())
    {
        if (m.y == (s.turn ? 0 : 8))
        {
            return true;
        }
    }

    return false;
}

// Une simulation teste quelques ancrages sur le chemin adverse. Un mur
// eloigne peut etre utile, notamment pour prolonger une barriere deja posee.
// Limiter le nombre d'essais laisse du temps pour d'autres branches de l'arbre.
Move simulationMove(const GameState& s, Position previous, bool afterWall, std::mt19937& rng, Clock::time_point deadline)
{
    const auto pawns = s.pawnMoves();
    for (auto m : pawns)
    {
        if (m.y == (s.turn ? 0 : 8))
        {
            return m;
        }
    }

    const int other = 1-s.turn;
    const bool urgent = std::abs(s.pawns[other].y - (other ? 0 : 8)) <= 2;
    if (s.wallsLeft[s.turn] && (urgent || rng() % (afterWall ? 2 : 5) == 0))
    {
        const std::array<GoalPath,2> paths{s.goalPath(0),s.goalPath(1)};
        auto h = paths[other].horizontal, v = paths[other].vertical;
        int best = urgent ? 0 : 1;
        Move wall;
        for (int i=0; i<6 && (h || v) && Clock::now()<deadline; ++i)
        {
            const int countH = std::popcount(h);
            int rank = static_cast<int>(rng() % (countH + std::popcount(v)));
            const bool horizontal = rank < countH;
            if (!horizontal)
            {
                rank -= countH;
            }

            auto& mask = horizontal ? h : v;
            auto bits = mask;
            while (rank-- > 0)
            {
                bits &= bits - 1;
            }

            const int bit = std::countr_zero(bits);
            mask &= ~(std::uint64_t{1} << bit);
            const Move candidate{horizontal ? 'H' : 'V',bit%8,bit/8};
            int gain;
            if (s.wallGain(candidate,paths,gain) && gain > best)
            {
                best = gain;
                wall = candidate;
            }
        }

        if (wall.type != 'P')
        {
            return wall;
        }
    }

    if (rng()%5 == 0)
    {
        const auto m = pawns[rng()%pawns.size()];
        if (Position{ m.x,m.y } != previous)
        {
            return m;
        }

    }

    return forwardMove(s,pawns,previous);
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

    // Tous les coups restent accessibles. Les murs qui imposent un detour
    // net sont examines tot, pour les deux couleurs et a chaque profondeur.
    // Construire localement pour ne jamais memoriser une expansion interrompue.
    bool expand(int index, std::mt19937& rng, Clock::time_point deadline)
    {
        const auto& s = tree[index].state;
        struct Ranked { Move move; int priority; };
        std::array<Ranked,136> pending;
        int count = 0;
        for (auto m : s.pawnMoves())
        {
            const bool back = Position{m.x,m.y} == tree[index].previous[s.turn];
            const bool wins = m.y == (s.turn ? 0 : 8);
            pending[count++] = {m,wins ? 100 : (back ? 1 : 4)};
        }

        if (s.wallsLeft[s.turn])
        {
            const std::array<GoalPath,2> paths{s.goalPath(0),s.goalPath(1)};
            for (char type : {'H', 'V'})
            {
                for (int y = 0; y < 8; ++y)
                {
                    if (Clock::now() >= deadline)
                    {
                        return false;
                    }

                    for (int x = 0; x < 8; ++x)
                    {
                        const Move m{ type,x,y };
                        int gain;
                        if (s.wallGain(m, paths, gain))
                        {
                            pending[count++] = { m,std::clamp(gain,-8,8) };
                        }
                    }
                }
            }
        }

        if (std::abs(s.pawns[1 - s.turn].y - (s.turn ? 8 : 0)) <= 2)
        {
            for (int i = 0; i < count; ++i)
            {
                auto next = s;
                next.applyLegalMove(pending[i].move);
                if (canFinish(next))
                {
                    pending[i].priority -= 32;
                }
            }
        }

        std::shuffle(pending.begin(),pending.begin()+count,rng);
        std::sort(pending.begin(),pending.begin()+count,[](const Ranked& a,const Ranked& b)
        {
            return a.priority < b.priority;
        });

        const auto offset = moves.size();
        for (int i = 0; i < count; ++i)
        {
            moves.push_back(pending[i].move);
        }

        tree[index].movesOffset = offset;
        tree[index].pendingCount = static_cast<std::uint16_t>(count);
        tree[index].expanded = true;
        return true;
    }

    void runWorker(int id, const SearchOptions& opt, Clock::time_point deadline, SearchContext& context)
    {
        std::mt19937 rng(opt.seed + static_cast<unsigned>(id));
        std::unique_lock<std::mutex> lock(context.mutex, std::defer_lock);
        int index = -1;
        bool active = false;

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
                    if (tree.size() < opt.maxNodes && !tree[index].expanded)
                    {
                        if (!expand(index, rng, deadline))
                        {
                            break;
                        }
                    }

                    if (Clock::now() >= deadline)
                    {
                        break;
                    }

                    // Elargissement progressif : approfondir les reponses et
                    // contre-murs sans attendre 128 simulations a chaque noeud.
                    const double width = 6 + 2*std::sqrt(static_cast<double>(tree[index].visits));
                    if (tree[index].pendingCount > 0 && tree.size() < opt.maxNodes && tree[index].childCount < width)
                    {
                        const auto move = moves[tree[index].movesOffset + tree[index].pendingCount - 1];
                        Node child;
                        child.state = tree[index].state;
                        child.previous = tree[index].previous;
                        child.reversal = move.type=='P' && Position{move.x,move.y} == child.previous[child.state.turn];
                        remember(child.previous,child.state,move);
                        child.state.applyLegalMove(move);
                        child.incoming = move;
                        child.parent = index;
                        child.nextSibling = tree[index].firstChild;
                        child.inFlight = 1;
                        const int next = static_cast<int>(tree.size());
                        tree.push_back(child);
                        // Retrouver le parent par indice apres une possible reallocation.
                        tree[index].firstChild = next;
                        ++tree[index].childCount;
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
                    const double logVisits = std::log(static_cast<double>(tree[index].visits)+1);
                    for (int c = tree[index].firstChild; c >= 0; c = tree[c].nextSibling)
                    {
                        const auto& child = tree[c];
                        // UCT : moyenne du bon joueur + exploration - penalite temporaire.
                        const double score = child.visits == 0 ? (child.inFlight == 0 ? std::numeric_limits<double>::infinity() : -0.1 * child.inFlight)
                            : sign * child.total / static_cast<double>(child.visits)
                            + opt.exploration * std::sqrt(logVisits / static_cast<double>(child.visits)) - 0.1 * child.inFlight
                            - (child.reversal ? 0.12 / std::sqrt(static_cast<double>(child.visits)) : 0.0);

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
                auto history = tree[index].previous;
                bool afterWall = tree[index].incoming.type != 'P';
                lock.unlock();

                for (int i = 0; i < opt.rolloutPlies && rollout.winner() < 0 && Clock::now() < deadline && !context.stop.load(); ++i)
                {
                    const auto move = simulationMove(rollout,history[rollout.turn],afterWall,rng,deadline);
                    remember(history,rollout,move);
                    afterWall = move.type != 'P';
                    rollout.applyLegalMove(move);
                }

                if (context.stop.load() || Clock::now() >= deadline)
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
        const int margin = std::min(100, std::max(std::min(20,opt.budgetMs/10), std::max(1, opt.budgetMs / (opt.Cores>1 ? 25 : 50))));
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

            if (canFinish(first))
            {
                for (auto m : initial.legalMoves())
                {
                    auto defended = initial;
                    defended.applyLegalMove(m);
                    if (!canFinish(defended))
                    {
                        result.move = m;
                        first = defended;
                        break;
                    }
                }
            }
            const bool safeFallback = !canFinish(first);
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
                if (!child.visits || (safeFallback && canFinish(child.state)))
                {
                    continue;
                }

                const double mean = sign * child.total / static_cast<double>(child.visits);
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

    History previous{{{-1,-1},{-1,-1}}};
    if (impl->root >= 0 && move.type == 'P')
    {
        const auto& old = impl->tree[impl->root];
        auto expected = old.state;
        expected.pawns[expected.turn] = {move.x,move.y};
        expected.turn = 1-expected.turn;
        if (expected == resultingState)
        {
            previous = old.previous;
            remember(previous,old.state,move);
        }
    }

    impl->resetTo(resultingState);
    impl->tree[impl->root].previous = previous;
}

void MCTS::reset() { impl->clear(); }

// Une instance temporaire preserve le comportement des anciens appels search().
SearchResult search(const GameState& state, const SearchOptions& options, const Evaluator& evaluator)
{
    MCTS engine(evaluator);
    return engine.search(state, options);
}
}