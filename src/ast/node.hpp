#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "ast/types.hpp"

namespace codegen { class CodeGenerator; }

namespace semantic { class SemanticAnalyzer; }

namespace ast{
// abstract class (purely virtual, all other nodes should inherit from here)
// because we need different nodes for different rules (obviously) and we need to maybe store all those
// different node types in a vector<Node*> (for a code block -> vector of statements)
class Node{
public:
    virtual ~Node() noexcept = default;


    virtual std::string to_string(std::size_t indent = 0) const = 0;

    // Frozen type information, filled in by SemanticAnalyzer during the analysis
    // pass (bottom-up, i.e. exactly when the visit() result propagates upward).
    // Codegen reads this instead of re-deriving width/secrecy/arrayness.
    // Kept silent in to_string() so parser/integration golden dumps stay identical.
    void set_cached_type(const TypeInfo& info){
        cached_type_ = info;
        type_cached_ = true;
    }

    const TypeInfo& cached_type() const { return cached_type_; }
    bool has_cached_type() const { return type_cached_; }

protected:
    static std::string to_string_make_indent(std::size_t indent = 0);

    TypeInfo cached_type_;     // valid only when type_cached_ is true
    bool type_cached_ = false;
};


class ProgramNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    ProgramNode(std::vector<Node*> declarations);
    ~ProgramNode() override;
    std::string to_string(std::size_t indent = 0) const override;

private:
    std::vector<Node*> declarations_;
};


//Binary Operators including arithmetic,logical, bitwise
enum class Operator{
    PLUS,
    MINUS,
    MUL,
    DIV,
    MODULO,
    BIT_AND,
    BIT_OR,
    BIT_XOR,
    BIT_SHIFT_LEFT,
    BIT_SHIFT_RIGHT,
    GREATER_THAN,
    GREATER_THAN_EQUALS_TO,
    LESS_THAN,
    LESS_THAN_EQUALS_TO,
    EQUALS_TO,
    NOT_EQUALS_TO,
    LOGICAL_AND,
    LOGICAL_OR
};

//Unary operators
enum class UnaryOperator{
    LOGICAL_NOT,
    BIT_NOT
};

//AEGIS specific operators
enum class AEGISOperator{
    DECLASSIFY,
    LEN,
    ROTL,
    ROTR,
    CT_MUL,
    CT_DIV,
    CT_REM
};

class SymbolNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    SymbolNode(Mutability mutability,Secrecy secrecy,PrimitiveType primitive_type,SymbolType symbol_type,std::string identifier,std::size_t array_size);
    std::string to_string(std::size_t indent) const override;

private:
    Mutability mutability_;
    Secrecy secrecy_;
    PrimitiveType primitive_type_;
    SymbolType symbol_type_;
    std::string identifier_;
    std::size_t array_size_;    // 0 for variables. don't create 2 new classes for arrays and variables
};

class ArgumentNode : public Node {
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    ArgumentNode(Secrecy secrecy, PrimitiveType primitive_type, SymbolType symbol_type, std::string identifier, std::size_t array_size, bool is_const_ref);
    std::string to_string(std::size_t indent) const override;
private:
    Secrecy secrecy_;
    PrimitiveType primitive_type_;
    SymbolType symbol_type_;
    std::string identifier_;
    std::size_t array_size_;
    bool is_const_ref_;
};

class ReturnTypeNode : public Node {
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    ReturnTypeNode(Secrecy secrecy, PrimitiveType primitive_type, SymbolType symbol_type, std::size_t array_size);
    std::string to_string(std::size_t indent) const override;
private:
    Secrecy secrecy_;
    PrimitiveType primitive_type_;
    SymbolType symbol_type_;
    std::size_t array_size_;
};

//AST Nodes for specific blocks {}
class BlockNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    BlockNode(std::vector<Node*> BlockStatements);
    ~BlockNode() override;

    std::string to_string(std::size_t indent) const override;

private:
    std::vector<Node*> BlockStatements_;
};

//AST Nodes for function
class FunctionNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    FunctionNode(std::string fn_identifier,std::vector<ArgumentNode*> fn_arguments,ReturnTypeNode* return_signature,BlockNode* fn_block);
    ~FunctionNode() override;

    std::string to_string(std::size_t indent) const override;

private:
    std::string fn_identifier_;
    std::vector<ArgumentNode*> fn_arguments_;
    ReturnTypeNode* return_signature_;
    BlockNode* fn_block_;
};

//AST node for variable declaration
class VariableNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    VariableNode(SymbolNode* variable,Node* init_exp);
    ~VariableNode() override;

    std::string to_string(std::size_t indent) const override;

private:
    SymbolNode* variable_;
    Node* init_exp_;
};

//AST node for Assignments
class AssignmentNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    AssignmentNode(Node* target,Node* expression);
    ~AssignmentNode() override;

    std::string to_string(std::size_t indent) const override;

private:
    Node* target_;
    Node* expression_;
};

//AST node for if/else
class IfNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    IfNode(Node* condExp,BlockNode* IfBody,BlockNode* ElseBody);
    ~IfNode() override;

    std::string to_string(std::size_t indent) const override;

private:
    Node* condExp_;
    BlockNode* IfBody_;
    BlockNode* ElseBody_;
};

//AST node for for loop
class ForLoopNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    ForLoopNode(Node* InitStatement,Node* CondExpression,Node* UpdateStatement,BlockNode* Body);
    ~ForLoopNode() override;

    std::string to_string(std::size_t indent) const override;

private:
    Node* InitStatement_;
    Node* CondExpression_;
    Node* UpdateStatement_;
    BlockNode* Body_;

};

//AST node for while loop
class WhileLoopNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    WhileLoopNode(Node* CondExpression,BlockNode* Body);
    ~WhileLoopNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    Node* CondExpression_;
    BlockNode* Body_;
};

//AST node for returning statement of function
class ReturnNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    ReturnNode(Node* ReturnExp);
    ~ReturnNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    Node* ReturnExp_;
};

//AST node for zeroize
class ZeroizeNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    ZeroizeNode(Node* Target);
    ~ZeroizeNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    Node* Target_;
};

class BinaryOperationNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    BinaryOperationNode(Node* LeftExp,Operator BinOp,Node* RightExp);
    ~BinaryOperationNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    Node* LeftExp_;
    Operator BinOp_;
    Node* RightExp_;
};

class UnaryOperationNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    UnaryOperationNode(UnaryOperator UnOp,Node* TargetExp);
    ~UnaryOperationNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    UnaryOperator UnOp_;
    Node* TargetExp_;
};

class TernaryNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    TernaryNode(Node* CondExpression,Node* TruePath,Node* FalsePath);
    ~TernaryNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    Node* CondExpression_;
    Node* TruePath_;
    Node* FalsePath_;
};

class TypeCastNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    TypeCastNode(Node* Expression,PrimitiveType Type);
    ~TypeCastNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    Node* Expression_;
    PrimitiveType Type_;
};

class FunctionCallNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    FunctionCallNode(std::string FnName,std::vector<Node*> Arguments);
    ~FunctionCallNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    std::string FnName_;
    std::vector<Node*> Arguments_;
};

class AEGISNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    AEGISNode(AEGISOperator Op,std::vector<Node*> Arguments);
    ~AEGISNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    AEGISOperator Op_;
    std::vector<Node*> Arguments_;
};

class ArrayAccessNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    ArrayAccessNode(std::string Identifier,Node* Index);
    ~ArrayAccessNode() override;

    std::string to_string(std::size_t indent) const override;
private:
    std::string Identifier_;
    Node* Index_;
};

class IdentifierNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    IdentifierNode(std::string Identifier);

    std::string to_string(std::size_t indent) const override;
private:
    std::string Identifier_;
};

class IntegerNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    IntegerNode(std::string RawValue);

    std::string to_string(std::size_t indent) const override;

    std::string get_value() const {return RawValue_;}
private:
    std::string RawValue_;
};

class BooleanNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    BooleanNode(bool value);

    std::string to_string(std::size_t indent) const override;
private:
    bool value_;
};

class ArrayInitNode : public Node{
    friend class semantic::SemanticAnalyzer;
    friend class codegen::CodeGenerator;
public:
    ArrayInitNode(std::vector<Node*> InitValue);
    ~ArrayInitNode() override;

    std::string to_string(std::size_t indent) const override;

private:
    std::vector<Node*> InitValue_;
};

}
