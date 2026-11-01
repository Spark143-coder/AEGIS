#pragma once
#include "ast/node.hpp"
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace semantic {

__extension__ typedef unsigned __int128 u128;

std::size_t bit_width(ast::PrimitiveType type);
bool literal_fits(u128 value, ast::PrimitiveType type);
ast::Secrecy join(ast::Secrecy a, ast::Secrecy b);
std::string primitive_name(ast::PrimitiveType type);
std::string u128_to_string(u128 value);

// Type information for variables, expressions, and return types
struct TypeInfo {
    ast::PrimitiveType primitive_type = ast::PrimitiveType::U32;
    ast::Secrecy secrecy = ast::Secrecy::PUB;
    ast::Mutability mutability = ast::Mutability::MUT;
    ast::SymbolType symbol_type = ast::SymbolType::VARIABLE;
    std::size_t array_size = 0;

    bool is_void = false;
    bool is_int_literal = false;
    u128 literal_value = 0;
    bool is_constant_value = false;

    static TypeInfo make_void();
    static TypeInfo make_scalar(ast::PrimitiveType type, ast::Secrecy secrecy, ast::Mutability mutability = ast::Mutability::MUT);
    static TypeInfo make_array(ast::PrimitiveType type, ast::Secrecy secrecy, std::size_t size, ast::Mutability mutability = ast::Mutability::MUT);
    static TypeInfo make_literal(u128 value);

    bool is_array() const { return symbol_type == ast::SymbolType::ARRAY; }
    bool is_scalar() const { return !is_void && !is_array(); }
    bool is_secret() const { return secrecy == ast::Secrecy::SEC; }
    bool is_bool() const { return is_scalar() && !is_int_literal && primitive_type == ast::PrimitiveType::BOOL; }

    bool same_base_type(const TypeInfo& other) const;
    std::string to_string() const;
};

struct FunctionInfo {
    std::string name;
    std::vector<TypeInfo> parameters;
    TypeInfo return_type = TypeInfo::make_void();
};

// Scope manager and global function table
class SymbolTable {
public:
    SymbolTable();

    void enter_scope();
    void exit_scope();

    bool declare_symbol(const std::string& name, const TypeInfo& info);
    const TypeInfo* lookup_symbol(const std::string& name) const;
    const TypeInfo* lookup_symbol_current_scope(const std::string& name) const;

    std::size_t scope_depth() const { return scopes_.size(); }
    bool is_global_scope() const { return scopes_.size() == 1; }

    bool declare_function(const FunctionInfo& info);
    const FunctionInfo* lookup_function(const std::string& name) const;

private:
    std::vector<std::unordered_map<std::string, TypeInfo>> scopes_;
    std::unordered_map<std::string, FunctionInfo> functions_;
};

}