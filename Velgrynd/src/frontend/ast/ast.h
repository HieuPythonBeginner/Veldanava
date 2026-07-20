#pragma once
#include <string>
#include <vector>
#include <memory>

namespace ast {

enum class NodeKind {
    Program, Block, VarDecl, Assign, BinaryExpr, UnaryExpr,
    Identifier, MemberExpr, Literal, ArrayLit, IndexExpr,
    IfStmt, WhileStmt, ForStmt, ReturnStmt, FuncDef, FuncCall,
    BreakStmt, ContinueStmt, ExprStmt,
    IgniteStmt, AccelerateStmt, OverdriveStmt, BurstStmt,
    ParallelBlock, ScorchStmt, BlazeStmt, WarpStmt,
    InfernoForStmt, LeapStmt
};

enum class LiteralKind { Int, Float, Bool, String, Char };
enum class BinaryOp { Add, Sub, Mul, Div, Mod, Lt, Gt, Le, Ge, Eq, Ne, And, Or };
enum class UnaryOp { Neg, Not };

struct Node {
    NodeKind kind;
    int line = 0, col = 0;
    int optimization_flags = 0;
    Node(NodeKind k) : kind(k) {}
    virtual ~Node() = default;
};

struct ProgramNode : Node {
    std::vector<std::unique_ptr<Node>> statements;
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
    bool is_mutable;
    VarDeclNode() : Node(NodeKind::VarDecl) {}
};

struct AssignNode : Node {
    std::unique_ptr<Node> target;
    std::unique_ptr<Node> value;
    AssignNode() : Node(NodeKind::Assign) {}
};

struct BinaryExprNode : Node {
    BinaryOp op;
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
    MemberExprNode() : Node(NodeKind::MemberExpr) {}
};

struct LiteralNode : Node {
    LiteralKind lit_kind;
    std::string value;
    LiteralNode() : Node(NodeKind::Literal) {}
};

struct ArrayLitNode : Node {
    std::vector<std::unique_ptr<Node>> elements;
    ArrayLitNode() : Node(NodeKind::ArrayLit) {}
};

struct IndexExprNode : Node {
    std::unique_ptr<Node> array;
    std::unique_ptr<Node> index;
    IndexExprNode() : Node(NodeKind::IndexExpr) {}
};

struct IfStmtNode : Node {
    std::unique_ptr<Node> condition;
    std::unique_ptr<BlockNode> then_block;
    std::unique_ptr<BlockNode> else_block;
    std::vector<std::pair<std::unique_ptr<Node>, std::unique_ptr<BlockNode>>> elifs;
    IfStmtNode() : Node(NodeKind::IfStmt) {}
};

struct WhileStmtNode : Node {
    std::unique_ptr<Node> condition;
    std::unique_ptr<BlockNode> body;
    WhileStmtNode() : Node(NodeKind::WhileStmt) {}
};

struct ForStmtNode : Node {
    std::string var;
    std::unique_ptr<Node> iterable;
    std::unique_ptr<BlockNode> body;
    ForStmtNode() : Node(NodeKind::ForStmt) {}
};

struct ReturnStmtNode : Node {
    std::unique_ptr<Node> value;
    ReturnStmtNode() : Node(NodeKind::ReturnStmt) {}
};

struct FuncDefNode : Node {
    std::string name;
    std::string kind;
    std::vector<std::string> params;
    std::unique_ptr<BlockNode> body;
    FuncDefNode() : Node(NodeKind::FuncDef) {}
};

struct FuncCallNode : Node {
    std::string callee;
    std::vector<std::unique_ptr<Node>> args;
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

struct IgniteStmtNode : Node {
    IgniteStmtNode() : Node(NodeKind::IgniteStmt) {}
};

struct AccelerateStmtNode : Node {
    std::unique_ptr<Node> loop;
    AccelerateStmtNode() : Node(NodeKind::AccelerateStmt) {}
};

struct OverdriveStmtNode : Node {
    OverdriveStmtNode() : Node(NodeKind::OverdriveStmt) {}
};

struct BurstStmtNode : Node {
    std::string func_name;
    BurstStmtNode() : Node(NodeKind::BurstStmt) {}
};

struct ParallelBlockNode : Node {
    std::unique_ptr<BlockNode> body;
    ParallelBlockNode() : Node(NodeKind::ParallelBlock) {}
};

struct ScorchStmtNode : Node {
    ScorchStmtNode() : Node(NodeKind::ScorchStmt) {}
};

struct BlazeStmtNode : Node {
    std::string resource;
    BlazeStmtNode() : Node(NodeKind::BlazeStmt) {}
};

struct WarpStmtNode : Node {
    std::string target;
    WarpStmtNode() : Node(NodeKind::WarpStmt) {}
};

struct InfernoForStmtNode : Node {
    std::string var;
    std::unique_ptr<Node> iterable;
    std::unique_ptr<BlockNode> body;
    InfernoForStmtNode() : Node(NodeKind::InfernoForStmt) {}
};

struct LeapStmtNode : Node {
    std::string cluster;
    LeapStmtNode() : Node(NodeKind::LeapStmt) {}
};

}
