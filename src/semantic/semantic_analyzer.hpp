#pragma once
#include "ast/node.hpp"
#include "semantic/symbol_table.hpp"
#include <stdexcept>
#include <string>
#include <vector>

namespace semantic {

class SemanticError : public std::runtime_error {
public:
    explicit SemanticError(const std::string& message) : std::runtime_error(message) {}
};

class SemanticAnalyzer {
public:
    bool analyze(ast::ProgramNode* program);
    const std::vector<std::string>& errors() const { return errors_; }

private:
    // Statement nodes
    void visit(ast::ProgramNode* node);
    void visit(ast::FunctionNode* node);
    void visit(ast::BlockNode* node);
    void visit(ast::VariableNode* node);
    void visit(ast::AssignmentNode* node);
    void visit(ast::IfNode* node);
    void visit(ast::ForLoopNode* node);
    void visit(ast::WhileLoopNode* node);
    void visit(ast::ReturnNode* node);
    void visit(ast::ZeroizeNode* node);

    // Expression nodes
    TypeInfo visit(ast::BinaryOperationNode* node);
    TypeInfo visit(ast::UnaryOperationNode* node);
    TypeInfo visit(ast::TernaryNode* node);
    TypeInfo visit(ast::TypeCastNode* node);
    TypeInfo visit(ast::FunctionCallNode* node);
    TypeInfo visit(ast::AEGISNode* node);
    TypeInfo visit(ast::ArrayAccessNode* node);
    TypeInfo visit(ast::IdentifierNode* node);
    TypeInfo visit(ast::IntegerNode* node);
    TypeInfo visit(ast::BooleanNode* node);
    TypeInfo visit(ast::ArrayInitNode* node);

    // Dispatchers and helpers
    void analyze_statement(ast::Node* node);
    TypeInfo analyze_expression(ast::Node* node);
    TypeInfo analyze_expression_impl(ast::Node* node);
    TypeInfo analyze_lvalue(ast::Node* node);
    TypeInfo analyze_builtin_call(ast::FunctionCallNode* node);

    [[noreturn]] void error(const std::string& message) const;
    TypeInfo type_from_symbol(const ast::SymbolNode* symbol) const;
    bool declare_function(ast::FunctionNode* fn);
    TypeInfo lookup_variable(const std::string& name) const;
    TypeInfo mutable_array_target(ast::Node* node, const std::string& context) const;
    TypeInfo check_array_index(const TypeInfo& array, const std::string& name, ast::Node* index_node, bool is_write);

    void check_assignable(const TypeInfo& target, const TypeInfo& value, const std::string& context) const;
    void check_argument(const TypeInfo& param, const TypeInfo& arg, const std::string& context) const;
    TypeInfo unify_scalars(const TypeInfo& l, const TypeInfo& r, const std::string& context) const;
    void require_integer(const TypeInfo& t, const std::string& context) const;
    void require_public_bool(const TypeInfo& t, const std::string& what) const;
    void require_arg_count(const std::string& name, std::size_t actual, std::size_t expected) const;
    bool always_returns(const ast::Node* node) const;

    SymbolTable table_;
    const FunctionInfo* current_function_ = nullptr;
    std::vector<std::string> errors_;
};

}