#include "MCTS.h"
#include "Endgame.h"
#include "Simulation.h"
#include "Mobility.h"
#include "EvaluationCache.h"
#include <condition_variable>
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
using namespace detail;

// Conserver la menace detectee pendant le classement evite de regenerer
// les sauts du pion lors de la creation de chaque enfant du Solver.
struct Pending
{
    char type;
    std::uint8_t x, y;
    bool danger;
    Move move() const
    {
        return {type,x,y};
    }
};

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
    bool expanding = false; // un seul travailleur prepare les coups de ce noeud
    std::size_t movesOffset = 0;
    std::uint16_t pendingCount = 0;
    std::uint16_t childCount = 0;
    std::array<Position,2> previous{{{-1,-1},{-1,-1}}};
    bool reversal = false;
    int provenWinner = -1;
    std::uint16_t refuted = 0;
};

// Synchronisation d'UN appel a search(). Les reservations sont distinctes des
// simulations terminees pour respecter maxIterations meme avec plusieurs threads.
// mutex protege l'arbre, les arenes, started/completed et error. stop est atomique
// car les simulations le consultent sans prendre le mutex.
struct SearchContext
{
    std::mutex mutex;
    std::condition_variable published;
    int hits=0;
    int fullTreeIterations=0;
    int extraMs=0;
    int initialMarginMs=0;
    std::atomic<bool> stop{false};
    std::exception_ptr error;
    int started = 0;
    int completed = 0;
};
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
    std::vector<Pending> moves;
    bool strategic = false;
    bool progress=false, conserve=false;
    bool mobility=false;
    Mobility plan;
    Endgame ending;
    Move forward;
    // Un mur pose ne peut pas disparaitre. Seuls les deplacements du pion
    // peuvent donc retrouver une position de la partie. Verifier le plateau
    // complet une fois par coup puis lire la destination en O(1) dans UCT.
    std::array<int,81> repetitions{};

    void indexHistory(const GameState& current, std::span<const GameState> past)
    {
        repetitions.fill(0);
        const int me=current.turn;
        auto candidate=current;
        candidate.turn=1-me;
        for (const auto& position:past)
        {
            const auto p=position.pawns[me];
            candidate.pawns[me]=p;
            if (candidate==position && p.x>=0 && p.x<9 && p.y>=0 && p.y<9)
            {
                auto& n=repetitions[9*p.y+p.x];
                n=std::min(n+1,2);
            }
        }
    }

    int occurrences(Move m) const
    {
        return m.type=='P' ? repetitions[9*m.y+m.x] : 0;
    }

    std::array<int,128> wallScores{};

    // Une case par ancrage et orientation. Les pions ne sont jamais indexes.
    static int slot(Move m)
    {
        return (m.type=='V' ? 64 : 0) + m.y*8 + m.x;
    }

    // A la racine uniquement, essayer un second barrage apres une reponse
    // rapide du pion. On ne connait pas la vraie reponse (contre-mur possible),
    // donc le bonus reste borne et ne participe jamais aux preuves.
    void planWalls(const GameState& s, Clock::time_point limit)
    {
        wallScores.fill(0);
        const int me=s.turn, enemy=1-me;
        if (!s.wallsLeft[me] || Clock::now() >= limit)
        {
            return;
        }

        const std::array<GoalPath,2> paths{s.goalPath(0),s.goalPath(1)};
        for (char type : {'H','V'})
        {
            // Un mur hors du chemin choisi ne peut pas allonger ce chemin.
            auto mask=type=='H' ? paths[enemy].horizontal : paths[enemy].vertical;
            while (mask && Clock::now()<limit)
            {
                const int bit=std::countr_zero(mask);
                mask &= mask-1;
                const Move m{type,bit%8,bit/8};
                int gain;
                if (!s.wallGain(m, paths, gain))
                {
                    continue;
                }

                int& score=wallScores[slot(m)];
                score=std::clamp(gain,-3,4);
                if (s.wallsLeft[me] < 2 || gain < 0 || gain >= 4)
                {
                    continue;
                }

                auto next=s;
                next.applyLegalMove(m);
                const auto replies=next.pawnMoves();
                if (replies.empty() || canFinish(next))
                {
                    continue;
                }

                next.applyLegalMove(forwardMove(next,replies));
                const std::array<GoalPath,2> after{next.goalPath(0),next.goalPath(1)};
                int best=0;
                for (char second : {'H','V'})
                {
                    auto cuts=second=='H' ? after[enemy].horizontal : after[enemy].vertical;
                    while (cuts && Clock::now()<limit)
                    {
                        const int j=std::countr_zero(cuts);
                        cuts &= cuts-1;
                        int extra;
                        if (next.wallGain({ second,j % 8,j / 8 }, after, extra))
                        {
                            best = std::max(best, extra);
                        }
                    }
                }

                score+=std::clamp(gain+best-2,0,std::min(best,2));
            }
        }
    }

    int root = -1;
    bool needsCompaction = false;
    bool referenceMode = false;
    double extraReserveMs = 0;

    // Sous le verrou, chaque enfant resolu est compte une seule fois.
    // Un seul coup gagnant suffit. Une defaite exige que TOUS les coups,
    // y compris les murs encore en attente, donnent la victoire a l'autre.
    void prove(int index, int winner)
    {
        while (index >= 0 && tree[index].provenWinner < 0)
        {
            tree[index].provenWinner = winner;
            index = tree[index].parent;
            if (index < 0 || tree[index].provenWinner >= 0)
            {
                break;
            }

            auto& parent = tree[index];
            if (parent.state.turn == winner)
            {
                continue;
            }

            ++parent.refuted;
            if (parent.pendingCount || parent.refuted != parent.childCount)
            {
                break;
            }
        }
    }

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
        std::vector<Pending> keptMoves;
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
    bool expand(int index, std::mt19937& rng, Clock::time_point deadline, SearchContext& context, std::unique_lock<std::mutex>& lock)
    {
        if (tree[index].expanding)
        {
            context.published.wait_until(lock,deadline,[&]
            {
                return !tree[index].expanding || context.stop.load();
            });

            return tree[index].expanded && !context.stop.load();
        }

        // Aucun pointeur de l'arbre ne doit traverser ce deverrouillage.
        const auto s=tree[index].state;
        const auto previous=tree[index].previous[s.turn];
        tree[index].expanding=true;
        lock.unlock();
        struct Ranked
        {
            Move move;
            int priority;
            bool danger=false;
        };

        std::array<Ranked,136> pending;
        int count = 0;
        for (auto m : s.pawnMoves())
        {
            const bool back = Position{m.x,m.y} == previous;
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
                    if (Clock::now() >= deadline || context.stop.load())
                    {
                        lock.lock();
                        tree[index].expanding=false;
                        context.published.notify_all();
                        return false;
                    }

                    for (int x = 0; x < 8; ++x)
                    {
                        const Move m{ type,x,y };
                        int gain;
                        if (s.wallGain(m, paths, gain))
                        {
                            const int bonus = strategic && index==root ? std::max(0,wallScores[slot(m)]-std::max(0,gain)) : 0;
                            pending[count++] = { m,std::clamp(gain,-8,8)+bonus };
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
                    pending[i].danger = true;
                    pending[i].priority -= 32;
                }
            }
        }

        std::shuffle(pending.begin(),pending.begin()+count,rng);
        std::sort(pending.begin(),pending.begin()+count,[](const Ranked& a,const Ranked& b)
        {
            return a.priority < b.priority;
        });

        lock.lock();
        tree[index].expanding=false;
        context.published.notify_all();
        if (context.stop.load() || Clock::now() >= deadline)
        {
            return false;
        }

        const auto offset = moves.size();
        for (int i = 0; i < count; ++i)
        {
            const auto m=pending[i].move;
            moves.push_back({m.type,static_cast<std::uint8_t>(m.x),static_cast<std::uint8_t>(m.y),pending[i].danger});
        }

        tree[index].movesOffset = offset;
        tree[index].pendingCount = static_cast<std::uint16_t>(count);
        tree[index].expanded = true;
        return true;
    }

    void runWorker(int id, const SearchOptions& opt, Clock::time_point deadline, SearchContext& context)
    {
        const auto initialDeadline=deadline;
        auto previousStart=Clock::now();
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
            EvaluationCache cache(opt.cacheEvaluations);
            while (true)
            {
                lock.lock();
                const auto now=Clock::now();
                if (!opt.referenceMode && opt.budgetMs>=50)
                {
                    const auto gap=std::chrono::duration_cast<std::chrono::milliseconds>(now-previousStart).count();
                    const int cap=opt.budgetMs/3;
                    if (gap>=std::min(12, opt.budgetMs/10))
                    {
                        const int target=gap>=cap/2 ? cap : 2*static_cast<int>(gap);
                        context.extraMs=std::max(context.extraMs,target-context.initialMarginMs);
                    }

                    deadline=initialDeadline-std::chrono::milliseconds(context.extraMs);
                }

                previousStart=now;
                if (context.stop.load() || tree[root].provenWinner >= 0 || context.started >= opt.maxIterations || now >= deadline)
                {
                    break;
                }

                // Reserve AVANT de relacher le mutex : les simulations en cours
                // consomment aussi la limite. Aucun depassement avec maxIterations=1.
                ++context.started;
                const bool alreadyFull=tree.size()>=opt.maxNodes;
                index = root;
                ++tree[index].inFlight;
                active = true;
                int depth = 0;
                while (tree[index].state.winner() < 0 && depth < opt.maxDepth && Clock::now() < deadline && !context.stop.load())
                {
                    if (tree.size() < opt.maxNodes && !tree[index].expanded)
                    {
                        if (!expand(index, rng, deadline, context, lock))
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
                    if (tree[index].pendingCount > 0 && tree.size() < opt.maxNodes && tree[index].childCount - tree[index].refuted < width)
                    {
                        const auto pending = moves[tree[index].movesOffset + tree[index].pendingCount - 1];
                        const auto move = pending.move();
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
                        if (!opt.referenceMode)
                        {
                            const auto& position = tree[index].state;
                            const int winner = position.winner();
                            if (winner >= 0)
                            {
                                prove(index, winner);
                            }

                            else if (pending.danger)
                            {
                                prove(index, position.turn);
                            }
                        }

                        ++depth;
                        break;
                    }

                    if (tree[index].firstChild < 0)
                    {
                        break;
                    }

                    const double sign = tree[index].state.turn == 0 ? 1.0 : -1.0;
                    double best = -std::numeric_limits<double>::infinity();
                    int chosen = -1;
                    const double logVisits = std::log(static_cast<double>(tree[index].visits)+1);
                    for (int c = tree[index].firstChild; c >= 0; c = tree[c].nextSibling)
                    {
                        const auto& child = tree[c];
                        if (child.provenWinner >= 0)
                        {
                            continue;
                        }

                        // UCT : moyenne du bon joueur + exploration - penalite temporaire.
                        double score = child.visits == 0 ? (child.inFlight == 0 ? std::numeric_limits<double>::infinity() : -0.1 * child.inFlight)
                            : sign * child.total / static_cast<double>(child.visits)
                            + opt.exploration * std::sqrt(logVisits / static_cast<double>(child.visits)) - 0.1 * child.inFlight
                            - (child.reversal && !(mobility && index==root) ? 0.12 / std::sqrt(static_cast<double>(child.visits)) : 0.0);

                        if (index==root && child.visits && !opt.priorPositions.empty())
                        {
                            const int seen=occurrences(child.incoming);
                            score-=seen==2 ? 0.45 : (seen==1 ? 0.06 : 0.0);
                        }

                        // Le biais disparait avec les visites. Un sous-arbre
                        // promu profite lui aussi du plan recalcule ce tour.
                        if (strategic && index==root && child.incoming.type!='P' && child.visits)
                        {
                            const auto& s=tree[index].state;
                            const int stock=s.wallsLeft[s.turn];
                            const int cost=1+(stock<=2)+(stock<s.wallsLeft[1-s.turn]);
                            score+=0.18*(wallScores[slot(child.incoming)]-cost)/std::sqrt(static_cast<double>(child.visits));
                        }

                        if (index==root && child.visits && mobility)
                        {
                            score+=plan.bias(child.incoming,child.visits);
                        }

                        if (index==root && child.visits && (progress || (conserve && !mobility)))
                        {
                            const auto& s=tree[index].state;
                            const int stock=s.wallsLeft[s.turn];
                            double bias=progress && child.incoming==forward ? 0.24 : 0.0;
                            if (conserve && !mobility && child.incoming.type != 'P' && std::abs(s.pawns[1 - s.turn].y - (s.turn ? 8 : 0)) > 2)
                            {
                                bias -= 0.16 * ((stock <= 3) + (stock == 1) + (stock < s.wallsLeft[1 - s.turn]));
                            }

                            score+=bias/std::sqrt(static_cast<double>(child.visits));
                        }

                        if (score > best)
                        {
                            best = score;
                            chosen = c;
                        }
                    }

                    if (chosen < 0)
                    {
                        break;
                    }

                    index = chosen;
                    ++tree[index].inFlight;
                    ++depth;
                }

                auto rollout = tree[index].state;
                const int proof = tree[index].provenWinner;
                auto history = tree[index].previous;
                bool afterWall = tree[index].incoming.type != 'P';
                lock.unlock();

                for (int i = 0; proof < 0 && i < opt.rolloutPlies && rollout.winner() < 0 && Clock::now() < deadline && !context.stop.load(); ++i)
                {
                    const auto move = simulationMove(rollout,history[rollout.turn],afterWall,rng,deadline,strategic,mobility);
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

                bool hit=false;
                const double value = proof < 0 ? cache.evaluate(rollout,evaluator,hit) : (proof == 0 ? 1.0 : -1.0);
                lock.lock();
                for (int n = index; n >= 0; n = tree[n].parent)
                {
                    ++tree[n].visits;
                    tree[n].total += value;
                }

                releasePath();
                context.hits+=hit;
                ++context.completed;
                context.fullTreeIterations+=alreadyFull;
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
            context.published.notify_all();
        }
    }

    bool tacticalMove(const GameState& s, const SearchOptions& opt, Clock::time_point limit, SearchResult& result)
    {
        const int goal=s.turn ? 0 : 8;
        if (std::abs(s.pawns[s.turn].y - goal) > 4 || Clock::now() >= limit)
        {
            return false;
        }

        for (auto move : s.pawnMoves())
        {
            if (std::abs(move.y - goal) > 2 || occurrences(move) >= 2)
            {
                continue;
            }

            auto next=s;
            next.applyLegalMove(move);
            if (canFinish(next))
            {
                continue;
            }

            const auto replies=next.legalMoves();
            bool forced=!replies.empty();
            for (auto reply : replies)
            {
                if (Clock::now() >= limit)
                {
                    return false;
                }

                auto after=next;
                after.applyLegalMove(reply);
                if (after.winner()>=0 || !canFinish(after) || (reply.type=='P' && std::count(opt.priorPositions.begin(),opt.priorPositions.end(),after)>=2))
                {
                    forced=false;
                    break;
                }
            }

            if (forced)
            {
                result.move=move;
                result.provenWinner=s.turn;
                return true;
            }
        }

        return false;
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
        // Garder davantage de marge en parallele, puis absorber temporairement
        // les retards de jonction observes. Ne pas sacrifier plus de 20 % du
        // budget aux retards precedents, notamment si l'arbitre change le budget.
        const int historical = std::min(100, std::max(std::min(20,opt.budgetMs/10), std::max(1, opt.budgetMs / (opt.Cores>1 ? 25 : 50))));
        const int base = std::max(historical, std::min(120, opt.budgetMs / (opt.Cores>1 ? 16 : 32)));
        const int margin = opt.referenceMode ? historical : base + std::min(opt.budgetMs/5,static_cast<int>(extraReserveMs));
        const auto deadline = begin + std::chrono::milliseconds(std::max(0, opt.budgetMs - margin));
        SearchResult result;
        result.reserveMs = margin;
        result.move = forwardMove(initial, initial.pawnMoves());

        try
        {
            // Un plateau inattendu invalide le cache, sans risque de jouer un ancien coup.
            const bool useWalls=opt.strategicWalls && !opt.referenceMode;
            const bool useMobility=opt.mobility && !opt.referenceMode;
            bool reused = root >= 0 && tree[root].state == initial && referenceMode == opt.referenceMode && strategic==useWalls
                && progress==opt.preferProgress && conserve==opt.saveWalls && mobility==useMobility;

            progress=opt.preferProgress;
            mobility=useMobility;
            conserve=opt.saveWalls;
            forward=result.move;
            indexHistory(initial,opt.priorPositions);
            strategic=useWalls;
            referenceMode = opt.referenceMode;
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
                result.provenWinner = initial.turn;
                result.nodes = tree.size();
                result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now()-begin).count();
                return result;
            }

            if (opt.exactEndgame && !opt.referenceMode && !initial.wallsLeft[0] && !initial.wallsLeft[1]
                && opt.maxIterations>0 && opt.maxNodes>=Endgame::count && Clock::now()<deadline
                && ending.choose(initial,begin+(deadline-begin)/2,result))
            {
                result.nodes=tree.size();
                result.elapsedMs=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
                return result;
            }

            const bool tactics=opt.tactical && !opt.referenceMode && opt.maxIterations>0;
            const auto limit=std::min(deadline,begin+std::chrono::microseconds(std::min(opt.budgetMs,100)*20));
            if (tactics && tacticalMove(initial,opt,limit,result))
            {
                result.priorOccurrences=occurrences(result.move);
                result.nodes=tree.size();
                result.elapsedMs=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
                return result;
            }

            if (canFinish(first))
            {
                int safe=0;
                bool complete=tactics;
                for (auto m : initial.legalMoves())
                {
                    if (safe && Clock::now()>=limit)
                    {
                        complete=false;
                        break;
                    }

                    auto defended = initial;
                    defended.applyLegalMove(m);
                    if (!canFinish(defended))
                    {
                        if (++safe > 1)
                        {
                            break;
                        }

                        result.move = m;
                        first = defended;
                        if (!tactics)
                        {
                            break;
                        }
                    }
                }

                if (complete && safe==1 && occurrences(result.move)<2)
                {
                    result.nodes=tree.size();
                    result.priorOccurrences=occurrences(result.move);
                    result.elapsedMs=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
                    return result;
                }
            }
            const bool safeFallback = !canFinish(first);
            // Au plus 5 % du budget, plafonne a 3 ms, avant les travailleurs.
            if (strategic && opt.maxIterations > 0 && opt.maxNodes > 1 && tree[root].provenWinner < 0)
            {
                planWalls(initial, std::min(deadline, begin + std::chrono::microseconds(std::min(opt.budgetMs, 60) * 50)));
            }

            if (mobility && opt.maxIterations>0)
            {
                Position previous=tree[root].previous[initial.turn];
                const auto past=opt.priorPositions;
                if (past.size()>=2)
                {
                    const auto& old=past[past.size()-2];
                    previous=old.turn==initial.turn && old.horizontal==initial.horizontal && old.vertical==initial.vertical ? old.pawns[initial.turn] : Position{-1,-1};
                }

                plan.prepare(initial,previous,std::min(deadline,Clock::now()+std::chrono::milliseconds(2)));
            }

            const auto planned=tree.size()+static_cast<std::size_t>(opt.maxIterations);
            tree.reserve(std::min({opt.maxNodes,planned,std::size_t{120000}}));
            SearchContext context;
            context.initialMarginMs=margin;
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
                        for (int i = 1; i < workerCount && !context.stop.load() && Clock::now() < deadline; ++i)
                        {
                            threads.emplace_back([&, i] { runWorker(i, opt, deadline, context); });
                        }

                        if (!context.stop.load() && Clock::now() < deadline)
                        {
                            runWorker(0, opt, deadline, context);
                        }
                    }

                    catch (...)
                    {
                        // Un lancement peut echouer alors que d'autres threads tournent.
                        // Les prevenir et les joindre avant de laisser remonter l'erreur.
                        context.stop.store(true);
                        context.published.notify_all();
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
            result.reserveMs+=context.extraMs;
            result.cacheHits=context.hits;
            result.fullTreeIterations=context.fullTreeIterations;
            result.provenWinner = tree[root].provenWinner;

            // Choix final sans bonus d'exploration : N, puis Q du joueur courant.
            // Les visites conservees font partie de la decision, pas du budget de cet appel.
            int chosen = -1;
            double bestMean = -2;
            int alternative = -1;
            const double sign = initial.turn == 0 ? 1.0 : -1.0;
            for (int c = tree[root].firstChild; c >= 0; c = tree[c].nextSibling)
            {
                const auto& child = tree[c];
                if (child.provenWinner == initial.turn)
                {
                    result.move = child.incoming;
                    break;
                }

                if (child.provenWinner >= 0 && result.provenWinner < 0)
                {
                    continue;
                }

                if (!child.visits || (opt.referenceMode && safeFallback && canFinish(child.state)))
                {
                    continue;
                }

                const double mean = sign * child.total / static_cast<double>(child.visits);
                if (occurrences(child.incoming) < 2 && child.provenWinner < 0 && mean >= -0.75 && (alternative<0 || child.visits>tree[alternative].visits))
                {
                    alternative = c;
                }

                if (chosen < 0 || child.visits > tree[chosen].visits || (child.visits == tree[chosen].visits && mean > bestMean))
                {
                    chosen = c;
                    bestMean = mean;
                    result.move = child.incoming;
                }
            }

            if (result.provenWinner < 0 && alternative >= 0 && occurrences(result.move) == 2)
            {
                result.move = tree[alternative].incoming;
            }

            // Si tous les enfants examines perdent, essayer un coup encore
            // inconnu plutot que de rejouer une defaite deja demontree.
            if (chosen < 0 && result.provenWinner < 0 && tree[root].refuted)
            {
                for (int i=tree[root].pendingCount; i>0; --i)
                {
                    const auto pending = moves[tree[root].movesOffset+i-1];
                    const auto m = pending.move();
                    if (!pending.danger)
                    {
                        result.move=m;
                        break;
                    }
                }
            }

            result.priorOccurrences=occurrences(result.move);
            result.nodes = tree.size();
            result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now()-begin).count();
            if (!opt.referenceMode)
            {
                const double delay = result.elapsedMs - (opt.budgetMs-result.reserveMs);
                extraReserveMs = std::clamp(std::max(extraReserveMs*0.85, delay+2-base),0.0,250.0);
            }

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

void MCTS::reset()
{
    impl->clear();
    impl->extraReserveMs = 0;
    impl->ending.table.clear();
}

// Une instance temporaire preserve le comportement des anciens appels search().
SearchResult search(const GameState& state, const SearchOptions& options, const Evaluator& evaluator)
{
    MCTS engine(evaluator);
    return engine.search(state, options);
}
}