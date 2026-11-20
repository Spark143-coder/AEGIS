#pragma once
// src/ast/types.hpp
// Shared type-system vocabulary for the AST nodes and the semantic analyzer.
//
// The type enums and TypeInfo used to be split between ast/node.hpp and
// semantic/symbol_table.hpp. Codegen requires AST nodes to carry a cached
// TypeInfo of their own, which would force node.hpp to include the semantic
// header - a circular include (symbol_table.hpp already includes node.hpp).
// Everything both sides need therefore lives in this leaf header, below
// both ast/ and semantic/.

#include <algorithm>
#include <cstddef>
#include <string>

namespace ast {

enum class Secrecy {
    SEC,
    PUB
};

enum class PrimitiveType {
    BOOL,
    U8,
    U16,
    U32,
    U64,
    U128
};

enum class SymbolType {
    VARIABLE,
    ARRAY
};

enum class Mutability {
    CONST,
    MUT
};

// 128-bit integer used by literal tracking and u128 arithmetic
__extension__ typedef unsigned __int128 u128;

// Type-vocabulary helpers (shared by the analyzer, the printer, and codegen)

inline std::size_t bit_width(PrimitiveType type){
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

inline std::size_t byte_width(PrimitiveType type){
    return (bit_width(type) + 7) / 8;
}

inline bool literal_fits(u128 value, PrimitiveType type){
    if (type == PrimitiveType::BOOL){
        return false;
    }

    const std::size_t w = bit_width(type);

    if (w >= 128){
        return true;
    }
    return value < (static_cast<u128>(1) << w);
}

// Secrecy lattice join: pub sqsubseteq sec, tau(a odot b) = tau(a) cup tau(b)
inline Secrecy join(Secrecy a, Secrecy b){
    return (a == Secrecy::SEC || b == Secrecy::SEC) ? Secrecy::SEC : Secrecy::PUB;
}

inline std::string primitive_name(PrimitiveType type){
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

inline std::string u128_to_string(u128 value){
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

// Type information for variables, expressions, and return types
struct TypeInfo {
    PrimitiveType primitive_type = PrimitiveType::U32;
    Secrecy secrecy = Secrecy::PUB;
    Mutability mutability = Mutability::MUT;
    SymbolType symbol_type = SymbolType::VARIABLE;
    std::size_t array_size = 0;

    bool is_void = false;
    bool is_int_literal = false;
    u128 literal_value = 0;
    bool is_constant_value = false;

    static TypeInfo make_void(){
        TypeInfo t;
        t.is_void = true;
        return t;
    }

    static TypeInfo make_scalar(PrimitiveType type, Secrecy secrecy, Mutability mutability = Mutability::MUT){
        TypeInfo t;
        t.primitive_type = type;
        t.secrecy = secrecy;
        t.mutability = mutability;
        t.symbol_type = SymbolType::VARIABLE;
        return t;
    }

    static TypeInfo make_array(PrimitiveType type, Secrecy secrecy, std::size_t size, Mutability mutability = Mutability::MUT){
        TypeInfo t = make_scalar(type, secrecy, mutability);
        t.symbol_type = SymbolType::ARRAY;
        t.array_size = size;
        return t;
    }

    static TypeInfo make_literal(u128 value){
        TypeInfo t = make_scalar(PrimitiveType::U32, Secrecy::PUB);
        t.is_int_literal = true;
        t.literal_value = value;
        t.is_constant_value = true;
        return t;
    }

    bool is_array() const { return symbol_type == SymbolType::ARRAY; }
    bool is_scalar() const { return !is_void && !is_array(); }
    bool is_secret() const { return secrecy == Secrecy::SEC; }
    bool is_bool() const { return is_scalar() && !is_int_literal && primitive_type == PrimitiveType::BOOL; }

    bool same_base_type(const TypeInfo& other) const {
        return is_array() && other.is_array() && primitive_type == other.primitive_type && array_size == other.array_size;
    }

    std::string to_string() const {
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
};

}   // namespace ast
