#pragma once
#include <string>
#include <unordered_set>

namespace parser {

inline const std::unordered_set<std::string>& get_language_keywords() {
    static const std::unordered_set<std::string> kws = {
        "verdict", "otherwise", "nextlaw", "endure", "traverse", "belong",
        "deliverance", "absolute_severance", "cycle_shift",
        "establish", "immutable", "vessel_of_creation",
        "invoke", "genus", "composaggregate", "spatial_link_core_to", "bond",
        "fate", "recognition", "fatebound", "baseline",
        "Initialize_Heaven", "Annotation", "foreign",
    };
    return kws;
}

inline const std::unordered_set<std::string>& get_builtin_operators() {
    static const std::unordered_set<std::string> ops = {
        "revelation", "println",
        "unification", "separation", "amplification", "fragmentation", "modulusesidue",
        "eq", "ne", "lt", "gt", "le", "ge",
        "conjunction", "alternity", "antithesis",
        "sin", "cos", "tan", "sqrt", "pow",
        "abs", "floor", "ceil", "min", "max",
        "cardinality", "domain_span", "invocation_count", "invocation_arguments",
    };
    return ops;
}

} // namespace parser
