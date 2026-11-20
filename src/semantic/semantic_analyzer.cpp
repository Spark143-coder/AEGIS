#include "semantic/semantic_analyzer.hpp"
#include <algorithm>
#include <unordered_set>

namespace semantic {

using namespace ast;

namespace {

struct ScopeGuard {
    SymbolTable& table;
    explicit ScopeGuard(SymbolTable& t) : table(t){
        table.enter_scope();
    }
    ~ScopeGuard(){
        table.exit_scope();
    }
    ScopeGuard(const ScopeGuard&) = delete;
    ScopeGuard& operator=(const ScopeGuard&) = delete;
};

bool is_builtin_name(const std::string& n){
    return n == "read" || n == "read_hex" || n == "print" || n == "print_hex";
}

bool parse_integer_literal(const std::string& raw, u128& out){
    const std::string& s = raw;

    if (s.empty()){
        return false;
    }

    unsigned base = 10;
    std::size_t pos = 0;
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')){
        base = 16;
        pos = 2;
    }

    const u128 max = ~static_cast<u128>(0);
    u128 value = 0;
    for (; pos < s.size(); ++pos){
        const char c = s[pos];
        unsigned digit;
        if (c >= '0' && c <= '9'){
            digit = static_cast<unsigned>(c - '0');
        }
        else if (c >= 'a' && c <= 'f'){
            digit = static_cast<unsigned>(c - 'a') + 10;
        }
        else if (c >= 'A' && c <= 'F'){
            digit = static_cast<unsigned>(c - 'A') + 10;
        }
        else{
            return false;
        }

        if (digit >= base){
            return false;
        }

        if (value > (max - digit) / base){
            return false;
        }
        value = value * base + digit;
    }

    out = value;
    return true;
}

PrimitiveType literal_default_type(u128 v){
    if (literal_fits(v, PrimitiveType::U32)){
        return PrimitiveType::U32;
    }

    if (literal_fits(v, PrimitiveType::U64)){
        return PrimitiveType::U64;
    }
    return PrimitiveType::U128;
}

std::string op_symbol(Operator op){
    switch (op){
        case Operator::PLUS: return "+";
        case Operator::MINUS: return "-";
        case Operator::MUL: return "*";
        case Operator::DIV: return "/";
        case Operator::MODULO: return "%";
        case Operator::BIT_AND: return "&";
        case Operator::BIT_OR: return "|";
        case Operator::BIT_XOR: return "^";
        case Operator::BIT_SHIFT_LEFT: return "<<";
        case Operator::BIT_SHIFT_RIGHT: return ">>";
        case Operator::GREATER_THAN: return ">";
        case Operator::GREATER_THAN_EQUALS_TO: return ">=";
        case Operator::LESS_THAN: return "<";
        case Operator::LESS_THAN_EQUALS_TO: return "<=";
        case Operator::EQUALS_TO: return "==";
        case Operator::NOT_EQUALS_TO: return "!=";
        case Operator::LOGICAL_AND: return "&&";
        case Operator::LOGICAL_OR: return "||";
    }
    return "?";
}

std::string aegis_name(AEGISOperator op){
    switch (op){
        case AEGISOperator::DECLASSIFY: return "declassify";
        case AEGISOperator::LEN: return "len";
        case AEGISOperator::ROTL: return "rotl";
        case AEGISOperator::ROTR: return "rotr";
        case AEGISOperator::CT_MUL: return "ct_mul";
        case AEGISOperator::CT_DIV: return "ct_div";
        case AEGISOperator::CT_REM: return "ct_rem";
    }
    return "?";
}

// Compile-time evaluation of an operator over two exact integer constants.
// Returns false when the result is not representable in 128 bits (or the operator is not
// foldable); the caller then falls back to ordinary typed arithmetic.
bool fold_literals(Operator op, u128 a, u128 b, u128& out){
    const u128 max = ~static_cast<u128>(0);
    switch (op){
        case Operator::PLUS:
            if (a > max - b) return false;
            out = a + b;
            return true;
        case Operator::MINUS:
            if (a < b) return false;
            out = a - b;
            return true;
        case Operator::MUL:
            if (a != 0 && b > max / a) return false;
            out = a * b;
            return true;
        case Operator::DIV:
            if (b == 0) return false;
            out = a / b;
            return true;
        case Operator::MODULO:
            if (b == 0) return false;
            out = a % b;
            return true;
        case Operator::BIT_AND: out = a & b; return true;
        case Operator::BIT_OR:  out = a | b; return true;
        case Operator::BIT_XOR: out = a ^ b; return true;
        case Operator::BIT_SHIFT_LEFT:
            if (b >= 128) return false;
            if (b == 0){ out = a; return true; }
            if ((a >> (128 - static_cast<unsigned>(b))) != 0) return false;
            out = a << static_cast<unsigned>(b);
            return true;
        case Operator::BIT_SHIFT_RIGHT:
            out = (b >= 128) ? 0 : (a >> static_cast<unsigned>(b));
            return true;
        default:
            return false;
    }
}

constexpr std::size_t kMaxObliviousTable = 256;

// Global consts are emitted as LLVM `constant` initializers, so their value must be known
// at compile time: an integer constant expression (literals, folded arithmetic, len()) or true/false.
bool is_compile_time_constant(const TypeInfo& t, const Node* n){
    return (t.is_int_literal && t.is_constant_value) || dynamic_cast<const BooleanNode*>(n) != nullptr;
}

}

void SemanticAnalyzer::error(const std::string& message) const {
    if (current_function_){
        throw SemanticError("in function '" + current_function_->name + "': " + message);
    }
    throw SemanticError(message);
}

bool SemanticAnalyzer::analyze(ProgramNode* program){
    errors_.clear();
    table_ = SymbolTable();
    current_function_ = nullptr;
    if (!program){
        errors_.push_back("internal error: null program node");
        return false;
    }
    visit(program);
    return errors_.empty();
}

// Program, functions, blocks, and declarations
void SemanticAnalyzer::visit(ProgramNode* node){
    std::unordered_set<const FunctionNode*> registered;
    for (Node* decl : node->declarations_){
        if (auto* fn = dynamic_cast<FunctionNode*>(decl)){
            try {
                if (declare_function(fn)){
                    registered.insert(fn);
                }
            }
            catch (const SemanticError& e){
                errors_.push_back(e.what());
            }
            current_function_ = nullptr;
        }
    }

    for (Node* decl : node->declarations_){
        try {
            if (!decl){
                continue;
            }

            if (auto* fn = dynamic_cast<FunctionNode*>(decl)){
                if (registered.count(fn)){
                    visit(fn);
                }
            }
            else if (auto* var = dynamic_cast<VariableNode*>(decl)){
                visit(var);
            }
            else{
                error("only function definitions and 'const' declarations are allowed at top level");
            }
        }
        catch (const SemanticError& e){
            errors_.push_back(e.what());
        }
        current_function_ = nullptr;
    }
}

TypeInfo SemanticAnalyzer::type_from_symbol(const SymbolNode* s) const {
    if (!s){
        error("internal error: null symbol node");
    }

    if (s->symbol_type_ == SymbolType::ARRAY){
        if (s->array_size_ == 0){
            error("array '" + s->identifier_ + "' must have a non-zero size");
        }
        return TypeInfo::make_array(s->primitive_type_, s->secrecy_, s->array_size_, s->mutability_);
    }
    return TypeInfo::make_scalar(s->primitive_type_, s->secrecy_, s->mutability_);
}

bool SemanticAnalyzer::declare_function(FunctionNode* fn){
    const std::string& name = fn->fn_identifier_;
    if (name.empty()){
        error("function with an empty name");
    }

    if (is_builtin_name(name)){
        error("'" + name + "' is a built-in and cannot be redefined");
    }

    // The I/O builtins lower to runtime symbols named aegis_<builtin>_<type>[_array]
    if (name.rfind("aegis_", 0) == 0){
        error("'" + name + "': function names starting with 'aegis_' are reserved for the compiler runtime");
    }

    FunctionInfo info;
    info.name = name;

    std::unordered_set<std::string> seen;
    for (ArgumentNode* p : fn->fn_arguments_){
        if (!p){
            error("function '" + name + "': null parameter");
        }

        if (p->identifier_.empty()){
            error("function '" + name + "': parameter without a name");
        }

        if (!seen.insert(p->identifier_).second){
            error("function '" + name + "': duplicate parameter '" + p->identifier_ + "'");
        }

        if (p->symbol_type_ == SymbolType::ARRAY && p->array_size_ == 0){
            error("function '" + name + "': array parameter '" + p->identifier_ + "' must have a non-zero size");
        }
        info.parameters.push_back(TypeInfo{p->primitive_type_, p->secrecy_,
                                           p->is_const_ref_ ? Mutability::CONST : Mutability::MUT,
                                           p->symbol_type_, p->array_size_});
    }

    if (fn->return_signature_ && fn->return_signature_->symbol_type_ == SymbolType::ARRAY){
        error("function '" + name + "': functions cannot return arrays; arrays are passed by reference, so write the result into an array parameter");
    }
    info.return_type = fn->return_signature_ ? TypeInfo{fn->return_signature_->primitive_type_, fn->return_signature_->secrecy_, Mutability::MUT, fn->return_signature_->symbol_type_, fn->return_signature_->array_size_} : TypeInfo::make_void();

    if (!table_.declare_function(info)){
        error("function '" + name + "' is defined more than once");
    }
    return true;
}

void SemanticAnalyzer::visit(FunctionNode* node){
    current_function_ = table_.lookup_function(node->fn_identifier_);
    if (!node->fn_block_){
        error("function has no body");
    }

    ScopeGuard params_scope(table_);
    for (ArgumentNode* p : node->fn_arguments_){
        TypeInfo t{p->primitive_type_, p->secrecy_,
                   p->is_const_ref_ ? Mutability::CONST : Mutability::MUT,
                   p->symbol_type_, p->array_size_};
        if (!table_.declare_symbol(p->identifier_, t)){
            error("parameter '" + p->identifier_ + "' shadows an existing global symbol");
        }
        p->set_cached_type(t);
    }

    if (node->return_signature_){
        node->return_signature_->set_cached_type(current_function_->return_type);
    }
    node->set_cached_type(current_function_->return_type);

    visit(node->fn_block_);

    if (!current_function_->return_type.is_void && !always_returns(node->fn_block_)){
        error("not all control paths return a value of type " + current_function_->return_type.to_string());
    }
    current_function_ = nullptr;
}

void SemanticAnalyzer::visit(BlockNode* node){
    ScopeGuard scope(table_);
    for (Node* stmt : node->BlockStatements_){
        analyze_statement(stmt);
    }
}

void SemanticAnalyzer::visit(VariableNode* node){
    SymbolNode* sym = node->variable_;
    if (!sym){
        error("internal error: variable declaration without a symbol");
    }

    const std::string& name = sym->identifier_;
    if (name.empty()){
        error("variable declaration without a name");
    }

    if (table_.is_global_scope() && sym->mutability_ != Mutability::CONST){
        error("global '" + name + "' must be declared 'const' (globals are read-only tables)");
    }

    if (table_.lookup_symbol_current_scope(name)){
        error("redeclaration of '" + name + "' in the same scope");
    }

    if (table_.lookup_symbol(name)){
        error("'" + name + "' shadows a variable from an enclosing scope (shadowing is forbidden)");
    }

    const TypeInfo declared = type_from_symbol(sym);
    const std::string ctx = "initializer of '" + name + "'";

    if (declared.is_array()){
        if (!node->init_exp_){
            if (declared.mutability == Mutability::CONST){
                error("const array '" + name + "' must be initialized");
            }
        }
        else if (auto* list = dynamic_cast<ArrayInitNode*>(node->init_exp_)){
            if (list->InitValue_.size() != declared.array_size){
                error(ctx + ": expected " + std::to_string(declared.array_size) + " elements but found " + std::to_string(list->InitValue_.size()));
            }
            const TypeInfo elem = TypeInfo::make_scalar(declared.primitive_type, declared.secrecy);
            std::size_t idx = 0;
            for (Node* e : list->InitValue_){
                if (!e){
                    error("internal error: null array element");
                }
                TypeInfo et = analyze_expression(e);
                if (et.is_array()){
                    error(ctx + ": nested arrays are not supported");
                }
                check_assignable(elem, et, ctx + " (element " + std::to_string(idx) + ")");
                if (table_.is_global_scope() && !is_compile_time_constant(et, e)){
                    error(ctx + " (element " + std::to_string(idx) + "): global const initializers must be compile-time constants");
                }
                ++idx;
            }
            list->set_cached_type(declared);
        }
        else if (dynamic_cast<FunctionCallNode*>(node->init_exp_)){
            TypeInfo v = analyze_expression(node->init_exp_);
            check_assignable(declared, v, ctx);
        }
        else{
            error(ctx + ": arrays can only be initialized with an array literal or a function call");
        }
    }
    else{
        if (!node->init_exp_){
            error("scalar '" + name + "' must be initialized at declaration");
        }
        TypeInfo v = analyze_expression(node->init_exp_);
        check_assignable(declared, v, ctx);
        if (table_.is_global_scope() && !is_compile_time_constant(v, node->init_exp_)){
            error(ctx + ": global const initializers must be compile-time constants (an integer constant expression or true/false)");
        }
    }

    sym->set_cached_type(declared);
    node->set_cached_type(declared);
    table_.declare_symbol(name, declared);
}

// Statements
void SemanticAnalyzer::analyze_statement(Node* n){
    if (!n){
        return;
    }

    if (auto* p = dynamic_cast<VariableNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<AssignmentNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<IfNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<ForLoopNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<WhileLoopNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<ReturnNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<ZeroizeNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<BlockNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<FunctionCallNode*>(n)){
        (void)analyze_expression(p);
        return;
    }

    if (dynamic_cast<FunctionNode*>(n)){
        error("function definitions are only allowed at top level");
    }
    error("expression statement has no effect");
}

void SemanticAnalyzer::visit(AssignmentNode* node){
    if (!node->target_ || !node->expression_){
        error("internal error: incomplete assignment");
    }
    TypeInfo target = analyze_lvalue(node->target_);
    TypeInfo value = analyze_expression(node->expression_);
    check_assignable(target, value, "assignment");
}

TypeInfo SemanticAnalyzer::analyze_lvalue(Node* n){
    if (auto* id = dynamic_cast<IdentifierNode*>(n)){
        TypeInfo t = lookup_variable(id->Identifier_);
        if (t.is_array()){
            error("whole-array assignment to '" + id->Identifier_ + "' is not allowed; assign element by element");
        }

        if (t.mutability == Mutability::CONST){
            error("cannot assign to const '" + id->Identifier_ + "'");
        }
        n->set_cached_type(t);
        return t;
    }
    if (auto* acc = dynamic_cast<ArrayAccessNode*>(n)){
        TypeInfo arr = lookup_variable(acc->Identifier_);
        if (!arr.is_array()){
            error("'" + acc->Identifier_ + "' is not an array");
        }

        if (arr.mutability == Mutability::CONST){
            error("cannot assign to element of const array '" + acc->Identifier_ + "'");
        }
        check_array_index(arr, acc->Identifier_, acc->Index_, true);
        TypeInfo elem = TypeInfo::make_scalar(arr.primitive_type, arr.secrecy);
        acc->set_cached_type(elem);   // element type of the store target (index node is cached via analyze_expression)
        return elem;
    }
    error("invalid assignment target");
}

void SemanticAnalyzer::visit(IfNode* node){
    TypeInfo cond = analyze_expression(node->condExp_);
    require_public_bool(cond, "if condition");
    if (node->IfBody_){
        visit(node->IfBody_);
    }

    if (node->ElseBody_){
        visit(node->ElseBody_);
    }
}

void SemanticAnalyzer::visit(WhileLoopNode* node){
    TypeInfo cond = analyze_expression(node->CondExpression_);
    require_public_bool(cond, "while condition");
    if (!node->Body_){
        error("while loop without a body");
    }
    visit(node->Body_);
}

void SemanticAnalyzer::visit(ForLoopNode* node){
    ScopeGuard scope(table_);

    if (!node->InitStatement_ || !(dynamic_cast<VariableNode*>(node->InitStatement_) || dynamic_cast<AssignmentNode*>(node->InitStatement_))){
        error("for loop needs a declaration or assignment as its initializer");
    }
    analyze_statement(node->InitStatement_);

    TypeInfo cond = analyze_expression(node->CondExpression_);
    require_public_bool(cond, "for-loop condition");

    if (!node->UpdateStatement_ || !dynamic_cast<AssignmentNode*>(node->UpdateStatement_)){
        error("for loop needs an assignment as its update step");
    }
    analyze_statement(node->UpdateStatement_);

    if (!node->Body_){
        error("for loop without a body");
    }
    visit(node->Body_);
}

void SemanticAnalyzer::visit(ReturnNode* node){
    if (!current_function_){
        error("'return' outside of a function");
    }

    const TypeInfo& ret = current_function_->return_type;
    if (!node->ReturnExp_){
        if (!ret.is_void){
            error("missing return value (function returns " + ret.to_string() + ")");
        }
        return;
    }

    if (ret.is_void){
        error("function has no return type but returns a value");
    }
    TypeInfo v = analyze_expression(node->ReturnExp_);
    check_assignable(ret, v, "return value");
}

void SemanticAnalyzer::visit(ZeroizeNode* node){
    const TypeInfo t = mutable_array_target(node->Target_, "zeroize");
    if (!t.is_secret()){
        error("zeroize: argument must be a secret array (sec T[N]), found " + t.to_string());
    }
}

// Expressions

// Evaluates an expression's type and caches it directly on the node
// so CodeGen knows the integer width and secrecy (sec/pub).
TypeInfo SemanticAnalyzer::analyze_expression(Node* n){
    if (!n){
        error("internal error: null expression");
    }

    TypeInfo t = analyze_expression_impl(n);
    n->set_cached_type(t);
    return t;
}

TypeInfo SemanticAnalyzer::analyze_expression_impl(Node* n){
    if (auto* p = dynamic_cast<IdentifierNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<IntegerNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<BooleanNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<ArrayInitNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<ArrayAccessNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<BinaryOperationNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<UnaryOperationNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<TernaryNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<TypeCastNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<FunctionCallNode*>(n)){
        return visit(p);
    }

    if (auto* p = dynamic_cast<AEGISNode*>(n)){
        return visit(p);
    }
    error("node is not a valid expression");
}

TypeInfo SemanticAnalyzer::lookup_variable(const std::string& name) const {
    if (const TypeInfo* t = table_.lookup_symbol(name)){
        return *t;
    }

    if (table_.lookup_function(name)){
        error("'" + name + "' is a function, not a variable");
    }
    error("use of undeclared identifier '" + name + "'");
}

TypeInfo SemanticAnalyzer::visit(IdentifierNode* node){
    return lookup_variable(node->Identifier_);
}

TypeInfo SemanticAnalyzer::visit(IntegerNode* node){
    u128 v = 0;
    if (!parse_integer_literal(node->RawValue_, v)){
        error("invalid or too large integer literal '" + node->RawValue_ + "'");
    }
    return TypeInfo::make_literal(v);
}

TypeInfo SemanticAnalyzer::visit(BooleanNode*){
    return TypeInfo::make_scalar(PrimitiveType::BOOL, Secrecy::PUB);
}

TypeInfo SemanticAnalyzer::visit(ArrayInitNode* node){
    if (node->InitValue_.empty()){
        error("empty array literal");
    }

    PrimitiveType prim = PrimitiveType::U8;
    bool prim_set = false;
    Secrecy sec = Secrecy::PUB;
    for (Node* e : node->InitValue_){
        TypeInfo et = analyze_expression(e);
        if (et.is_array() || et.is_void){
            error("array literal elements must be scalars");
        }

        sec = join(sec, et.secrecy);
        if (!et.is_int_literal && !prim_set){
            prim = et.primitive_type;
            prim_set = true;
        }
    }

    for (Node* e : node->InitValue_){
        TypeInfo et = analyze_expression(e);
        check_assignable(TypeInfo::make_scalar(prim, Secrecy::SEC), et, "array literal element");
    }
    return TypeInfo::make_array(prim, sec, node->InitValue_.size());
}

TypeInfo SemanticAnalyzer::check_array_index(const TypeInfo& array, const std::string& name, Node* index_node, bool is_write){
    TypeInfo idx = analyze_expression(index_node);
    require_integer(idx, "index of '" + name + "'");
    if (idx.is_int_literal && idx.literal_value >= array.array_size){
        error("index " + u128_to_string(idx.literal_value) + " is out of bounds for '" + name + "' (size " + std::to_string(array.array_size) + ")");
    }

    if (idx.is_secret()){
        if (is_write){
            error("array write '" + name + "[...]' uses a secret index; writes require a public index");
        }

        if (array.array_size > kMaxObliviousTable){
            error("secret index into '" + name + "' (" + std::to_string(array.array_size) + " elements): tables larger than 256 cannot be lowered to an oblivious scan");
        }
    }
    return idx;
}

TypeInfo SemanticAnalyzer::visit(ArrayAccessNode* node){
    TypeInfo arr = lookup_variable(node->Identifier_);
    if (!arr.is_array()){
        error("'" + node->Identifier_ + "' is not an array and cannot be indexed");
    }
    TypeInfo idx = check_array_index(arr, node->Identifier_, node->Index_, false);
    return TypeInfo::make_scalar(arr.primitive_type, join(arr.secrecy, idx.secrecy));
}

// Operators and taint tracking
TypeInfo SemanticAnalyzer::unify_scalars(const TypeInfo& l, const TypeInfo& r, const std::string& ctx) const {
    for (const TypeInfo* t : {&l, &r}){
        if (t->is_void){
            error(ctx + ": operand has no value (void)");
        }

        if (t->is_array()){
            error(ctx + ": array operand not allowed here");
        }
    }
    const Secrecy s = join(l.secrecy, r.secrecy);

    if (l.is_int_literal && r.is_int_literal){
        PrimitiveType a = literal_default_type(l.literal_value);
        PrimitiveType b = literal_default_type(r.literal_value);
        return TypeInfo::make_scalar(bit_width(a) >= bit_width(b) ? a : b, s);
    }

    if (l.is_int_literal || r.is_int_literal){
        const TypeInfo& lit = l.is_int_literal ? l : r;
        const TypeInfo& other = l.is_int_literal ? r : l;
        if (other.primitive_type == PrimitiveType::BOOL){
            error(ctx + ": integer literal cannot be used as bool");
        }

        if (!literal_fits(lit.literal_value, other.primitive_type)){
            error(ctx + ": literal " + u128_to_string(lit.literal_value) + " does not fit in " + primitive_name(other.primitive_type));
        }
        return TypeInfo::make_scalar(other.primitive_type, s);
    }

    if (l.primitive_type != r.primitive_type){
        error(ctx + ": type mismatch (" + primitive_name(l.primitive_type) + " vs " + primitive_name(r.primitive_type) + ")");
    }
    return TypeInfo::make_scalar(l.primitive_type, s);
}

void SemanticAnalyzer::require_integer(const TypeInfo& t, const std::string& ctx) const {
    if (t.is_void){
        error(ctx + ": expression has no value (void)");
    }

    if (t.is_array()){
        error(ctx + ": expected an integer but found an array");
    }

    if (!t.is_int_literal && t.primitive_type == PrimitiveType::BOOL){
        error(ctx + ": expected an integer but found bool");
    }
}

TypeInfo SemanticAnalyzer::visit(BinaryOperationNode* node){
    TypeInfo l = analyze_expression(node->LeftExp_);
    TypeInfo r = analyze_expression(node->RightExp_);
    const Operator op = node->BinOp_;
    const std::string ctx = "operator '" + op_symbol(op) + "'";
    const Secrecy sec = join(l.secrecy, r.secrecy);

    // Constant folding: `1 << 40`, `0xFF & 0x0F`, `2 * 8` stay integer literals so they can
    // initialize any integer width instead of being forced to u32.
    if (l.is_constant_value && r.is_constant_value){
        if ((op == Operator::DIV || op == Operator::MODULO) && r.literal_value == 0){
            error(ctx + ": division by zero in constant expression");
            return TypeInfo::make_literal(0);
        }
        u128 folded = 0;
        if (fold_literals(op, l.literal_value, r.literal_value, folded)){
            return TypeInfo::make_literal(folded);
        }
        if (op == Operator::MINUS){
            error(ctx + ": constant expression is negative (" + u128_to_string(l.literal_value)
                  + " - " + u128_to_string(r.literal_value) + " is below zero)");
            return TypeInfo::make_literal(0);
        }
        if (op == Operator::PLUS || op == Operator::MUL){
            error(ctx + ": constant expression does not fit in 128 bits");
            return TypeInfo::make_literal(0);
        }
        if (op == Operator::BIT_SHIFT_LEFT){
            error(ctx + (r.literal_value >= 128
                             ? ": shift amount must be less than 128 in a constant expression"
                             : ": constant shift does not fit in 128 bits"));
            return TypeInfo::make_literal(0);
        }
    }

    switch (op){
        case Operator::EQUALS_TO:
        case Operator::NOT_EQUALS_TO:
            if (l.is_array() || r.is_array()){
                if (!l.same_base_type(r)){
                    error(ctx + ": arrays must have the same element type and length");
                }
                return TypeInfo::make_scalar(PrimitiveType::BOOL, sec);
            }
            (void)unify_scalars(l, r, ctx);
            return TypeInfo::make_scalar(PrimitiveType::BOOL, sec);

        case Operator::GREATER_THAN:
        case Operator::GREATER_THAN_EQUALS_TO:
        case Operator::LESS_THAN:
        case Operator::LESS_THAN_EQUALS_TO:
            require_integer(l, ctx);
            require_integer(r, ctx);
            (void)unify_scalars(l, r, ctx);
            return TypeInfo::make_scalar(PrimitiveType::BOOL, sec);

        case Operator::LOGICAL_AND:
        case Operator::LOGICAL_OR:
            if (!l.is_bool() || !r.is_bool()){
                error(ctx + ": both operands must be bool");
            }
            // && and || only work with public booleans.
            // They are not allowed with secret booleans because evaluation takes different times.
            if (sec == Secrecy::SEC){
                error(ctx + ": logical operators require public bool operands "
                            "(secret-dependent evaluation is a timing side channel)");
            }
            return TypeInfo::make_scalar(PrimitiveType::BOOL, sec);

        case Operator::BIT_SHIFT_LEFT:
        case Operator::BIT_SHIFT_RIGHT: {
            require_integer(l, ctx);
            require_integer(r, ctx);
            if (r.is_secret()){
                error(ctx + ": shift amount must be public (variable-latency shift on a secret count)");
            }
            PrimitiveType prim = l.is_int_literal ? literal_default_type(l.literal_value) : l.primitive_type;
            return TypeInfo::make_scalar(prim, l.secrecy);
        }

        case Operator::DIV:
        case Operator::MODULO: {
            require_integer(l, ctx);
            require_integer(r, ctx);
            TypeInfo res = unify_scalars(l, r, ctx);
            if (res.is_secret()){
                error(ctx + ": division/remainder on secret data has variable latency; use ct_div / ct_rem");
            }
            return res;
        }

        default:
            require_integer(l, ctx);
            require_integer(r, ctx);
            return unify_scalars(l, r, ctx);
    }
}

TypeInfo SemanticAnalyzer::visit(UnaryOperationNode* node){
    TypeInfo t = analyze_expression(node->TargetExp_);
    if (node->UnOp_ == UnaryOperator::LOGICAL_NOT){
        if (!t.is_bool()){
            error("operator '!' requires a bool operand");
        }
        return TypeInfo::make_scalar(PrimitiveType::BOOL, t.secrecy);
    }
    require_integer(t, "operator '~'");
    PrimitiveType prim = t.is_int_literal ? literal_default_type(t.literal_value) : t.primitive_type;
    return TypeInfo::make_scalar(prim, t.secrecy);
}

TypeInfo SemanticAnalyzer::visit(TernaryNode* node){
    TypeInfo c = analyze_expression(node->CondExpression_);
    if (!c.is_bool()){
        error("ternary condition must be a bool");
    }

    TypeInfo t = analyze_expression(node->TruePath_);
    TypeInfo f = analyze_expression(node->FalsePath_);
    const Secrecy s = join(join(c.secrecy, t.secrecy), f.secrecy);
    if (t.is_int_literal && f.is_int_literal){
        TypeInfo lit = TypeInfo::make_literal(std::max(t.literal_value, f.literal_value));
        lit.secrecy = s;
        lit.is_constant_value = false;   // literal_value is only an upper bound here
        return lit;
    }
    TypeInfo r = unify_scalars(t, f, "ternary branches");
    r.secrecy = s;
    return r;
}

TypeInfo SemanticAnalyzer::visit(TypeCastNode* node){
    TypeInfo e = analyze_expression(node->Expression_);
    if (e.is_void || e.is_array()){
        error("'as' can only convert scalar values");
    }
    const PrimitiveType target = node->Type_;

    if (e.is_int_literal){
        if (target == PrimitiveType::BOOL){
            error("cannot cast an integer to bool; compare with '==' instead");
        }
        return TypeInfo::make_scalar(target, e.secrecy);
    }

    if (target == PrimitiveType::BOOL && e.primitive_type != PrimitiveType::BOOL){
        error("cannot cast " + e.to_string() + " to bool; compare with '==' instead");
    }
    return TypeInfo::make_scalar(target, e.secrecy);
}

// Assignability and argument checks
void SemanticAnalyzer::check_assignable(const TypeInfo& target, const TypeInfo& value, const std::string& ctx) const {
    if (value.is_void){
        error(ctx + ": expression has no value (void)");
    }

    if (target.is_array() != value.is_array()){
        error(ctx + ": expected " + target.to_string() + " but found " + value.to_string());
    }

    if (target.is_array()){
        if (!target.same_base_type(value)){
            error(ctx + ": expected " + target.to_string() + " but found " + value.to_string());
        }
    }
    else if (value.is_int_literal){
        if (!literal_fits(value.literal_value, target.primitive_type)){
            error(ctx + ": literal " + u128_to_string(value.literal_value) + " does not fit in " + (target.primitive_type == PrimitiveType::BOOL ? std::string("bool") : target.to_string()));
        }
    }
    else if (target.primitive_type != value.primitive_type){
        error(ctx + ": type mismatch, expected " + primitive_name(target.primitive_type) + " but found " + primitive_name(value.primitive_type));
    }

    if (value.is_secret() && !target.is_secret()){
        error(ctx + ": secret value would flow into a public location (use declassify to reveal it explicitly)");
    }
}

void SemanticAnalyzer::check_argument(const TypeInfo& param, const TypeInfo& arg, const std::string& ctx) const {
    if (arg.is_void){
        error(ctx + ": expression has no value (void)");
    }

    if (param.is_array()){
        if (!param.same_base_type(arg)){
            error(ctx + ": expected " + param.to_string() + " but found " + arg.to_string());
        }

        if (arg.secrecy != param.secrecy){
            error(ctx + ": array secrecy labels are invariant (expected " + param.to_string() + ", found " + arg.to_string() + ")");
        }

        if (arg.mutability == Mutability::CONST && param.mutability != Mutability::CONST){
            error(ctx + ": a const array cannot be passed to a parameter that may be modified");
        }
        return;
    }
    check_assignable(param, arg, ctx);
}

// Security conditions
void SemanticAnalyzer::require_public_bool(const TypeInfo& t, const std::string& what) const {
    if (!t.is_bool()){
        error(what + " must be of type bool, found " + t.to_string());
    }

    if (t.is_secret()){
        error(what + " depends on secret data; secret-dependent control flow is forbidden (timing side channel)");
    }
}

void SemanticAnalyzer::require_arg_count(const std::string& name, std::size_t actual, std::size_t expected) const {
    if (actual != expected){
        error("'" + name + "' expects " + std::to_string(expected) + " argument(s) but " + std::to_string(actual) + " were given");
    }
}

// Calls, intrinsics, and return-path analysis
TypeInfo SemanticAnalyzer::visit(FunctionCallNode* node){
    const std::string& name = node->FnName_;
    if (is_builtin_name(name)){
        return analyze_builtin_call(node);
    }

    const FunctionInfo* fn = table_.lookup_function(name);
    if (!fn){
        error("call to undefined function '" + name + "'");
    }
    require_arg_count(name, node->Arguments_.size(), fn->parameters.size());

    for (std::size_t i = 0; i < fn->parameters.size(); ++i){
        TypeInfo a = analyze_expression(node->Arguments_[i]);
        check_argument(fn->parameters[i], a, "argument " + std::to_string(i + 1) + " of '" + name + "'");
    }
    return fn->return_type;
}

TypeInfo SemanticAnalyzer::mutable_array_target(Node* node, const std::string& ctx) const {
    auto* id = dynamic_cast<IdentifierNode*>(node);
    if (!id){
        error(ctx + ": argument must be an array variable");
    }

    TypeInfo t = lookup_variable(id->Identifier_);
    if (!t.is_array()){
        error(ctx + ": '" + id->Identifier_ + "' is not an array");
    }

    if (t.mutability == Mutability::CONST){
        error(ctx + ": '" + id->Identifier_ + "' is const");
    }
    id->set_cached_type(t);
    return t;
}

TypeInfo SemanticAnalyzer::analyze_builtin_call(FunctionCallNode* node){
    const std::string& name = node->FnName_;
    auto& args = node->Arguments_;

    if (name == "read"){
        require_arg_count(name, args.size(), 1);
        (void)analyze_lvalue(args[0]);
        return TypeInfo::make_void();
    }

    if (name == "read_hex"){
        require_arg_count(name, args.size(), 1);
        if (auto* id = dynamic_cast<IdentifierNode*>(args[0])){
            TypeInfo t = lookup_variable(id->Identifier_);
            if (t.mutability == Mutability::CONST){
                error("read_hex: cannot assign to const '" + id->Identifier_ + "'");
            }
            id->set_cached_type(t);
            return TypeInfo::make_void();
        }
        if (auto* acc = dynamic_cast<ArrayAccessNode*>(args[0])){
            (void)analyze_lvalue(acc);
            return TypeInfo::make_void();
        }
        error("read_hex: argument must be a mutable variable or array element");
        return TypeInfo::make_void();
    }

    if (args.empty()){
        error("'" + name + "' needs at least one argument");
    }

    for (Node* a : args){
        TypeInfo t = analyze_expression(a);
        if (t.is_void){
            error("'" + name + "': argument has no value (void)");
        }

        if (t.is_secret()){
            error("'" + name + "' may only print public data; declassify the value first");
        }
    }
    return TypeInfo::make_void();
}

TypeInfo SemanticAnalyzer::visit(AEGISNode* node){
    const std::string name = aegis_name(node->Op_);
    auto& args = node->Arguments_;

    switch (node->Op_){
        case AEGISOperator::DECLASSIFY: {
            require_arg_count(name, args.size(), 1);
            TypeInfo t = analyze_expression(args[0]);
            if (t.is_void){
                error("declassify: argument has no value (void)");
            }
            t.secrecy = Secrecy::PUB;
            // Keep the operand's mutability: a declassified array still aliases the original
            // buffer (arrays are passed by reference), so declassify(CONST_TABLE) stays const.
            return t;
        }
        case AEGISOperator::LEN: {
            require_arg_count(name, args.size(), 1);
            TypeInfo t = analyze_expression(args[0]);
            if (!t.is_array()){
                error("len: argument must be an array");
            }
            // Spec 4.1: len() is the compile-time constant N, so it is an exact integer literal
            // (usable in constant folding, bounds checks and any integer width that can hold N).
            return TypeInfo::make_literal(t.array_size);
        }
        case AEGISOperator::ROTL:
        case AEGISOperator::ROTR: {
            require_arg_count(name, args.size(), 2);
            TypeInfo v = analyze_expression(args[0]);
            TypeInfo n = analyze_expression(args[1]);
            require_integer(v, name + ": first argument");
            require_integer(n, name + ": rotation count");
            if (n.is_secret()){
                error(name + ": rotation count must be public");
            }
            PrimitiveType prim = v.is_int_literal ? literal_default_type(v.literal_value) : v.primitive_type;
            return TypeInfo::make_scalar(prim, v.secrecy);
        }
        case AEGISOperator::CT_MUL:
        case AEGISOperator::CT_DIV:
        case AEGISOperator::CT_REM: {
            require_arg_count(name, args.size(), 2);
            TypeInfo a = analyze_expression(args[0]);
            TypeInfo b = analyze_expression(args[1]);
            require_integer(a, name + ": first argument");
            require_integer(b, name + ": second argument");
            return unify_scalars(a, b, name);
        }
    }
    error("unknown AEGIS intrinsic");
}

bool SemanticAnalyzer::always_returns(const Node* n) const {
    if (!n){
        return false;
    }

    if (dynamic_cast<const ReturnNode*>(n)){
        return true;
    }

    if (auto* block = dynamic_cast<const BlockNode*>(n)){
        for (const Node* s : block->BlockStatements_){
            if (always_returns(s)){
                return true;
            }
        }
        return false;
    }
    
    if (auto* ifn = dynamic_cast<const IfNode*>(n)){
        return always_returns(ifn->IfBody_) && always_returns(ifn->ElseBody_);
    }
    return false;
}

}