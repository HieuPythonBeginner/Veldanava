#pragma once
#include "token.h"
#include <unordered_map>

namespace lexer {

inline std::unordered_map<std::string, TokenType> get_keywords() {
    return {
        {"verdict", TokenType::If},
        {"otherwise", TokenType::Else},
        {"nextlaw", TokenType::Elif},
        {"endure", TokenType::While},
        {"traverse", TokenType::For},
        {"belong", TokenType::In},
        {"absolute_severance", TokenType::Break},
        {"cycle_shift", TokenType::Continue},
        {"deliverance", TokenType::Return},
        {"establish", TokenType::Let},
        {"immutable", TokenType::Const},
        {"vessel_of_creation", TokenType::Var},
        {"invoke", TokenType::Func},
        {"genus", TokenType::Class},
        {"composaggregate", TokenType::Struct},
        {"spatial_link_core_to", TokenType::Ptr},
        {"bond", TokenType::Ref},
        {"genesis", TokenType::Genesis},
        {"Genesis", TokenType::GenesisBlock},
        {"Incorporate", TokenType::Incorporate},
        {"Sanction", TokenType::Sanction},
        {"Sanc_invoke", TokenType::SancInvoke},
        {"Sanc_genus", TokenType::SancGenus},
        {"Sanc_composaggregate", TokenType::SancComposaggregate},
        {"Primordial_Regalia", TokenType::Primordial_Regalia},
        {"origin_integer32", TokenType::I32},
        {"origin_integer64", TokenType::I64},
        {"origin_unsigned32", TokenType::U32},
        {"origin_unsigned64", TokenType::U64},
        {"astral_float32", TokenType::F32},
        {"astral_float64", TokenType::F64},
        {"judgment", TokenType::Bool},
        {"veracious", TokenType::BoolLit},
        {"fallacious", TokenType::BoolLit},
        {"inscription", TokenType::String},
        {"rune", TokenType::Char},
        {"nihility", TokenType::Void},
        {"conjunction", TokenType::AndKw},
        {"alternity", TokenType::OrKw},
        {"antithesis", TokenType::NotKw},
        {"fate", TokenType::Switch},
        {"recognition", TokenType::Match},
        {"baseline", TokenType::Default},
        {"fatebound", TokenType::Case},
        {"Initialize_Heaven", TokenType::Initialize_Heaven},
        {"realm", TokenType::Namespace},
        {"proclaim", TokenType::Export},
        {"foreign", TokenType::Extern},
        {"sanctioned_only", TokenType::Only},
        {"Genesis_Imperium", TokenType::Private},
        {"Celestial_Innheritance", TokenType::Protected},
        {"Omniversal_Providence", TokenType::Public},
    };
}

}
