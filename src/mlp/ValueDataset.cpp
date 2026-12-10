#include "ValueDataset.h"
#include "ValueModel.h"
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace quoridor
{
namespace
{
// Ce schema numerique n'a pas de champs entre guillemets. Rejeter une autre forme
// plutot que de decaler silencieusement les colonnes d'un fichier different.
std::vector<std::string> split(const std::string& line)
{
    if (line.find('"') != std::string::npos)
    {
        throw std::runtime_error("Quoted CSV fields unsupported");
    }

    std::vector<std::string> fields;
    std::istringstream input(line);
    std::string field;
    while (std::getline(input, field, ','))
    {
        fields.push_back(field);
    }
    return fields;
}

double number(const std::string& text)
{
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    double n;
    if (!(input >> n) || !std::isfinite(n))
    {
        throw std::runtime_error("Invalid CSV number");
    }

    input>>std::ws;
    if (!input.eof())
    {
        throw std::runtime_error("Trailing text in CSV number");
    }
    return n;
}
}

ValueDataset loadValueDataset(const std::filesystem::path& csv)
{
    std::ifstream file(csv);
    std::string line;
    if (!std::getline(file, line))
    {
        throw std::runtime_error("Missing or empty dataset");
    }

    if (!line.empty() && line.back() == '\r')
    {
        line.pop_back();
    }

    const auto headers=split(line);
    std::map<std::string,std::size_t> columns;
    for (std::size_t i = 0; i < headers.size(); ++i)
    {
        if (!columns.emplace(headers[i], i).second)
        {
            throw std::runtime_error("Duplicate CSV column");
        }
    }

    for (auto key : ValueFeatureNames)
    {
        if (!columns.contains(key))
        {
            throw std::runtime_error(std::string("Missing feature: ") + key);
        }
    }

    for (auto key : { "game_id","turn","label","my_progress","is_pawn_move" })
    {
        if (!columns.contains(key))
        {
            throw std::runtime_error(std::string("Missing column: ") + key);
        }
    }

    struct Group { ValueGame game; std::vector<int> labels; double finalDistance=0, progress=0, pawn=0; };
    std::map<std::string,Group> groups;
    ValueDataset result;
    std::size_t row=1;
    while (std::getline(file,line))
    {
        ++row;
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }

        if (line.empty())
        {
            continue;
        }

        try
        {
            const auto fields=split(line);
            if (fields.size() != headers.size())
            {
                throw std::runtime_error("Wrong column count");
            }

            auto get=[&](const char* key)
            {
                return number(fields[columns.at(key)]);
            };

            const auto& id=fields[columns.at("game_id")];
            if (id.empty())
            {
                throw std::runtime_error("Empty game ID");
            }

            auto& g=groups[id];
            g.game.id=id;
            if (get("turn") != static_cast<double>(g.game.samples.size() + 1))
            {
                throw std::runtime_error("Turns must be consecutive and start at 1");
            }

            const double label=get("label");
            if (label != 1 && label != -1)
            {
                throw std::runtime_error("Expected a win/loss label");
            }

            RawValueFeatures raw;
            for (std::size_t i = 0; i < 12; ++i)
            {
                raw[i] = get(ValueFeatureNames[i]);
            }

            g.game.samples.push_back({normalizeValueFeatures(raw),{label}});
            g.labels.push_back(static_cast<int>(label));
            g.finalDistance=raw[0]; g.progress=get("my_progress"); g.pawn=get("is_pawn_move");
            ++result.originalRows;
        }

        catch (const std::exception& e)
        {
            throw std::runtime_error("CSV row "+std::to_string(row)+": "+e.what());
        }
    }

    if (!file.eof())
    {
        throw std::runtime_error("Dataset read failure");
    }

    result.originalGames=groups.size();
    std::set<std::string> sequences;
    for (auto& [id,g] : groups)
    {
        // Verification de la convention deduite du fichier : le dernier joueur
        // avance jusqu'a sa cible et porte +1 ; les labels alternent avec le trait.
        // Ces colonnes de fin servent au controle, JAMAIS aux entrees du reseau.
        if (g.labels.back() != 1 || g.pawn != 1 || std::abs(g.finalDistance - g.progress) > 1e-9)
        {
            throw std::runtime_error("Unconfirmed final outcome for " + id);
        }

        for (std::size_t i = 0; i < g.labels.size(); ++i)
        {
            if (g.labels[i] != ((g.labels.size() - 1 - i) % 2 == 0 ? 1 : -1))
            {
                throw std::runtime_error("Inconsistent winner labels for " + id);
            }
        }

        std::ostringstream signature;
        signature.imbue(std::locale::classic());
        signature<<std::setprecision(17);
        for (const auto& sample : g.game.samples)
        {
            for (double x : sample.inputs)
            {
                signature << x << ',';
            }

            signature<<sample.expected[0]<<';';
        }

        if (sequences.insert(signature.str()).second)
        {
            result.games.push_back(std::move(g.game));
        }

        else ++result.duplicateGames;
    }

    if (result.games.size() < 10)
    {
        throw std::runtime_error("Need at least 10 distinct games for grouped splits");
    }

    return result;
}
}