#pragma once
#include "ast/node.hpp"
#include "ast/types.hpp"
#include <ostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace codegen {

enum class Storage {
    LocalAlloca,   // local array alloca
    GlobalArray,   // global constant array
    ElementPtr,    // array pointer parameter
    ScalarSlot,    // local scalar alloca
};

struct Value {
    std::string operand;   // SSA register, literal, or pointer
    ast::TypeInfo type;
    bool pointer = false;
};

struct Binding {
    std::string ptr;
    Storage storage;
    ast::TypeInfo type;
};

struct ZeroBuf {
    std::string slot;
    bool is_array;
    ast::TypeInfo type;
};

struct FunctionSig {
    std::string name;
    std::vector<ast::TypeInfo> params;
    ast::TypeInfo ret;
};

// Generates textual LLVM IR from the typed AST.
class CodeGenerator {
public:
    bool generate(ast::ProgramNode* program, std::ostream& out);
    void set_simd(bool on){ simd_ = on; }

    static std::string ir_type(ast::PrimitiveType t);
    static std::string ir_type_from_bits(unsigned bits);

private:
    // Naming
    std::string new_tmp();
    std::string new_label();
    std::string fn_symbol(const std::string& name) const;

    // Emission helpers
    void emit(const std::string& line);
    void emit_prologue(const std::string& line);
    void start_block(const std::string& label);
    Binding& lookup(const std::string& name);
    void declare(const std::string& name, const Binding& b);

    // Module
    void collect_signatures(ast::ProgramNode* program);
    void emit_global_const(ast::VariableNode* node);
    void emit_function(ast::FunctionNode* node);

    // Constant-time arithmetic helpers
    void ensure_declared_intrinsic(const std::string& line);
    void ensure_ct_helper(ast::PrimitiveType w, bool div_mode, bool rem_mode);
    void emit_ct_mul_helper(ast::PrimitiveType w);
    void emit_ct_div_helper(ast::PrimitiveType w);
    void emit_ct_rem_helper(ast::PrimitiveType w);

    // Statements
    void gen_stmt(ast::Node* n);
    void gen_block(ast::BlockNode* n);
    void gen_decl(ast::VariableNode* n);
    void gen_assign(ast::AssignmentNode* n);
    void gen_if(ast::IfNode* n);
    void gen_for(ast::ForLoopNode* n);
    void gen_while(ast::WhileLoopNode* n);
    void gen_return(ast::ReturnNode* n);
    void gen_zeroize_intrinsic(ast::ZeroizeNode* n);
    void gen_zeroize_buf(const Binding& b);
    void scrub(const std::string& ptr, const ast::TypeInfo& type);
    void epilogue_zeroize_stores();
    void emit_ret_void();

    // Expressions
    Value gen_expr(ast::Node* n);
    Value gen_identifier(ast::IdentifierNode* n);
    Value gen_binary(ast::BinaryOperationNode* n);
    Value gen_binary_arith(ast::BinaryOperationNode* n, Value l, Value r);
    Value gen_binary_relational(ast::BinaryOperationNode* n, Value l, Value r);
    Value gen_array_equality(ast::BinaryOperationNode* n, Value l, Value r, bool want_equality);
    Value gen_unary(ast::UnaryOperationNode* n);
    Value gen_ternary(ast::TernaryNode* n);
    Value gen_cast(ast::TypeCastNode* n);
    Value gen_array_access(ast::ArrayAccessNode* n);
    Value gen_array_element_ptr(const Binding& arr, const std::string& idx_operand);
    Value gen_oblivious_scan(const Binding& arr, const Value& idx);
    
    std::vector<std::string> gen_batched_scan(const Binding& arr, const std::vector<Value>& idxs);
    std::vector<std::string> gen_batched_scan_simd(const Binding& arr, const std::vector<Value>& idxs);
    bool simd_eligible(const Binding& arr, const std::vector<Value>& idxs) const;
    bool try_gen_batched_lookup_loop(ast::ForLoopNode* n);
    static bool batch_safe_expr(ast::Node* n, const std::string& counter, const std::string& dst);
    static bool is_identifier(ast::Node* n, const std::string& name);
    Value gen_call(ast::FunctionCallNode* n, const std::string* sret_dest);
    Value gen_aegis(ast::AEGISNode* n);
    Value promote_literal(const Value& v, ast::PrimitiveType target);
    std::string asm_mask_barrier(const std::string& mask_ssa, unsigned width);

    static bool always_returns(ast::Node* n);

    // Module state
    std::ostringstream module_;
    std::ostringstream helpers_;
    std::unordered_map<std::string, FunctionSig> fns_;
    std::unordered_set<std::string> declared_intrinsics_;
    std::unordered_set<std::string> emitted_helpers_;
    bool simd_ = false;

    // Per-function state
    std::ostringstream pro_;
    std::ostringstream body_;
    std::vector<std::unordered_map<std::string, Binding>> scopes_;
    std::vector<ZeroBuf> zeroize_list_;
    std::size_t tmp_ = 0;
    std::size_t label_ = 0;
    bool terminated_ = false;
    FunctionSig sig_;
};

}   // namespace codegen
