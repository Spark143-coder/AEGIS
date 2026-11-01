#include "semantic/symbol_table.hpp"
#include <algorithm>
#include <stdexcept>

namespace semantic {

using namespace ast;

// Helpers
std::size_t bit_width(PrimitiveType type){
    switch (type){
        case PrimitiveType::BOOL: return 1;
        case PrimitiveType::U8: return 8;
        case PrimitiveType::U16: return 16;
        case PrimitiveType::U32: return 32;
        case PrimitiveType::U64: return 64;
        case PrimitiveType::U128: return 128;
    }
    return 0;
}

bool literal_fits(u128 value, PrimitiveType type){
    if (type == PrimitiveType::BOOL){
        return false;
    }

    const std::size_t w = bit_width(type);
    
    if (w >= 128){
        return true;
    }
    return value < (static_cast<u128>(1) << w);
}

Secrecy join(Secrecy a, Secrecy b){
    return (a == Secrecy::SEC || b == Secrecy::SEC) ? Secrecy::SEC : Secrecy::PUB;
}

std::string primitive_name(PrimitiveType type){
    switch (type){
        case PrimitiveType::BOOL: return "bool";
        case PrimitiveType::U8: return "u8";
        case PrimitiveType::U16: return "u16";
        case PrimitiveType::U32: return "u32";
        case PrimitiveType::U64: return "u64";
        case PrimitiveType::U128: return "u128";
    }
    return "unknown";
}

std::string u128_to_string(u128 value){
    if (value == 0){
        return "0";
    }

    std::string s;
    while (value > 0){
        s += static_cast<char>('0' + static_cast<int>(value % 10));
        value /= 10;
    }
    std::reverse(s.begin(), s.end());
    return s;
}

// TypeInfo
TypeInfo TypeInfo::make_void(){
    TypeInfo t;
    t.is_void = true;
    return t;
}

TypeInfo TypeInfo::make_scalar(PrimitiveType type, Secrecy secrecy, Mutability mutability){
    TypeInfo t;
    t.primitive_type = type;
    t.secrecy = secrecy;
    t.mutability = mutability;
    t.symbol_type = SymbolType::VARIABLE;
    return t;
}

TypeInfo TypeInfo::make_array(PrimitiveType type, Secrecy secrecy, std::size_t size, Mutability mutability){
    TypeInfo t = make_scalar(type, secrecy, mutability);
    t.symbol_type = SymbolType::ARRAY;
    t.array_size = size;
    return t;
}

TypeInfo TypeInfo::make_literal(u128 value){
    TypeInfo t = make_scalar(PrimitiveType::U32, Secrecy::PUB);
    t.is_int_literal = true;
    t.literal_value = value;
    t.is_constant_value = true;
    return t;
}

bool TypeInfo::same_base_type(const TypeInfo& other) const {
    return is_array() && other.is_array() && primitive_type == other.primitive_type && array_size == other.array_size;
}

std::string TypeInfo::to_string() const {
    if (is_void){
        return "void";
    }

    if (is_int_literal){
        return "integer literal";
    }
    
    std::string s = (secrecy == Secrecy::SEC) ? "sec " : "pub ";
    s += primitive_name(primitive_type);

    if (is_array()){
        s += "[" + std::to_string(array_size) + "]";
    }
    return s;
}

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