#include "semantic/symbol_table.hpp"
#include <stdexcept>

namespace semantic {

// Type-vocabulary helpers (bit_width, literal_fits, join, primitive_name,
// u128_to_string) and the TypeInfo factories/methods now live inline in
// ast/types.hpp so both the AST layer and this layer share one definition.

// SymbolTable
SymbolTable::SymbolTable(){
    scopes_.emplace_back();
}

void SymbolTable::enter_scope(){
    scopes_.emplace_back();
}

void SymbolTable::exit_scope(){
    if (scopes_.size() <= 1){
        throw std::logic_error("SymbolTable::exit_scope: attempted to pop the global scope");
    }
    scopes_.pop_back();
}

bool SymbolTable::declare_symbol(const std::string& name, const TypeInfo& info){
    if (lookup_symbol(name) != nullptr) return false;
    scopes_.back().emplace(name, info);
    return true;
}

const TypeInfo* SymbolTable::lookup_symbol(const std::string& name) const {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it){
        auto found = it->find(name);
        if (found != it->end()) return &found->second;
    }
    return nullptr;
}

const TypeInfo* SymbolTable::lookup_symbol_current_scope(const std::string& name) const {
    auto found = scopes_.back().find(name);
    return found == scopes_.back().end() ? nullptr : &found->second;
}

bool SymbolTable::declare_function(const FunctionInfo& info){
    return functions_.emplace(info.name, info).second;
}

const FunctionInfo* SymbolTable::lookup_function(const std::string& name) const {
    auto found = functions_.find(name);
    return found == functions_.end() ? nullptr : &found->second;
}

}