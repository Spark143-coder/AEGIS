#pragma once
#include <cstddef>
#include <string>
#include <vector>


namespace ast{
// abstract class (purely virtual, all other nodes should inherit from here)
// because we need different nodes for different rules (obviously) and we need to maybe store all those
// different node types in a vector<Node*> (for a code block -> vector of statements)
class Node{
public:
    virtual ~Node() = default;


    virtual std::string to_string(std::size_t indent = 0) const = 0;

protected:
    static std::string to_string_make_indent(std::size_t indent = 0);
};


class ProgramNode : public Node{
public:
    std::string to_string(std::size_t indent = 0) const override;

private:
    std::vector<Node*> declarations;
};


enum class Secrecy{
    SEC,
    PUB
};


enum class PrimitiveType{
    BOOL,
    U8,
    U16,
    U32,
    U64,
    U128
};


enum class SymbolType{
    VARIABLE,
    ARRAY
};


enum class Mutability{
    CONST,
    MUT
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
public:
    SymbolNode();

    std::string to_string(std::size_t indent) const override;

private:
    Mutability mutability_;
    Secrecy secrecy_;
    PrimitiveType primitive_type_;
    SymbolType symbol_type_;
    std::string identifier_;
    std::size_t array_size_;    // 0 for variables. don't create 2 new classes for arrays and variables
};

//AST Nodes for specific blocks {}
class BlockNode : public Node{
public:
    BlockNode();

    std::string to_string(std::size_t indent) const override;

private:
    std::vector<Node*> BlockStatements_;
};

//AST Nodes for function
class FunctionNode : public Node{
public:
    FunctionNode();

    std::string to_string(std::size_t indent) const override;

private:
    std::string fn_identifier_;
    std::vector<SymbolNode*> fn_arguments_;
    SymbolNode* return_signature_;
    BlockNode* fn_block_;
};

//AST node for variable declaration
class VariableNode : public Node{
public:
    VariableNode();

    std::string to_string(std::size_t indent) const override;

private:
    SymbolNode* variable_;
    Node* init_exp_;
};

}
