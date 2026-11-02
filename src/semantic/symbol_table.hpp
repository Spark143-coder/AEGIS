#pragma once
#include "ast/node.hpp"
#include "ast/types.hpp"
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace semantic {

// The type vocabulary now lives in ast/types.hpp (shared with the AST nodes,
// which need to cache TypeInfo for codegen). These aliases keep every
// existing unqualified use inside namespace semantic compiling unchanged.
using TypeInfo = ast::TypeInfo;
using u128 = ast::u128;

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