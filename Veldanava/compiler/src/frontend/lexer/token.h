#pragma once
#include <string>

namespace lexer {

enum class TokenType {
    Eof, Error,
    IntLit, FloatLit, BoolLit, StringLit, CharLit, Ident, FStringLit,
    Add, Sub, Mul, Div, Mod,
    Assign, Eq, Ne, Lt, Gt, Le, Ge,
    AndKw, OrKw, NotKw,
    BitAnd, BitOr, BitXor, BitNot,
    Shl, Shr,
    AddAssign, SubAssign, MulAssign, DivAssign, ModAssign,
    Inc, Dec,
    RArrow,
    LParen, RParen, LBrace, RBrace, LBracket, RBracket,
    Comma, Semi, Colon, Dot,
    If, Else, Elif, While, For, Return, Break, Continue,
    In,
    Let, Const, Var, Func, Class, Struct, Ptr, Ref,
    Genesis, GenesisBlock, Incorporate, Sanction, Primordial_Regalia,
    Pre_Descent, Beginning_Eden,
    I32, I64, U32, U64, F32, F64, Bool, Void, String, Char,
    Indent, Dedent,
    Switch, Match, Default, Case,
    Initialize_Heaven,
    Namespace, Export, Extern,
    DoubleColon, Only,
    Annotation,
    SancInvoke, SancGenus, SancComposaggregate,
    InlineSanction,              // ->+<-  (sanction ->+<- genesis)
    Private, Protected, Public,  // Genesis_Imperium, Celestial_Innheritance, Omniversal_Providence
    SanctionPrefix,              // sanction (thường): tiền tố của 'sanction ->+<- genesis'
    PrimordialActuation,         // Primordial_Actuation: cả nhóm toán tử (trong Sanction:)
    OntologicalDominion,         // Ontological_Dominion: cả nhóm phạm vi (trong Sanction:)
    ExistentialArchetype,        // Existential_Archetype: cả nhóm kiểu dữ liệu (trong Sanction:)
};

struct Token {
    TokenType type;
    std::string lexeme;
    int line;
    int col;

    Token(TokenType t, const std::string& l, int ln = 0, int c = 0)
        : type(t), lexeme(l), line(ln), col(c) {}
};

}
