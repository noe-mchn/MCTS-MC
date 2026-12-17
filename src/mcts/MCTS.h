#pragma once
#include "game/GameState.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

namespace quoridor
{

// Limites et parametres d'une recherche. La premiere limite atteinte arrete
// l'operation concernee ; aucune de ces valeurs ne constitue une preuve de victoire.
struct SearchOptions
{
    // Budget demande par l'arbitre ; search() garde une petite marge pour rendre le coup.
    int budgetMs = 1000;
    // Nombre de travailleurs, entre 1 et 255 comme dans le protocole.
    int Cores = 1;
    // Nombre maximal de simulations LANCEES pour cet appel, toutes threads confondues.
    int maxIterations = 100000;

    // Nombre maximal de demi-coups simules apres la descente dans l'arbre.
    int rolloutPlies = 8;

    // Profondeur maximale de la descente ; la simulation courte s'ajoute ensuite.
    int maxDepth = 80;

    // Une simulation peut creer un enfant. Laisser de la place pour les
    // 100 000 simulations ordinaires, la racine et une branche reutilisee.
    // Ce plafond inclut les noeuds conserves du tour precedent.
    std::size_t maxNodes = 120000;

    // Coefficient UCT : augmenter sa valeur encourage les branches peu visitees.
    double exploration = 1.4142135623730951;

    // Reproductible a iterations fixes avec un seul travailleur et le meme arbre.
    // En multithread, l'ordre de planification peut modifier les choix.
    std::uint32_t seed = 42;
    // Mode temoin d'Arena, sans preuves et avec la marge historique de MG 5.0.
    bool referenceMode = false;
    // Desactiver pour mesurer les murs avec le meme Solver et le meme delai.
    bool strategicWalls = false;
    // Variantes independantes pour les essais a poids constants.
    bool exactEndgame = true;
    bool preferProgress = false;
    bool saveWalls = false;
    // Verifier les gains forces en deux coups et les defenses uniques a la racine.
    bool tactical = false;
    // Profil Mobility : retours, sauts et valeur des murs restants.
    bool mobility = false;
    // Uniquement si la valeur depend du plateau et de poids immuables.
    // Les evaluateurs externes avec effets de bord restent compatibles.
    bool cacheEvaluations = false;
    // Positions reelles avant le tour courant. La vue ne vit que pendant
    // search() et ne doit pas etre modifiee tant que les threads travaillent.
    std::span<const GameState> priorPositions{};
};

// Coup retenu et mesures de cet appel. iterations ne compte que les nouvelles
// simulations ; nodes compte aussi les noeuds conserves du tour precedent.
struct SearchResult
{
    Move move;
    int iterations = 0;
    int cacheHits = 0;
    // Simulations terminees qui ont commence avec un arbre deja plein.
    // Les visites reutilisees ne sont pas incluses dans ce compteur.
    int fullTreeIterations = 0;
    // Nombre de visites anterieures du plateau obtenu (plafonne a deux).
    int priorOccurrences = 0;
    std::size_t nodes = 0;
    double elapsedMs = 0;
    std::size_t reusedNodes = 0;
    std::uint64_t reusedVisits = 0;
    // Identifiant absolu du gagnant demontre, ou -1 si la recherche ne sait pas.
    int provenWinner = -1;
    int reserveMs = 0;
    // Une table complete peut aussi conclure a un cycle sans victoire forcee.
    bool exactEndgame = false;
};

// Contrat : evaluer du point de vue du joueur AU TRAIT, idealement dans [-1,+1].
// Une valeur positive est favorable. Une heuristique ou un MLP entraine peut
// remplir ce role ; la recherche traite les positions terminales separement.
// Cette fonction est appelee en parallele : pas de mutation partagee non protegee.
using Evaluator = std::function<double(const GameState&)>;

// Heuristique par defaut : avantage de distance et de stock de murs, comprime par tanh.
double distanceEvaluation(const GameState& state);

// Moteur persistant : garder une instance par partie pour reutiliser l'arbre.
// Ses travailleurs sont internes ; ne pas appeler search/advance/reset en parallele
// sur la meme instance. L'evaluateur est fixe pendant sa vie : si ses poids changent,
// appeler reset() pour ne pas melanger les anciennes et nouvelles statistiques.
class MCTS
{
public:
    explicit MCTS(Evaluator evaluator = distanceEvaluation);
    ~MCTS();
    MCTS(const MCTS&) = delete;
    MCTS& operator=(const MCTS&) = delete;

    // Recherche sans modifier state ; attend tous les travailleurs avant de revenir
    // ou de relancer une exception. Seul provenWinner signale une preuve.
    SearchResult search(const GameState& state, const SearchOptions& options = {});

    // Apres CHAQUE coup reel (nous ou adversaire), promouvoir son enfant s'il existe
    // et si son plateau correspond exactement a resultingState. Sinon repartir
    // de cet etat. Appeler seulement apres validation/application du coup externe.
    void advance(Move move, const GameState& resultingState);

    // Nouvelle partie/evaluateur modifie : oublier les statistiques et les branches.
    void reset();

private:
    // Cache les details de stockage dans le .cpp et garde une interface legere.
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Compatibilite avec l'ancienne API : recherche ponctuelle sans conservation.
// Pour reutiliser l'arbre, utiliser MCTS::search() et MCTS::advance().
SearchResult search(const GameState& state, const SearchOptions& options = {}, const Evaluator& evaluator = distanceEvaluation);

}
