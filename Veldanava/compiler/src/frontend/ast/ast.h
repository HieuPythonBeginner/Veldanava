#pragma once
#include <string>
#include <vector>
#include <memory>
#include <unordered_set>

namespace ast {

enum class NodeKind {
    Program,
    Block,
    VarDecl,
    ConstDecl,
    Assign,
    BinaryExpr,
    UnaryExpr,
    Identifier,
    MemberExpr,
    AddressOfExpr,
    DerefExpr,
    Literal,
    ArrayLit,
    IndexExpr,
    IfStmt,
    WhileStmt,
    ForStmt,
    ReturnStmt,
    FuncDef,
    FuncCall,
    BreakStmt,
    ContinueStmt,
    ExprStmt,
    GenesisDecl,
    IncorporateStmt,
    SanctionBlock,
    GenesisKeywordBlock,
    FormatString,
    SwitchStmt,
    InitializeHeavenStmt,
    NamespaceDecl,
    ExportDecl,
};

enum class BinaryOp {
    Add, Sub, Mul, Div, Mod,
    AddAssign, SubAssign, MulAssign, DivAssign, ModAssign,
    Lt, Gt, Le, Ge, Eq, Ne,
    Shl, Shr,
    BitAnd, BitOr, BitXor,
    And, Or,
    Assign,
};

enum class UnaryOp {
    Neg, Not, BitNot,
    AddressOf, Deref,
    Inc, Dec,
};

enum class LiteralKind {
    Int, Float, Bool, String, Char,
};

struct OwnershipInfo {
    bool is_mutable = false;
    bool is_borrowed = false;
    int scope_level = 0;
};

// Phạm vi truy cập của func/genus/composaggregate và thành viên của chúng.
// Genesis_Imperium = private, Celestial_Innheritance = protected, Omniversal_Providence = public.
enum class Visibility { None, Private, Protected, Public };

struct Node {
    NodeKind kind;
    int line = 0;
    int col = 0;
    OwnershipInfo ownership;
    bool hot_path = false;
    int execution_count = 0;

    Node(NodeKind k) : kind(k) {}
    virtual ~Node() = default;
};

struct ProgramNode : Node {
    std::vector<std::unique_ptr<Node>> statements;
    bool is_sovereign = false;
    std::vector<std::string> dragonoid_names;
    std::unordered_set<std::string> genesis_keywords;
    std::vector<std::string> file_annotations;
    // Phạm vi đã dùng trong chương trình (tên từ khóa); phải được Sanction cấp phép.
    std::vector<std::string> used_visibilities;
    // Phạm vi đã được Sanction cấp phép (mọi khối Sanction trong tệp, kể cả lồng nhau).
    std::vector<std::string> granted_visibilities;
    // Kiểu dữ liệu nguyên thủy đã dùng / đã được Sanction cấp phép (Existential_Archetype: cấp tất cả).
    std::vector<std::string> used_types;
    std::vector<std::string> granted_types;
    bool all_types_granted = false;
    // Loại biến (establish/immutable/vessel_of_creation): dùng ở đâu cũng phải được Sanction cấp (theo loại).
    std::vector<std::string> used_var_kinds;
    std::vector<std::string> granted_var_kinds;
    // Primordial_Actuation: cấp phép mọi toán tử.
    bool ops_granted = false;
    ProgramNode() : Node(NodeKind::Program) {}
};

struct BlockNode : Node {
    std::vector<std::unique_ptr<Node>> statements;
    BlockNode() : Node(NodeKind::Block) {}
};

struct VarDeclNode : Node {
    std::string name;
    std::string type;
    std::unique_ptr<Node> initializer;
    Visibility visibility = Visibility::None;
    bool is_mutable = false;
    bool is_dragonoid = false;
    std::vector<std::string> annotations;
    VarDeclNode() : Node(NodeKind::VarDecl) {}
};

struct BinaryExprNode : Node {
    BinaryOp op;
    bool bridged = false;  // toán tử cùng dòng với '->+<-' gần nhất: được cấp phép ngầm
    std::unique_ptr<Node> left;
    std::unique_ptr<Node> right;
    BinaryExprNode() : Node(NodeKind::BinaryExpr) {}
};

struct UnaryExprNode : Node {
    UnaryOp op;
    std::unique_ptr<Node> operand;
    UnaryExprNode() : Node(NodeKind::UnaryExpr) {}
};

struct IdentifierNode : Node {
    std::string name;
    IdentifierNode() : Node(NodeKind::Identifier) {}
};

struct MemberExprNode : Node {
    std::unique_ptr<Node> object;
    std::string field;
    int field_index = -1;
    std::string field_type;
    MemberExprNode() : Node(NodeKind::MemberExpr) {}
};

struct AddressOfExprNode : Node {
    std::unique_ptr<Node> operand;
    AddressOfExprNode() : Node(NodeKind::AddressOfExpr) {}
};

struct DerefExprNode : Node {
    std::unique_ptr<Node> operand;
    DerefExprNode() : Node(NodeKind::DerefExpr) {}
};

struct LiteralNode : Node {
    LiteralKind kind;
    std::string value;
    LiteralNode() : Node(NodeKind::Literal) {}
};

struct FormatPart {
    bool is_expr = false;
    std::string literal;
    std::unique_ptr<Node> expr;
};

struct FormatStringNode : Node {
    std::vector<FormatPart> parts;
    FormatStringNode() : Node(NodeKind::FormatString) {}
};

struct ArrayLitNode : Node {
    std::vector<std::unique_ptr<Node>> elements;
    std::string element_type;
    ArrayLitNode() : Node(NodeKind::ArrayLit) {}
};

struct IndexExprNode : Node {
    std::unique_ptr<Node> object;
    std::unique_ptr<Node> index;
    std::string result_type;
    IndexExprNode() : Node(NodeKind::IndexExpr) {}
};

struct IfStmtNode : Node {
    std::unique_ptr<Node> condition;
    std::unique_ptr<Node> then_block;
    std::unique_ptr<Node> else_block;
    std::vector<std::pair<std::unique_ptr<Node>, std::unique_ptr<Node>>> elif_chain;
    IfStmtNode() : Node(NodeKind::IfStmt) {}
};

struct WhileStmtNode : Node {
    std::unique_ptr<Node> condition;
    std::unique_ptr<Node> body;
    WhileStmtNode() : Node(NodeKind::WhileStmt) {}
};

struct ForStmtNode : Node {
    std::string iterator;
    std::unique_ptr<Node> bound;
    std::unique_ptr<Node> body;
    ForStmtNode() : Node(NodeKind::ForStmt) {}
};

struct ReturnStmtNode : Node {
    std::unique_ptr<Node> value;
    ReturnStmtNode() : Node(NodeKind::ReturnStmt) {}
};

struct FuncDefNode : Node {
    std::string name;
    Visibility visibility = Visibility::None;
    std::vector<std::pair<std::string, std::string>> params;
    std::string return_type;
    std::unique_ptr<Node> body;
    bool is_exported = false;
    // extern func: khai báo hàm C-ABI (không có thân), gọi qua dlsym.
    bool is_extern = false;
    // Khai báo có dấu 'Sanction ->+<- genesis': được cấp phép ngầm.
    bool inline_sanctioned = false;
    FuncDefNode() : Node(NodeKind::FuncDef) {}
};

struct FuncCallNode : Node {
    std::string name;
    std::vector<std::unique_ptr<Node>> args;
    std::unique_ptr<Node> receiver;
    int field_index = -1;
    std::string receiver_type;
    std::string qualified_name;
    FuncCallNode() : Node(NodeKind::FuncCall) {}
};

struct BreakStmtNode : Node {
    BreakStmtNode() : Node(NodeKind::BreakStmt) {}
};

struct ContinueStmtNode : Node {
    ContinueStmtNode() : Node(NodeKind::ContinueStmt) {}
};

struct ExprStmtNode : Node {
    std::unique_ptr<Node> expression;
    ExprStmtNode() : Node(NodeKind::ExprStmt) {}
};

struct SwitchStmtNode : Node {
    std::unique_ptr<Node> condition;
    struct CaseClause {
        std::unique_ptr<Node> pattern;
        std::unique_ptr<Node> body;
        bool is_default = false;
        // Chỉ dùng khi is_recognition: mẫu Option/Result (existent, void, fulfilled, breached).
        std::string recog_ctor;    // tên mẫu, ví dụ "existent"
        std::string recog_bind;    // tên biến gán giá trị ("" nếu không có)
    };
    std::vector<CaseClause> cases;
    // recognition <biểu thức>: — khớp theo mẫu Option/Result thay vì so sánh giá trị.
    bool is_recognition = false;
    SwitchStmtNode() : Node(NodeKind::SwitchStmt) {}
};

struct GenesisDeclNode : Node {
    std::string kind;
    std::string name;
    Visibility visibility = Visibility::None;
    bool inline_sanctioned = false;  // 'Sanction ->+<- genesis'
    std::vector<std::pair<std::string, std::string>> params;
    std::string return_type;
    std::unique_ptr<Node> body;
    GenesisDeclNode() : Node(NodeKind::GenesisDecl) {}
};

enum class IncorporateMode {
    Whole,
    Selective,
};

struct IncorporateItem {
    std::string module;
    std::vector<std::string> symbols;
    IncorporateMode mode = IncorporateMode::Whole;
};

struct IncorporateNode : Node {
    std::vector<IncorporateItem> items;
    IncorporateNode() : Node(NodeKind::IncorporateStmt) {}
};

struct SanctionBlockNode : Node {
    std::vector<std::string> operators;
    std::vector<std::string> funcs;
    std::vector<std::string> oop;
    // Sanc_invoke / Sanc_genus / Sanc_composaggregate: (loại, tên). Loại: "invoke", "genus", "composaggregate".
    std::vector<std::pair<std::string, std::string>> decls;
    SanctionBlockNode() : Node(NodeKind::SanctionBlock) {}
};

struct GenesisKeywordBlockNode : Node {
    std::vector<std::string> keywords;
    GenesisKeywordBlockNode() : Node(NodeKind::GenesisKeywordBlock) {}
};

struct InitializeHeavenStmtNode : Node {
    InitializeHeavenStmtNode() : Node(NodeKind::InitializeHeavenStmt) {}
};

struct NamespaceDeclNode : Node {
    std::string name;
    std::vector<std::unique_ptr<Node>> body;
    NamespaceDeclNode() : Node(NodeKind::NamespaceDecl) {}
};

struct ExportDeclNode : Node {
    std::unique_ptr<Node> declaration;
    ExportDeclNode() : Node(NodeKind::ExportDecl) {}
};

}
