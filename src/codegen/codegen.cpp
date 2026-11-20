// AEGIS textual LLVM IR emission.
#include "codegen/codegen.hpp"

#include <cstdint>
#include <sstream>
#include <stdexcept>

namespace codegen {

using ast::Mutability;
using ast::Operator;
using ast::PrimitiveType;
using ast::Secrecy;
using ast::SymbolType;
using ast::TypeInfo;
using ast::UnaryOperator;
using ast::AEGISOperator;
using ast::u128;

namespace {

// Inline asm barrier to keep masks opaque to LLVM optimizations.
const char* kMaskBarrierTemplate = "";
const char* kMaskBarrierConstraints = "=r,0";

// Emitted before every `ret`; expanded into the function's full scrub sequence once the whole
// body is generated (see emit_function).
const char* kScrubPlaceholder = "; aegis.epilogue.scrub";

inline std::string ir_type(PrimitiveType t){
    return CodeGenerator::ir_type(t);
}

// Default integer literal type promotion: U32 -> U64 -> U128.
PrimitiveType literal_default_type(u128 v){
    if (ast::literal_fits(v, PrimitiveType::U32)){
        return PrimitiveType::U32;
    }
    if (ast::literal_fits(v, PrimitiveType::U64)){
        return PrimitiveType::U64;
    }
    return PrimitiveType::U128;
}

Value make_literal_value(u128 val){
    Value v;
    v.type = TypeInfo::make_literal(val);
    v.type.primitive_type = literal_default_type(val);
    v.operand = ast::u128_to_string(val);
    return v;
}

u128 parse_raw_integer(const std::string& raw){
    std::string s;
    for (char c : raw){
        if (c != '_'){
            s += c;
        }
    }
    if (s.empty()){
        throw std::runtime_error("internal: empty integer literal");
    }

    unsigned base = 10;
    std::size_t pos = 0;
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')){
        base = 16;
        pos = 2;
    }
    else if (s.size() > 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')){
        base = 2;
        pos = 2;
    }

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
            throw std::runtime_error("internal: bad character in integer literal");
        }
        value = value * base + digit;
    }
    return value;
}

// `fn main()` (no parameters, no return value) is the program's C entry point. C requires
// `int main`, so it is emitted as `i32 @main()` returning 0 to give a defined exit status.
bool is_c_entry_main(const FunctionSig& sig){
    return sig.name == "main" && sig.ret.is_void && sig.params.empty();
}

// Inline asm barrier for helper functions, splitting i128 into two i64 barriers
// so 64-bit backends do not reject "=r,0" on a 128-bit scalar.
std::string emit_helper_barrier(std::ostringstream& out, unsigned bits,
                                const std::string& val, const std::string& prefix){
    if (bits == 128){
        out << "  %" << prefix << "_lo = trunc i128 " << val << " to i64\n";
        out << "  %" << prefix << "_lo_b = call i64 asm sideeffect \""
            << kMaskBarrierTemplate << "\", \"" << kMaskBarrierConstraints
            << "\"(i64 %" << prefix << "_lo) nounwind\n";
        out << "  %" << prefix << "_hi_sh = lshr i128 " << val << ", 64\n";
        out << "  %" << prefix << "_hi = trunc i128 %" << prefix << "_hi_sh to i64\n";
        out << "  %" << prefix << "_hi_b = call i64 asm sideeffect \""
            << kMaskBarrierTemplate << "\", \"" << kMaskBarrierConstraints
            << "\"(i64 %" << prefix << "_hi) nounwind\n";
        out << "  %" << prefix << "_lo_z = zext i64 %" << prefix << "_lo_b to i128\n";
        out << "  %" << prefix << "_hi_z = zext i64 %" << prefix << "_hi_b to i128\n";
        out << "  %" << prefix << "_hi_l = shl i128 %" << prefix << "_hi_z, 64\n";
        out << "  %" << prefix << "_bar = or i128 %" << prefix << "_hi_l, %" << prefix << "_lo_z\n";
        return "%" + prefix + "_bar";
    }
    const std::string it = CodeGenerator::ir_type_from_bits(bits);
    out << "  %" << prefix << "_bar = call " << it << " asm sideeffect \""
        << kMaskBarrierTemplate << "\", \"" << kMaskBarrierConstraints
        << "\"(" << it << " " << val << ") nounwind\n";
    return "%" + prefix + "_bar";
}

}   // anonymous namespace

// Helpers

std::string CodeGenerator::new_tmp(){
    ++tmp_;
    return "%t" + std::to_string(tmp_);
}

std::string CodeGenerator::new_label(){
    ++label_;
    return "L" + std::to_string(label_);
}

std::string CodeGenerator::fn_symbol(const std::string& name) const {
    return "@" + name;
}

std::string CodeGenerator::ir_type(PrimitiveType t){
    switch (t){
        case PrimitiveType::BOOL: return "i1";
        case PrimitiveType::U8:   return "i8";
        case PrimitiveType::U16:  return "i16";
        case PrimitiveType::U32:  return "i32";
        case PrimitiveType::U64:  return "i64";
        case PrimitiveType::U128: return "i128";
    }
    throw std::runtime_error("internal: unknown primitive type");
}

void CodeGenerator::emit(const std::string& line){
    body_ << "  " << line << "\n";
}

void CodeGenerator::emit_prologue(const std::string& line){
    pro_ << "  " << line << "\n";
}

void CodeGenerator::start_block(const std::string& label){
    body_ << label << ":\n";
    terminated_ = false;
}

Binding& CodeGenerator::lookup(const std::string& name){
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope){
        auto it = scope->find(name);
        if (it != scope->end()){
            return it->second;
        }
    }
    throw std::runtime_error("internal codegen: unbound identifier '" + name + "'");
}

void CodeGenerator::declare(const std::string& name, const Binding& b){
    scopes_.back()[name] = b;
}

Value CodeGenerator::promote_literal(const Value& v, PrimitiveType target){
    if (v.type.is_int_literal || v.pointer || v.type.is_array() || v.type.primitive_type == target){
        Value out = v;
        out.type.primitive_type = target;
        return out;
    }
    const unsigned sw = static_cast<unsigned>(ast::bit_width(v.type.primitive_type));
    const unsigned tw = static_cast<unsigned>(ast::bit_width(target));
    Value out = v;
    out.type.primitive_type = target;
    if (sw < tw){
        out.operand = new_tmp();
        emit(out.operand + " = zext " + ir_type(v.type.primitive_type) + " " + v.operand
             + " to " + ir_type(target));
    }
    else if (sw > tw){
        out.operand = new_tmp();
        emit(out.operand + " = trunc " + ir_type(v.type.primitive_type) + " " + v.operand
             + " to " + ir_type(target));
    }
    return out;
}

// Module assembly

bool CodeGenerator::generate(ast::ProgramNode* program, std::ostream& out){
    if (!program){
        return false;
    }

    module_.str("");
    module_.clear();
    helpers_.str("");
    helpers_.clear();
    fns_.clear();
    declared_intrinsics_.clear();
    emitted_helpers_.clear();
    scopes_.clear();
    tmp_ = 0;
    label_ = 0;

    module_ << "; Module generated by the AEGIS compiler (CTDSL -> LLVM IR)\n\n";

    // Register function signatures first so forward calls resolve.
    try {
        collect_signatures(program);
    }
    catch (const std::runtime_error&){
        return false;
    }

    scopes_.emplace_back();

    bool ok = true;
    for (ast::Node* decl : program->declarations_){
        try {
            if (auto* fn = dynamic_cast<ast::FunctionNode*>(decl)){
                emit_function(fn);
            }
            else if (auto* var = dynamic_cast<ast::VariableNode*>(decl)){
                emit_global_const(var);
            }
        }
        catch (const std::runtime_error& e){
            out << "; codegen error: " << e.what() << "\n";
            ok = false;
            break;
        }
    }

    // Append declarations and helpers
    out << module_.str() << helpers_.str();
    if (simd_){
        out << "\nattributes #0 = { \"target-features\"=\"+ssse3\" }\n";
    }
    return ok;
}

void CodeGenerator::collect_signatures(ast::ProgramNode* program){
    for (ast::Node* decl : program->declarations_){
        auto* fn = dynamic_cast<ast::FunctionNode*>(decl);
        if (!fn){
            continue;
        }
        FunctionSig sig;
        sig.name = fn->fn_identifier_;
        for (ast::ArgumentNode* a : fn->fn_arguments_){
            TypeInfo t = TypeInfo::make_scalar(a->primitive_type_, a->secrecy_);
            if (a->symbol_type_ == SymbolType::ARRAY){
                t = TypeInfo::make_array(a->primitive_type_, a->secrecy_, a->array_size_);
            }
            sig.params.push_back(t);
        }
        if (fn->return_signature_){
            const auto* r = fn->return_signature_;
            sig.ret = r->symbol_type_ == SymbolType::ARRAY
                ? TypeInfo::make_array(r->primitive_type_, r->secrecy_, r->array_size_)
                : TypeInfo::make_scalar(r->primitive_type_, r->secrecy_);
        }
        else{
            sig.ret = TypeInfo::make_void();
        }
        fns_[sig.name] = sig;
    }
}

void CodeGenerator::emit_global_const(ast::VariableNode* node){
    ast::SymbolNode* sym = node->variable_;
    if (!sym){
        throw std::runtime_error("internal: global declaration without a symbol");
    }

    TypeInfo t = TypeInfo::make_scalar(sym->primitive_type_, sym->secrecy_, sym->mutability_);
    bool is_array = (sym->symbol_type_ == SymbolType::ARRAY);
    if (is_array){
        t = TypeInfo::make_array(sym->primitive_type_, sym->secrecy_, sym->array_size_, sym->mutability_);
    }

    // '.' cannot appear in AEGIS identifiers, so this can never collide with a user function name
    const std::string gname = "@aegis.const." + sym->identifier_;

    auto* list = dynamic_cast<ast::ArrayInitNode*>(node->init_exp_);
    if (is_array){
        const std::string et = ir_type(t.primitive_type);
        std::vector<std::string> elems;
        if (list){
            for (ast::Node* e : list->InitValue_){
                Value v = gen_expr(e);
                elems.push_back(v.operand);
            }
            if (elems.size() != t.array_size){
                throw std::runtime_error("internal: global array initializer size mismatch");
            }
        }
        else{
            throw std::runtime_error("global const array '" + sym->identifier_ + "' must be initialized");
        }
        module_ << gname << " = constant [" << t.array_size << " x " << et << "] [ ";
        for (std::size_t k = 0; k < elems.size(); ++k){
            if (k){
                module_ << ", ";
            }
            module_ << et << " " << elems[k];
        }
        module_ << " ]\n";
    }
    else{
        if (!node->init_exp_){
            throw std::runtime_error("global const scalar '" + sym->identifier_ + "' must be initialized");
        }
        Value v = gen_expr(node->init_exp_);
        module_ << gname << " = constant " << ir_type(t.primitive_type) << " " << v.operand << "\n";
    }

    Binding b;
    b.ptr = gname;
    b.storage = is_array ? Storage::GlobalArray : Storage::ScalarSlot;
    b.type = t;
    scopes_.front()[sym->identifier_] = b;
}

// Functions

void CodeGenerator::emit_function(ast::FunctionNode* node){
    auto it = fns_.find(node->fn_identifier_);
    if (it == fns_.end()){
        throw std::runtime_error("internal: unknown function signature '" + node->fn_identifier_ + "'");
    }
    sig_ = it->second;

    pro_.str("");
    pro_.clear();
    body_.str("");
    body_.clear();
    scopes_.resize(1);
    scopes_.emplace_back();
    tmp_ = 0;
    label_ = 0;
    terminated_ = false;
    zeroize_list_.clear();

    std::ostringstream fn_ss;
    fn_ss << "; ------------------------------------------------------------------\n";
    fn_ss << "; function " << sig_.name << "\n";

    // Return type and sret handling
    std::string e;
    const bool ret_array = sig_.ret.is_array();
    if (ret_array){
        e += std::string("ptr sret([") + std::to_string(sig_.ret.array_size) + " x "
           + ir_type(sig_.ret.primitive_type) + "]) %ret";
    }
    // IR names derived from user identifiers carry a '.'-separated prefix ('.' cannot appear in
    // AEGIS identifiers), so they never collide with temporaries (%tN), labels (LN) or each other.
    for (std::size_t i = 0; i < node->fn_arguments_.size(); ++i){
        ast::ArgumentNode* a = node->fn_arguments_[i];
        const TypeInfo& t = sig_.params[i];
        if (!e.empty()){
            e += ", ";
        }
        if (t.is_array()){
            e += "ptr %p." + a->identifier_;
        }
        else{
            e += ir_type(t.primitive_type) + " %p." + a->identifier_;
        }
    }

    fn_ss << "define ";
    if (is_c_entry_main(sig_)){
        fn_ss << "i32";
    }
    else if (ret_array || sig_.ret.is_void){
        fn_ss << "void";
    }
    else{
        fn_ss << ir_type(sig_.ret.primitive_type);
    }
    fn_ss << " " << fn_symbol(sig_.name) << "(" << e << ")" << (simd_ ? " #0" : "") << " {\n";

    // Parameter bindings
    for (std::size_t i = 0; i < node->fn_arguments_.size(); ++i){
        ast::ArgumentNode* a = node->fn_arguments_[i];
        const TypeInfo& t = sig_.params[i];
        if (t.is_array()){
            // Array parameters are passed by reference
            declare(a->identifier_, Binding{"%p." + a->identifier_, Storage::ElementPtr, t});
        }
        else{
            // Spill scalar parameter to a local alloca
            const std::string slot = "%p." + a->identifier_ + ".addr";
            emit_prologue(slot + " = alloca " + ir_type(t.primitive_type));
            emit("store " + ir_type(t.primitive_type) + " %p." + a->identifier_ + ", ptr " + slot);
            if (t.is_secret()){
                zeroize_list_.push_back(ZeroBuf{slot, false, t});
            }
            declare(a->identifier_, Binding{slot, Storage::ScalarSlot, t});
        }
    }

    // Function body
    scopes_.emplace_back();
    gen_block(node->fn_block_);
    scopes_.pop_back();

    // Implicit void return
    if (!terminated_){
        emit(kScrubPlaceholder);
        emit_ret_void();
    }

    // Each return was emitted with a scrub placeholder. Only now does zeroize_list_ hold every
    // secret buffer of the function, so expand each placeholder into the full scrub sequence.
    // (Scrubbing just the buffers declared before the `return` in source order misses buffers
    // declared later in an enclosing loop, which still hold secrets from earlier iterations.)
    const std::string body = body_.str();
    const std::string marker = std::string("  ") + kScrubPlaceholder + "\n";
    std::string filled;
    std::size_t pos = 0;
    for (std::size_t hit; (hit = body.find(marker, pos)) != std::string::npos; pos = hit + marker.size()){
        filled.append(body, pos, hit - pos);
        body_.str("");
        body_.clear();
        epilogue_zeroize_stores();   // regenerated per return, so any temporaries stay unique
        filled += body_.str();
    }
    filled.append(body, pos, std::string::npos);

    fn_ss << pro_.str() << "\n" << filled << "}\n\n";
    module_ << fn_ss.str();
    scopes_.resize(1);
}

// Statements

void CodeGenerator::gen_block(ast::BlockNode* node){
    scopes_.emplace_back();
    for (ast::Node* s : node->BlockStatements_){
        if (terminated_){
            // Skip unreachable statements after a return
            break;
        }
        gen_stmt(s);
    }
    scopes_.pop_back();
}

void CodeGenerator::gen_stmt(ast::Node* n){
    if (!n){
        return;
    }
    if (auto* p = dynamic_cast<ast::VariableNode*>(n)){
        gen_decl(p);
        return;
    }
    if (auto* p = dynamic_cast<ast::AssignmentNode*>(n)){
        gen_assign(p);
        return;
    }
    if (auto* p = dynamic_cast<ast::IfNode*>(n)){
        gen_if(p);
        return;
    }
    if (auto* p = dynamic_cast<ast::ForLoopNode*>(n)){
        gen_for(p);
        return;
    }
    if (auto* p = dynamic_cast<ast::WhileLoopNode*>(n)){
        gen_while(p);
        return;
    }
    if (auto* p = dynamic_cast<ast::ReturnNode*>(n)){
        gen_return(p);
        return;
    }
    if (auto* p = dynamic_cast<ast::ZeroizeNode*>(n)){
        gen_zeroize_intrinsic(p);
        return;
    }
    if (auto* p = dynamic_cast<ast::FunctionCallNode*>(n)){
        (void)gen_call(p, nullptr);
        return;
    }
    throw std::runtime_error("internal: lowerable statement kind expected");
}

// Declarations

void CodeGenerator::gen_decl(ast::VariableNode* node){
    ast::SymbolNode* sym = node->variable_;
    const std::string& name = sym->identifier_;

    TypeInfo t = TypeInfo::make_scalar(sym->primitive_type_, sym->secrecy_, sym->mutability_);
    bool is_array = (sym->symbol_type_ == SymbolType::ARRAY);
    if (is_array){
        t = TypeInfo::make_array(sym->primitive_type_, sym->secrecy_, sym->array_size_, sym->mutability_);
    }

    const std::string slot = "%v." + name + "." + std::to_string(++tmp_);

    if (is_array){
        emit_prologue(slot + " = alloca [" + std::to_string(t.array_size) + " x "
                      + ir_type(t.primitive_type) + "]");
        declare(name, Binding{slot, Storage::LocalAlloca, t});
        if (t.is_secret()){
            zeroize_list_.push_back(ZeroBuf{slot, true, t});
        }
        if (auto* list = dynamic_cast<ast::ArrayInitNode*>(node->init_exp_)){
            const std::string et = ir_type(t.primitive_type);
            std::size_t k = 0;
            for (ast::Node* elem : list->InitValue_){
                Value v = promote_literal(gen_expr(elem), t.primitive_type);
                const std::string g = new_tmp();
                emit(g + " = getelementptr [" + std::to_string(t.array_size) + " x " + et
                     + "], ptr " + slot + ", i64 0, i64 " + std::to_string(k));
                emit("store " + et + " " + v.operand + ", ptr " + g);
                ++k;
            }
        }
        else if (auto* call = dynamic_cast<ast::FunctionCallNode*>(node->init_exp_)){
            (void)gen_call(call, &slot);
        }
        else {
            const std::size_t bytes = t.array_size * ast::byte_width(t.primitive_type);
            ensure_declared_intrinsic("declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)");
            emit("call void @llvm.memset.p0.i64(ptr " + slot + ", i8 0, i64 "
                 + std::to_string(bytes) + ", i1 false)");
        }
    }
    else{
        emit_prologue(slot + " = alloca " + ir_type(t.primitive_type));
        declare(name, Binding{slot, Storage::ScalarSlot, t});
        if (t.is_secret()){
            zeroize_list_.push_back(ZeroBuf{slot, false, t});
        }
        if (node->init_exp_){
            Value v = promote_literal(gen_expr(node->init_exp_), t.primitive_type);
            emit("store " + ir_type(t.primitive_type) + " " + v.operand + ", ptr " + slot);
        }
        else{
            emit("store " + ir_type(t.primitive_type) + " 0, ptr " + slot);
        }
    }
}

void CodeGenerator::gen_assign(ast::AssignmentNode* node){
    Value rhs = gen_expr(node->expression_);

    if (auto* id = dynamic_cast<ast::IdentifierNode*>(node->target_)){
        Binding& b = lookup(id->Identifier_);
        rhs = promote_literal(rhs, b.type.primitive_type);
        emit("store " + ir_type(b.type.primitive_type) + " " + rhs.operand + ", ptr " + b.ptr);
        return;
    }

    if (auto* acc = dynamic_cast<ast::ArrayAccessNode*>(node->target_)){
        Binding& b = lookup(acc->Identifier_);
        rhs = promote_literal(rhs, b.type.primitive_type);
        Value idx = gen_expr(acc->Index_);
        if (idx.type.is_secret()){
            throw std::runtime_error("internal: secret index on array write (analyzer bypass)");
        }
        std::string idx_op = idx.operand;
        if (!idx.type.is_int_literal){
            const unsigned w = static_cast<unsigned>(ast::bit_width(idx.type.primitive_type));
            if (w < 64){
                const std::string z = new_tmp();
                emit(z + " = zext " + ir_type(idx.type.primitive_type) + " " + idx.operand + " to i64");
                idx_op = z;
            } else if (w > 64){
                const std::string t = new_tmp();
                emit(t + " = trunc " + ir_type(idx.type.primitive_type) + " " + idx.operand + " to i64");
                idx_op = t;
            }
        }
        const std::string g = new_tmp();
        if (b.storage == Storage::LocalAlloca || b.storage == Storage::GlobalArray){
            emit(g + " = getelementptr [" + std::to_string(b.type.array_size) + " x "
                 + ir_type(b.type.primitive_type) + "], ptr " + b.ptr
                 + ", i64 0, i64 " + idx_op);
        }
        else{
            emit(g + " = getelementptr " + ir_type(b.type.primitive_type) + ", ptr "
                 + b.ptr + ", i64 " + idx_op);
        }
        emit("store " + ir_type(b.type.primitive_type) + " " + rhs.operand + ", ptr " + g);
        return;
    }
    throw std::runtime_error("internal: unsupported assignment target");
}

// Control flow

void CodeGenerator::gen_if(ast::IfNode* node){
    Value c = gen_expr(node->condExp_);
    if (c.type.is_secret() || !c.type.is_bool()){
        throw std::runtime_error("internal: if condition must be pub bool");
    }

    const bool then_exists = (node->IfBody_ && !node->IfBody_->BlockStatements_.empty());
    const bool else_exists = (node->ElseBody_ && !node->ElseBody_->BlockStatements_.empty());

    if (!then_exists && !else_exists){
        return;
    }

    const std::string then_l = new_label();
    const std::string else_l = new_label();
    const std::string end_l  = new_label();

    if (then_exists && else_exists){
        emit("br i1 " + c.operand + ", label %" + then_l + ", label %" + else_l);
    }
    else if (then_exists){
        emit("br i1 " + c.operand + ", label %" + then_l + ", label %" + end_l);
    }
    else{
        emit("br i1 " + c.operand + ", label %" + end_l + ", label %" + else_l);
    }

    bool then_returns = false;
    if (then_exists){
        start_block(then_l);
        scopes_.emplace_back();
        for (ast::Node* s : node->IfBody_->BlockStatements_){
            if (terminated_){
                break;
            }
            gen_stmt(s);
        }
        then_returns = terminated_;
        scopes_.pop_back();
        if (!then_returns){
            emit("br label %" + end_l);
        }
    }

    bool else_returns = false;
    if (else_exists){
        start_block(else_l);
        scopes_.emplace_back();
        for (ast::Node* s : node->ElseBody_->BlockStatements_){
            if (terminated_){
                break;
            }
            gen_stmt(s);
        }
        else_returns = terminated_;
        scopes_.pop_back();
        if (!else_returns){
            emit("br label %" + end_l);
        }
    }

    // Join block only if at least one arm flows to it.
    if (!(then_returns && else_returns)){
        start_block(end_l);
        terminated_ = false;
    } else {
        terminated_ = true;
    }
}

void CodeGenerator::gen_for(ast::ForLoopNode* node){
    if (try_gen_batched_lookup_loop(node)){
        return;
    }
    scopes_.emplace_back();

    gen_stmt(node->InitStatement_);

    const std::string head_l = new_label();
    const std::string body_l = new_label();
    const std::string upd_l  = new_label();
    const std::string exit_l = new_label();

    if (!terminated_){
        emit("br label %" + head_l);
    }
    start_block(head_l);

    Value cond = gen_expr(node->CondExpression_);
    if (cond.type.is_secret() || !cond.type.is_bool()){
        throw std::runtime_error("internal: for-loop condition must be pub bool");
    }
    emit("br i1 " + cond.operand + ", label %" + body_l + ", label %" + exit_l);

    start_block(body_l);
    scopes_.emplace_back();
    for (ast::Node* s : node->Body_->BlockStatements_){
        if (terminated_){
            break;
        }
        gen_stmt(s);
    }
    scopes_.pop_back();
    if (!terminated_){
        emit("br label %" + upd_l);
    }

    start_block(upd_l);
    gen_stmt(node->UpdateStatement_);
    emit("br label %" + head_l);

    start_block(exit_l);
    scopes_.pop_back();
}

void CodeGenerator::gen_while(ast::WhileLoopNode* node){
    scopes_.emplace_back();

    const std::string head_l = new_label();
    const std::string body_l = new_label();
    const std::string exit_l = new_label();

    if (!terminated_){
        emit("br label %" + head_l);
    }
    start_block(head_l);

    Value cond = gen_expr(node->CondExpression_);
    if (cond.type.is_secret() || !cond.type.is_bool()){
        throw std::runtime_error("internal: while condition must be pub bool");
    }
    emit("br i1 " + cond.operand + ", label %" + body_l + ", label %" + exit_l);

    start_block(body_l);
    for (ast::Node* s : node->Body_->BlockStatements_){
        if (terminated_){
            break;
        }
        gen_stmt(s);
    }
    if (!terminated_){
        emit("br label %" + head_l);
    }

    start_block(exit_l);
    scopes_.pop_back();
}

// Returns and zeroization

void CodeGenerator::gen_return(ast::ReturnNode* node){
    // Zeroize local secret buffers before return
    if (sig_.ret.is_void){
        if (node->ReturnExp_){
            throw std::runtime_error("internal: void function returning a value");
        }
        emit(kScrubPlaceholder);
        emit_ret_void();
        return;
    }

    if (!node->ReturnExp_){
        throw std::runtime_error("internal: missing return expression");
    }

    if (sig_.ret.is_array()){
        // Copy array return into caller's sret buffer
        if (auto* call = dynamic_cast<ast::FunctionCallNode*>(node->ReturnExp_)){
            const std::string ret_dest = "%ret";
            (void)gen_call(call, &ret_dest);
            emit(kScrubPlaceholder);
            emit("ret void");
            terminated_ = true;
            return;
        }

        Value v = gen_expr(node->ReturnExp_);
        if (!v.pointer){
            throw std::runtime_error("internal: array return value must be a pointer");
        }
        const std::size_t bytes = sig_.ret.array_size * ast::byte_width(sig_.ret.primitive_type);
        ensure_declared_intrinsic("declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)");
        emit("call void @llvm.memcpy.p0.p0.i64(ptr %ret, ptr " + v.operand + ", i64 "
             + std::to_string(bytes) + ", i1 false)");
        emit(kScrubPlaceholder);
        emit("ret void");
        terminated_ = true;
        return;
    }

    // Scalar return
    Value v = promote_literal(gen_expr(node->ReturnExp_), sig_.ret.primitive_type);
    emit(kScrubPlaceholder);
    emit("ret " + ir_type(sig_.ret.primitive_type) + " " + v.operand);
    terminated_ = true;
}

void CodeGenerator::emit_ret_void(){
    emit(is_c_entry_main(sig_) ? "ret i32 0" : "ret void");
    terminated_ = true;
}

// Arrays up to this many elements are scrubbed with one volatile store per element; larger
// arrays use a single volatile llvm.memset, so the IR stays small for big buffers.
constexpr std::size_t kScrubUnrollLimit = 64;

// Non-prunable scrub of one buffer (whitepaper 8.2). Volatile stores (and volatile memset) are
// never removed by the optimizer, even though LLVM may delete plain stores to non-escaping
// allocas. The pointer is also handed to an empty asm with a memory clobber, so the buffer
// counts as read after it is zeroed. `ptr` points at the first element in every storage kind.
void CodeGenerator::scrub(const std::string& ptr, const TypeInfo& type){
    const std::string et = ir_type(type.primitive_type);
    if (!type.is_array()){
        emit("store volatile " + et + " 0, ptr " + ptr);
    }
    else if (type.array_size <= kScrubUnrollLimit){
        for (std::size_t k = 0; k < type.array_size; ++k){
            const std::string g = new_tmp();
            emit(g + " = getelementptr " + et + ", ptr " + ptr + ", i64 " + std::to_string(k));
            emit("store volatile " + et + " 0, ptr " + g);
        }
    }
    else{
        const std::size_t bytes = type.array_size * ast::byte_width(type.primitive_type);
        ensure_declared_intrinsic("declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)");
        emit("call void @llvm.memset.p0.i64(ptr " + ptr + ", i8 0, i64 " + std::to_string(bytes) + ", i1 true)");
    }
    emit("call void asm sideeffect \"\", \"r,~{memory}\"(ptr " + ptr + ") nounwind");
}

void CodeGenerator::epilogue_zeroize_stores(){
    for (const ZeroBuf& z : zeroize_list_){
        scrub(z.slot, z.type);
    }
}

void CodeGenerator::gen_zeroize_intrinsic(ast::ZeroizeNode* node){
    auto* id = dynamic_cast<ast::IdentifierNode*>(node->Target_);
    if (!id){
        throw std::runtime_error("internal: zeroize target must be an array variable");
    }
    Binding b = lookup(id->Identifier_);
    if (!b.type.is_array()){
        throw std::runtime_error("internal: zeroize target is not an array");
    }
    gen_zeroize_buf(b);
}

void CodeGenerator::gen_zeroize_buf(const Binding& b){
    scrub(b.ptr, b.type);
}

// Expressions

Value CodeGenerator::gen_expr(ast::Node* n){
    // The analyzer folds constant integer expressions (`1 << 40`, `0xFFFFFFFF * 0xFFFFFFFF`,
    // `len(a)`, ...) into exact literals so they can initialize any integer width.
    // Emit that exact value instead of re-evaluating the expression in a default
    // (possibly too narrow) width. Folded subtrees never contain calls, so nothing is lost.
    if (n->has_cached_type() && n->cached_type().is_int_literal && n->cached_type().is_constant_value){
        return make_literal_value(n->cached_type().literal_value);
    }
    if (auto* p = dynamic_cast<ast::IdentifierNode*>(n)){
        return gen_identifier(p);
    }
    if (auto* p = dynamic_cast<ast::IntegerNode*>(n)){
        return make_literal_value(parse_raw_integer(p->get_value()));
    }
    if (auto* p = dynamic_cast<ast::BooleanNode*>(n)){
        Value v;
        v.type = TypeInfo::make_scalar(PrimitiveType::BOOL, Secrecy::PUB);
        v.operand = p->value_ ? "true" : "false";
        return v;
    }
    if (auto* p = dynamic_cast<ast::ArrayAccessNode*>(n)){
        return gen_array_access(p);
    }
    if (auto* p = dynamic_cast<ast::BinaryOperationNode*>(n)){
        if (p->has_cached_type() && p->cached_type().is_int_literal){
            return make_literal_value(p->cached_type().literal_value);
        }
        return gen_binary(p);
    }
    if (auto* p = dynamic_cast<ast::UnaryOperationNode*>(n)){
        return gen_unary(p);
    }
    if (auto* p = dynamic_cast<ast::TernaryNode*>(n)){
        return gen_ternary(p);
    }
    if (auto* p = dynamic_cast<ast::TypeCastNode*>(n)){
        return gen_cast(p);
    }
    if (auto* p = dynamic_cast<ast::FunctionCallNode*>(n)){
        return gen_call(p, nullptr);
    }
    if (auto* p = dynamic_cast<ast::AEGISNode*>(n)){
        return gen_aegis(p);
    }
    throw std::runtime_error("internal: unsupported expression kind for codegen");
}

Value CodeGenerator::gen_identifier(ast::IdentifierNode* n){
    Binding b = lookup(n->Identifier_);
    if (b.type.is_array()){
        Value v;
        v.operand = b.ptr;
        v.type = b.type;
        v.pointer = true;
        return v;
    }
    Value v;
    v.operand = new_tmp();
    emit(v.operand + " = load " + ir_type(b.type.primitive_type) + ", ptr " + b.ptr);
    v.type = b.type;
    return v;
}

Value CodeGenerator::gen_binary(ast::BinaryOperationNode* n){
    Value l = gen_expr(n->LeftExp_);
    Value r = gen_expr(n->RightExp_);

    switch (n->BinOp_){
        case Operator::EQUALS_TO:
        case Operator::NOT_EQUALS_TO:
            if (l.type.is_array() || r.type.is_array()){
                return gen_array_equality(n, l, r, n->BinOp_ == Operator::EQUALS_TO);
            }
            return gen_binary_relational(n, l, r);

        case Operator::LESS_THAN:
        case Operator::LESS_THAN_EQUALS_TO:
        case Operator::GREATER_THAN:
        case Operator::GREATER_THAN_EQUALS_TO:
            return gen_binary_relational(n, l, r);

        default:
            return gen_binary_arith(n, l, r);
    }
}

// Inline asm barrier: keeps mask opaque to optimizer
std::string CodeGenerator::asm_mask_barrier(const std::string& mask_ssa, unsigned width){
    if (width == 128){
        const std::string lo = new_tmp();
        emit(lo + " = trunc i128 " + mask_ssa + " to i64");
        const std::string lo_b = asm_mask_barrier(lo, 64);

        const std::string hi_sh = new_tmp();
        emit(hi_sh + " = lshr i128 " + mask_ssa + ", 64");
        const std::string hi = new_tmp();
        emit(hi + " = trunc i128 " + hi_sh + " to i64");
        const std::string hi_b = asm_mask_barrier(hi, 64);

        const std::string lo_z = new_tmp();
        emit(lo_z + " = zext i64 " + lo_b + " to i128");
        const std::string hi_z = new_tmp();
        emit(hi_z + " = zext i64 " + hi_b + " to i128");
        const std::string hi_l = new_tmp();
        emit(hi_l + " = shl i128 " + hi_z + ", 64");
        const std::string out = new_tmp();
        emit(out + " = or i128 " + hi_l + ", " + lo_z);
        return out;
    }

    const std::string it = ir_type_from_bits(width);
    const std::string out = new_tmp();
    emit(out + " = call " + it + " asm sideeffect \"" + kMaskBarrierTemplate + "\", \"" + kMaskBarrierConstraints + "\"(" + it + " " + mask_ssa + ") nounwind");
    return out;
}

Value CodeGenerator::gen_binary_relational(ast::BinaryOperationNode* n, Value l, Value r){
    const Secrecy s = ast::join(l.type.secrecy, r.type.secrecy);
    const bool is_eq = (n->BinOp_ == Operator::EQUALS_TO || n->BinOp_ == Operator::NOT_EQUALS_TO);

    const bool l_cached_lit = n->LeftExp_->has_cached_type() && n->LeftExp_->cached_type().is_int_literal;
    const bool r_cached_lit = n->RightExp_->has_cached_type() && n->RightExp_->cached_type().is_int_literal;

    // Determine comparison type
    PrimitiveType prim;
    bool bool_cmp = false;
    if (l.type.is_int_literal && r.type.is_int_literal){
        if (!is_eq && l.type.primitive_type == PrimitiveType::BOOL){
            throw std::runtime_error("internal: relational on bools is not a scalar primitive");
        }
        bool_cmp = false;
        prim = literal_default_type(l.type.literal_value);
        if (ast::bit_width(literal_default_type(r.type.literal_value)) >
            ast::bit_width(prim)){
            prim = literal_default_type(r.type.literal_value);
        }
    }
    else if (l.type.is_int_literal || r.type.is_int_literal){
        if (!is_eq && (l.type.primitive_type == PrimitiveType::BOOL || r.type.primitive_type == PrimitiveType::BOOL)){
            throw std::runtime_error("internal: relational on bools is not a scalar primitive");
        }
        bool_cmp = false;
        prim = l.type.is_int_literal ? r.type.primitive_type : l.type.primitive_type;
    }
    else if (l_cached_lit != r_cached_lit){
        prim = l_cached_lit ? r.type.primitive_type : l.type.primitive_type;
    }
    else if (l.type.primitive_type == PrimitiveType::BOOL && r.type.primitive_type == PrimitiveType::BOOL){
        bool_cmp = true;
        prim = PrimitiveType::BOOL;
    }
    else{
        prim = l.type.primitive_type;
    }

    std::string pred;
    if (is_eq){
        pred = (n->BinOp_ == Operator::EQUALS_TO ? "eq" : "ne");
    }
    else{
        switch (n->BinOp_){
            case Operator::LESS_THAN: pred = "ult"; break;
            case Operator::LESS_THAN_EQUALS_TO: pred = "ule"; break;
            case Operator::GREATER_THAN: pred = "ugt"; break;
            case Operator::GREATER_THAN_EQUALS_TO: pred = "uge"; break;
            default: throw std::runtime_error("internal: unknown relational");
        }
    }

    if (bool_cmp){
        const std::string res = new_tmp();
        emit(res + " = icmp " + pred + " i1 " + l.operand + ", " + r.operand);
        Value v;
        v.type = TypeInfo::make_scalar(PrimitiveType::BOOL, s);
        v.operand = res;
        return v;
    }

    l = promote_literal(l, prim);
    r = promote_literal(r, prim);

    const std::string it = ir_type(prim);
    const std::string res = new_tmp();
    emit(res + " = icmp " + pred + " " + it + " " + l.operand + ", " + r.operand);
    Value v;
    v.type = TypeInfo::make_scalar(PrimitiveType::BOOL, s);
    v.operand = res;
    return v;
}

Value CodeGenerator::gen_binary_arith(ast::BinaryOperationNode* n, Value l, Value r){
    const Secrecy s = ast::join(l.type.secrecy, r.type.secrecy);

    const bool is_shift = (n->BinOp_ == Operator::BIT_SHIFT_LEFT || n->BinOp_ == Operator::BIT_SHIFT_RIGHT);
    const bool l_cached_lit = n->LeftExp_->has_cached_type() && n->LeftExp_->cached_type().is_int_literal;
    const bool r_cached_lit = n->RightExp_->has_cached_type() && n->RightExp_->cached_type().is_int_literal;

    // Determine operation width
    PrimitiveType prim;
    if (is_shift){
        prim = l.type.is_int_literal
            ? literal_default_type(l.type.literal_value)
            : l.type.primitive_type;
    }
    else if (n->has_cached_type() && !n->cached_type().is_int_literal){
        prim = n->cached_type().primitive_type;
    }
    else if (l.type.is_int_literal && r.type.is_int_literal){
        prim = literal_default_type(l.type.literal_value);
        if (ast::bit_width(literal_default_type(r.type.literal_value)) > ast::bit_width(prim)){
            prim = literal_default_type(r.type.literal_value);
        }
    }
    else if (l.type.is_int_literal){
        prim = r.type.primitive_type;
    }
    else if (r.type.is_int_literal){
        prim = l.type.primitive_type;
    }
    else if (l_cached_lit != r_cached_lit){
        prim = l_cached_lit ? r.type.primitive_type : l.type.primitive_type;
    }
    else{
        prim = l.type.primitive_type;
    }

    const std::string it = ir_type(prim);
    std::string op;
    switch (n->BinOp_){
        case Operator::PLUS: op = "add"; break;
        case Operator::MINUS: op = "sub"; break;
        case Operator::MUL: op = "mul"; break;
        case Operator::DIV: op = "udiv"; break;
        case Operator::MODULO: op = "urem"; break;
        case Operator::BIT_AND:
        case Operator::LOGICAL_AND: op = "and"; break;
        case Operator::BIT_OR:
        case Operator::LOGICAL_OR: op = "or"; break;
        case Operator::BIT_XOR: op = "xor"; break;
        case Operator::BIT_SHIFT_LEFT: op = "shl"; break;
        case Operator::BIT_SHIFT_RIGHT: op = "lshr"; break;
        default:
            throw std::runtime_error("internal: unknown arithmetic operator");
    }

    l = promote_literal(l, prim);
    r = promote_literal(r, prim);

    // Whitepaper 8.1: shift amounts are masked by (W - 1). LLVM's shl/lshr return poison for an
    // amount >= W, so an unmasked out-of-range shift is undefined once the optimizer sees it.
    if (is_shift){
        const unsigned mask = static_cast<unsigned>(ast::bit_width(prim)) - 1;
        if (r.type.is_int_literal){
            r.operand = std::to_string(static_cast<unsigned>(r.type.literal_value & mask));
        }
        else{
            const std::string m = new_tmp();
            emit(m + " = and " + it + " " + r.operand + ", " + std::to_string(mask));
            r.operand = m;
        }
    }

    Value v;
    v.type = TypeInfo::make_scalar(prim, s);
    v.operand = new_tmp();
    emit(v.operand + " = " + op + " " + it + " " + l.operand + ", " + r.operand);
    return v;
}

// Constant-time array equality: looped XOR-accumulate over all N elements without early exit.
Value CodeGenerator::gen_array_equality(ast::BinaryOperationNode* n, Value l, Value r, bool want_equality){
    if (!l.pointer || !r.pointer){
        throw std::runtime_error("internal: array equality requires whole-array operands");
    }
    if (l.type.array_size != r.type.array_size || l.type.primitive_type != r.type.primitive_type){
        throw std::runtime_error("internal: array equality requires matching type and dimensions");
    }
    const Secrecy s = ast::join(l.type.secrecy, r.type.secrecy);
    const std::string et = ir_type(l.type.primitive_type);
    const unsigned ebits = static_cast<unsigned>(ast::bit_width(l.type.primitive_type));

    const std::string pre_l  = new_label();
    const std::string head_l = new_label();
    const std::string body_l = new_label();
    const std::string exit_l = new_label();

    emit("br label %" + pre_l);
    start_block(pre_l);
    emit("br label %" + head_l);

    start_block(head_l);
    const std::string k_var   = new_tmp();
    const std::string acc_var = new_tmp();
    const std::string k_next  = new_tmp();
    const std::string na_var  = new_tmp();
    emit(k_var + " = phi i64 [ 0, %" + pre_l + " ], [ " + k_next + ", %" + body_l + " ]");
    emit(acc_var + " = phi " + et + " [ 0, %" + pre_l + " ], [ " + na_var + ", %" + body_l + " ]");
    const std::string cond = new_tmp();
    emit(cond + " = icmp ult i64 " + k_var + ", " + std::to_string(l.type.array_size));
    emit("br i1 " + cond + ", label %" + body_l + ", label %" + exit_l);

    start_block(body_l);
    const std::string lgep = new_tmp();
    emit(lgep + " = getelementptr " + et + ", ptr " + l.operand + ", i64 " + k_var);
    const std::string lx = new_tmp();
    emit(lx + " = load " + et + ", ptr " + lgep);

    const std::string rgep = new_tmp();
    emit(rgep + " = getelementptr " + et + ", ptr " + r.operand + ", i64 " + k_var);
    const std::string rx = new_tmp();
    emit(rx + " = load " + et + ", ptr " + rgep);

    const std::string d = new_tmp();
    emit(d + " = xor " + et + " " + lx + ", " + rx);
    std::string contrib = d;
    if (s == Secrecy::SEC){
        // Keep per-element diff opaque so LoopIdiomRecognize cannot rewrite
        // the loop into a short-circuiting bcmp/memcmp.
        contrib = asm_mask_barrier(d, ebits);
    }
    emit(na_var + " = or " + et + " " + acc_var + ", " + contrib);
    emit(k_next + " = add i64 " + k_var + ", 1");
    emit("br label %" + head_l);

    start_block(exit_l);

    const std::string cmp_op = want_equality ? "eq" : "ne";
    const std::string cmp = new_tmp();
    emit(cmp + " = icmp " + cmp_op + " " + et + " " + acc_var + ", 0");

    std::string final_op = cmp;
    if (s == Secrecy::SEC){
        const std::string z = new_tmp();
        emit(z + " = zext i1 " + cmp + " to i8");
        const std::string b = asm_mask_barrier(z, 8);
        const std::string tr = new_tmp();
        emit(tr + " = trunc i8 " + b + " to i1");
        final_op = tr;
    }

    (void)n;
    Value v;
    v.operand = final_op;
    v.type = TypeInfo::make_scalar(PrimitiveType::BOOL, s);
    return v;
}

Value CodeGenerator::gen_unary(ast::UnaryOperationNode* n){
    Value t = gen_expr(n->TargetExp_);
    PrimitiveType prim = t.type.is_int_literal
        ? literal_default_type(t.type.literal_value)
        : t.type.primitive_type;

    Value v;
    v.operand = new_tmp();
    if (n->UnOp_ == UnaryOperator::LOGICAL_NOT){
        emit(v.operand + " = xor i1 " + t.operand + ", true");
        v.type = TypeInfo::make_scalar(PrimitiveType::BOOL, t.type.secrecy);
    }
    else{
        emit(v.operand + " = xor " + ir_type(prim) + " " + t.operand + ", -1");
        v.type = TypeInfo::make_scalar(prim, t.type.secrecy);
    }
    v.type.is_int_literal = false;
    return v;
}

Value CodeGenerator::gen_ternary(ast::TernaryNode* node){
    Value c = gen_expr(node->CondExpression_);
    Value t = gen_expr(node->TruePath_);
    Value f = gen_expr(node->FalsePath_);

    // Determine result type
    PrimitiveType prim;
    if (node->has_cached_type() && !node->cached_type().is_int_literal){
        prim = node->cached_type().primitive_type;
    }
    else if (t.type.is_int_literal && f.type.is_int_literal){
        prim = ast::bit_width(literal_default_type(t.type.literal_value)) >=
               ast::bit_width(literal_default_type(f.type.literal_value))
               ? literal_default_type(t.type.literal_value)
               : literal_default_type(f.type.literal_value);
    }
    else if (t.type.is_int_literal){
        prim = f.type.primitive_type;
    }
    else if (f.type.is_int_literal){
        prim = t.type.primitive_type;
    }
    else{
        prim = t.type.primitive_type;
    }

    const Secrecy s = ast::join(ast::join(c.type.secrecy, t.type.secrecy), f.type.secrecy);

    if (prim == PrimitiveType::BOOL){
        // Lower boolean ternary in i8 to avoid zext i1 to i1
        const std::string cz = new_tmp();
        emit(cz + " = zext i1 " + c.operand + " to i8");
        const std::string m = new_tmp();
        emit(m + " = sub i8 0, " + cz);
        const std::string m2 = asm_mask_barrier(m, 8);

        const std::string t8 = new_tmp();
        emit(t8 + " = zext i1 " + t.operand + " to i8");
        const std::string f8 = new_tmp();
        emit(f8 + " = zext i1 " + f.operand + " to i8");

        const std::string x1 = new_tmp();
        emit(x1 + " = xor i8 " + f8 + ", " + t8);
        const std::string x2 = new_tmp();
        emit(x2 + " = and i8 " + x1 + ", " + m2);
        const std::string res8 = new_tmp();
        emit(res8 + " = xor i8 " + f8 + ", " + x2);

        const std::string res = new_tmp();
        emit(res + " = trunc i8 " + res8 + " to i1");

        Value v;
        v.type = TypeInfo::make_scalar(prim, s);
        v.operand = res;
        return v;
    }

    t = promote_literal(t, prim);
    f = promote_literal(f, prim);

    const std::string it = ir_type(prim);

    // mask = (cond != false) ? -1 : 0
    const std::string cz = new_tmp();
    emit(cz + " = zext i1 " + c.operand + " to " + it);
    const std::string m = new_tmp();
    emit(m + " = sub " + it + " 0, " + cz);

    // Assembly barrier
    const std::string m2 = asm_mask_barrier(m, static_cast<unsigned>(ast::bit_width(prim)));

    // Bitwise select: false ^ ((true ^ false) & mask)
    const std::string x1 = new_tmp();
    emit(x1 + " = xor " + it + " " + f.operand + ", " + t.operand);
    const std::string x2 = new_tmp();
    emit(x2 + " = and " + it + " " + x1 + ", " + m2);
    const std::string res = new_tmp();
    emit(res + " = xor " + it + " " + f.operand + ", " + x2);

    Value v;
    v.type = TypeInfo::make_scalar(prim, s);
    v.operand = res;
    return v;
}

Value CodeGenerator::gen_cast(ast::TypeCastNode* node){
    Value src = gen_expr(node->Expression_);
    const PrimitiveType target = node->Type_;

    Value v;
    v.type = TypeInfo::make_scalar(target, src.type.secrecy);
    if (src.type.is_int_literal){
        v.operand = ast::u128_to_string(src.type.literal_value);
        return v;
    }

    const unsigned sw = static_cast<unsigned>(ast::bit_width(src.type.primitive_type));
    const unsigned tw = static_cast<unsigned>(ast::bit_width(target));
    if (sw == tw){
        v.operand = src.operand;
        return v;
    }
    if (sw < tw){
        v.operand = new_tmp();
        emit(v.operand + " = zext " + ir_type(src.type.primitive_type) + " " + src.operand
             + " to " + ir_type(target));
    }
    else{
        v.operand = new_tmp();
        emit(v.operand + " = trunc " + ir_type(src.type.primitive_type) + " " + src.operand
             + " to " + ir_type(target));
    }
    return v;
}

// Array access

Value CodeGenerator::gen_array_element_ptr(const Binding& arr, const std::string& idx_operand){
    Value v;
    v.type = TypeInfo::make_scalar(arr.type.primitive_type, arr.type.secrecy);
    v.operand = new_tmp();
    const std::string et = ir_type(arr.type.primitive_type);
    if (arr.storage == Storage::LocalAlloca || arr.storage == Storage::GlobalArray){
        emit(v.operand + " = getelementptr [" + std::to_string(arr.type.array_size) + " x " + et
             + "], ptr " + arr.ptr + ", i64 0, i64 " + idx_operand);
    }
    else{
        emit(v.operand + " = getelementptr " + et + ", ptr " + arr.ptr + ", i64 " + idx_operand);
    }
    return v;
}

Value CodeGenerator::gen_array_access(ast::ArrayAccessNode* node){
    Binding b = lookup(node->Identifier_);
    if (!b.type.is_array()){
        throw std::runtime_error("internal: indexing a non-array");
    }

    Value idx = gen_expr(node->Index_);

    if (idx.type.is_int_literal){
        Value g = gen_array_element_ptr(b, idx.operand);
        Value v;
        v.operand = new_tmp();
        emit(v.operand + " = load " + ir_type(g.type.primitive_type) + ", ptr " + g.operand);
        v.type = TypeInfo::make_scalar(b.type.primitive_type,
                                       ast::join(b.type.secrecy, idx.type.secrecy));
        return v;
    }

    if (idx.type.is_secret()){
        return gen_oblivious_scan(b, idx);
    }

    // Public dynamic index
    std::string idx_op = idx.operand;
    const unsigned w = static_cast<unsigned>(ast::bit_width(idx.type.primitive_type));
    if (w < 64){
        const std::string z = new_tmp();
        emit(z + " = zext " + ir_type(idx.type.primitive_type) + " " + idx.operand + " to i64");
        idx_op = z;
    } else if (w > 64){
        const std::string t = new_tmp();
        emit(t + " = trunc " + ir_type(idx.type.primitive_type) + " " + idx.operand + " to i64");
        idx_op = t;
    }
    Value g = gen_array_element_ptr(b, idx_op);
    Value v;
    v.operand = new_tmp();
    emit(v.operand + " = load " + ir_type(g.type.primitive_type) + ", ptr " + g.operand);
    v.type = TypeInfo::make_scalar(b.type.primitive_type, b.type.secrecy);
    return v;
}

// Constant-time array lookup: looped scan over 0..N-1 with masked select.
Value CodeGenerator::gen_oblivious_scan(const Binding& arr, const Value& idx){
    Value v;
    v.operand = gen_batched_scan(arr, {idx}).at(0);
    v.type = TypeInfo::make_scalar(arr.type.primitive_type, Secrecy::SEC);
    return v;
}

std::vector<std::string> CodeGenerator::gen_batched_scan(const Binding& arr, const std::vector<Value>& idxs){
    if (simd_ && simd_eligible(arr, idxs)){
        return gen_batched_scan_simd(arr, idxs);
    }

    const std::string et = ir_type(arr.type.primitive_type);
    const unsigned ie = static_cast<unsigned>(ast::bit_width(arr.type.primitive_type));

    struct Lane { std::string idx_w; unsigned w; std::string wt; };
    std::vector<Lane> lanes;
    for (const Value& idx : idxs){
        const unsigned iw = static_cast<unsigned>(ast::bit_width(idx.type.is_int_literal
            ? PrimitiveType::U32 : idx.type.primitive_type));
        Lane l;
        l.w = (iw > ie) ? iw : ie;
        l.wt = ir_type_from_bits(l.w);
        l.idx_w = idx.operand;
        if (iw < l.w){
            l.idx_w = new_tmp();
            emit(l.idx_w + " = zext " + ir_type_from_bits(iw) + " " + idx.operand + " to " + l.wt);
        }
        lanes.push_back(l);
    }

    const std::string pre_l  = new_label();
    const std::string head_l = new_label();
    const std::string body_l = new_label();
    const std::string exit_l = new_label();

    emit("br label %" + pre_l);
    start_block(pre_l);
    emit("br label %" + head_l);

    start_block(head_l);
    const std::string k_var  = new_tmp();
    const std::string k_next = new_tmp();
    std::vector<std::string> acc(lanes.size()), next(lanes.size());
    for (std::size_t j = 0; j < lanes.size(); ++j){
        acc[j] = new_tmp();
        next[j] = new_tmp();
    }
    emit(k_var + " = phi i64 [ 0, %" + pre_l + " ], [ " + k_next + ", %" + body_l + " ]");
    for (std::size_t j = 0; j < lanes.size(); ++j){
        emit(acc[j] + " = phi " + et + " [ 0, %" + pre_l + " ], [ " + next[j] + ", %" + body_l + " ]");
    }
    const std::string cond = new_tmp();
    emit(cond + " = icmp ult i64 " + k_var + ", " + std::to_string(arr.type.array_size));
    emit("br i1 " + cond + ", label %" + body_l + ", label %" + exit_l);

    start_block(body_l);
    Value g = gen_array_element_ptr(arr, k_var);
    const std::string e = new_tmp();
    emit(e + " = load " + et + ", ptr " + g.operand);

    std::unordered_map<unsigned, std::string> k_at_width;
    for (std::size_t j = 0; j < lanes.size(); ++j){
        const Lane& l = lanes[j];
        std::string& k_w = k_at_width[l.w];
        if (k_w.empty()){
            k_w = k_var;
            if (l.w < 64){
                k_w = new_tmp();
                emit(k_w + " = trunc i64 " + k_var + " to " + l.wt);
            }
            else if (l.w > 64){
                k_w = new_tmp();
                emit(k_w + " = zext i64 " + k_var + " to " + l.wt);
            }
        }
        const std::string diff = new_tmp();
        emit(diff + " = xor " + l.wt + " " + l.idx_w + ", " + k_w);
        const std::string eq = new_tmp();
        emit(eq + " = icmp eq " + l.wt + " " + diff + ", 0");
        const std::string z = new_tmp();
        emit(z + " = zext i1 " + eq + " to " + l.wt);
        const std::string msk = new_tmp();
        emit(msk + " = sub " + l.wt + " 0, " + z);
        std::string msk_e = asm_mask_barrier(msk, l.w);
        if (l.w > ie){
            const std::string tr = new_tmp();
            emit(tr + " = trunc " + l.wt + " " + msk_e + " to " + et);
            msk_e = tr;
        }
        const std::string masked = new_tmp();
        emit(masked + " = and " + et + " " + e + ", " + msk_e);
        emit(next[j] + " = or " + et + " " + acc[j] + ", " + masked);
    }
    emit(k_next + " = add i64 " + k_var + ", 1");
    emit("br label %" + head_l);

    start_block(exit_l);
    return acc;
}

bool CodeGenerator::simd_eligible(const Binding& arr, const std::vector<Value>& idxs) const {
    if (arr.type.primitive_type != PrimitiveType::U8 || arr.type.array_size > 256){
        return false;
    }
    for (const Value& idx : idxs){
        if (idx.type.is_int_literal || idx.type.primitive_type != PrimitiveType::U8){
            return false;
        }
    }
    return true;
}

namespace {
    std::string splat16(unsigned v){
        std::string s = "<";
        for (int i = 0; i < 16; ++i){
            s += (i ? ", i8 " : "i8 ") + std::to_string(v);
        }
        return s + ">";
    }
}

std::vector<std::string> CodeGenerator::gen_batched_scan_simd(const Binding& arr, const std::vector<Value>& idxs){
    const std::size_t n = arr.type.array_size;
    const std::size_t chunks = (n + 15) / 16;
    const std::string v16 = "<16 x i8>";
    ensure_declared_intrinsic("declare <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8>, <16 x i8>)");

    std::vector<std::string> chunk(chunks);
    for (std::size_t h = 0; h < chunks; ++h){
        if (16 * h + 16 <= n){
            Value g = gen_array_element_ptr(arr, std::to_string(16 * h));
            chunk[h] = new_tmp();
            emit(chunk[h] + " = load " + v16 + ", ptr " + g.operand + ", align 1");
        }
        else{
            std::string acc = "zeroinitializer";
            for (std::size_t i = 16 * h; i < n; ++i){
                Value g = gen_array_element_ptr(arr, std::to_string(i));
                const std::string x = new_tmp();
                emit(x + " = load i8, ptr " + g.operand);
                const std::string ins = new_tmp();
                emit(ins + " = insertelement " + v16 + " " + acc + ", i8 " + x + ", i32 " + std::to_string(i - 16 * h));
                acc = ins;
            }
            chunk[h] = acc;
        }
    }

    std::vector<std::string> out;
    for (std::size_t base = 0; base < idxs.size(); base += 16){
        const std::size_t lanes = std::min<std::size_t>(16, idxs.size() - base);
        std::string iv = "zeroinitializer";
        for (std::size_t j = 0; j < lanes; ++j){
            const std::string ins = new_tmp();
            emit(ins + " = insertelement " + v16 + " " + iv + ", i8 " + idxs[base + j].operand + ", i32 " + std::to_string(j));
            iv = ins;
        }
        const std::string lo = new_tmp();
        emit(lo + " = and " + v16 + " " + iv + ", " + splat16(15));
        const std::string hi = new_tmp();
        emit(hi + " = lshr " + v16 + " " + iv + ", " + splat16(4));

        std::string acc = "zeroinitializer";
        for (std::size_t h = 0; h < chunks; ++h){
            const std::string r = new_tmp();
            emit(r + " = call " + v16 + " @llvm.x86.ssse3.pshuf.b.128(" + v16 + " " + chunk[h] + ", " + v16 + " " + lo + ")");
            const std::string eq = new_tmp();
            emit(eq + " = icmp eq " + v16 + " " + hi + ", " + splat16(static_cast<unsigned>(h)));
            const std::string m = new_tmp();
            emit(m + " = sext <16 x i1> " + eq + " to " + v16);
            const std::string mb = new_tmp();
            emit(mb + " = call " + v16 + " asm sideeffect \"\", \"=x,0\"(" + v16 + " " + m + ") nounwind");
            const std::string t = new_tmp();
            emit(t + " = and " + v16 + " " + r + ", " + mb);
            const std::string na = new_tmp();
            emit(na + " = or " + v16 + " " + acc + ", " + t);
            acc = na;
        }
        for (std::size_t j = 0; j < lanes; ++j){
            const std::string x = new_tmp();
            emit(x + " = extractelement " + v16 + " " + acc + ", i32 " + std::to_string(j));
            out.push_back(x);
        }
    }
    return out;
}

bool CodeGenerator::is_identifier(ast::Node* n, const std::string& name){
    auto* id = dynamic_cast<ast::IdentifierNode*>(n);
    return id && id->Identifier_ == name;
}

bool CodeGenerator::batch_safe_expr(ast::Node* n, const std::string& counter, const std::string& dst){
    if (!n){
        return false;
    }
    if (dynamic_cast<ast::IntegerNode*>(n) || dynamic_cast<ast::BooleanNode*>(n)){
        return true;
    }
    if (auto* id = dynamic_cast<ast::IdentifierNode*>(n)){
        return id->Identifier_ != dst;
    }
    if (auto* a = dynamic_cast<ast::ArrayAccessNode*>(n)){
        if (a->Identifier_ == dst && !is_identifier(a->Index_, counter)){
            return false;
        }
        return batch_safe_expr(a->Index_, counter, dst);
    }
    if (auto* b = dynamic_cast<ast::BinaryOperationNode*>(n)){
        return batch_safe_expr(b->LeftExp_, counter, dst) && batch_safe_expr(b->RightExp_, counter, dst);
    }
    if (auto* u = dynamic_cast<ast::UnaryOperationNode*>(n)){
        return batch_safe_expr(u->TargetExp_, counter, dst);
    }
    if (auto* c = dynamic_cast<ast::TypeCastNode*>(n)){
        return batch_safe_expr(c->Expression_, counter, dst);
    }
    if (auto* t = dynamic_cast<ast::TernaryNode*>(n)){
        return batch_safe_expr(t->CondExpression_, counter, dst) && batch_safe_expr(t->TruePath_, counter, dst)
            && batch_safe_expr(t->FalsePath_, counter, dst);
    }
    if (auto* g = dynamic_cast<ast::AEGISNode*>(n)){
        for (ast::Node* arg : g->Arguments_){
            if (!batch_safe_expr(arg, counter, dst)){
                return false;
            }
        }
        return true;
    }
    return false;
}

namespace {
    bool folded_constant(ast::Node* n, u128& out){
        if (n && n->has_cached_type() && n->cached_type().is_int_literal && n->cached_type().is_constant_value){
            out = n->cached_type().literal_value;
            return true;
        }
        return false;
    }
    constexpr u128 kMaxBatchLanes = 64;
}

bool CodeGenerator::try_gen_batched_lookup_loop(ast::ForLoopNode* node){
    auto* init = dynamic_cast<ast::VariableNode*>(node->InitStatement_);
    if (!init || !init->variable_ || init->variable_->symbol_type_ != SymbolType::VARIABLE
        || init->variable_->secrecy_ != Secrecy::PUB){
        return false;
    }
    const std::string j = init->variable_->identifier_;
    u128 a = 0, b = 0, one = 0;
    if (!folded_constant(init->init_exp_, a)){
        return false;
    }
    auto* cond = dynamic_cast<ast::BinaryOperationNode*>(node->CondExpression_);
    if (!cond || cond->BinOp_ != Operator::LESS_THAN || !is_identifier(cond->LeftExp_, j)
        || !folded_constant(cond->RightExp_, b)){
        return false;
    }
    if (b <= a || b - a < 2 || b - a > kMaxBatchLanes || !ast::literal_fits(b, init->variable_->primitive_type_)){
        return false;
    }
    auto* upd = dynamic_cast<ast::AssignmentNode*>(node->UpdateStatement_);
    if (!upd || !is_identifier(upd->target_, j)){
        return false;
    }
    auto* inc = dynamic_cast<ast::BinaryOperationNode*>(upd->expression_);
    if (!inc || inc->BinOp_ != Operator::PLUS
        || !((is_identifier(inc->LeftExp_, j) && folded_constant(inc->RightExp_, one) && one == 1)
             || (is_identifier(inc->RightExp_, j) && folded_constant(inc->LeftExp_, one) && one == 1))){
        return false;
    }
    if (!node->Body_ || node->Body_->BlockStatements_.size() != 1){
        return false;
    }
    auto* st = dynamic_cast<ast::AssignmentNode*>(node->Body_->BlockStatements_[0]);
    auto* dst = st ? dynamic_cast<ast::ArrayAccessNode*>(st->target_) : nullptr;
    auto* src = st ? dynamic_cast<ast::ArrayAccessNode*>(st->expression_) : nullptr;
    if (!dst || !src || !is_identifier(dst->Index_, j) || src->Identifier_ == dst->Identifier_){
        return false;
    }
    ast::Node* e = src->Index_;
    if (!e || !e->has_cached_type() || !e->cached_type().is_secret() || e->cached_type().is_int_literal){
        return false;
    }
    const Binding tb = lookup(src->Identifier_);
    const Binding db = lookup(dst->Identifier_);
    if (!tb.type.is_array() || !db.type.is_array() || tb.type.primitive_type != db.type.primitive_type
        || b > db.type.array_size){
        return false;
    }

    if (!(tb.storage == Storage::GlobalArray || tb.storage == Storage::LocalAlloca
          || db.storage == Storage::LocalAlloca)){
        return false;
    }
    if (!batch_safe_expr(e, j, dst->Identifier_)){
        return false;
    }

    scopes_.emplace_back();
    gen_stmt(init);
    const Binding jb = lookup(j);
    const std::string jt = ir_type(jb.type.primitive_type);
    std::vector<Value> idxs;
    for (u128 v = a; v < b; ++v){
        emit("store " + jt + " " + ast::u128_to_string(v) + ", ptr " + jb.ptr);
        idxs.push_back(gen_expr(e));
    }
    const std::vector<std::string> res = gen_batched_scan(tb, idxs);
    const std::string et = ir_type(db.type.primitive_type);
    for (std::size_t lane = 0; lane < res.size(); ++lane){
        Value g = gen_array_element_ptr(db, ast::u128_to_string(a + lane));
        emit("store " + et + " " + res[lane] + ", ptr " + g.operand);
    }
    emit("store " + jt + " " + ast::u128_to_string(b) + ", ptr " + jb.ptr);
    scopes_.pop_back();
    return true;
}

std::string CodeGenerator::ir_type_from_bits(unsigned bits){
    return "i" + std::to_string(bits);
}

Value CodeGenerator::gen_call(ast::FunctionCallNode* node, const std::string* sret_dest){
    // I/O builtins are lowered to type-specific runtime entry points, so the runtime knows the
    // exact width it reads/prints and, for arrays, the element count (T = bool/u8/.../u128)
    if (node->FnName_ == "read" || node->FnName_ == "read_hex"){
        ast::Node* a_node = node->Arguments_.at(0);
        if (auto* id = dynamic_cast<ast::IdentifierNode*>(a_node)){
            const Binding& b = lookup(id->Identifier_);
            const std::string sfx = ast::primitive_name(b.type.primitive_type);
            if (b.type.is_array()){
                const std::string fn = "@aegis_" + node->FnName_ + "_" + sfx + "_array";
                ensure_declared_intrinsic("declare void " + fn + "(ptr, i64)");
                emit("call void " + fn + "(ptr " + b.ptr + ", i64 " + std::to_string(b.type.array_size) + ")");
            } else {
                const std::string fn = "@aegis_" + node->FnName_ + "_" + sfx;
                ensure_declared_intrinsic("declare void " + fn + "(ptr)");
                emit("call void " + fn + "(ptr " + b.ptr + ")");
            }
        } else if (auto* acc = dynamic_cast<ast::ArrayAccessNode*>(a_node)){
            const Binding& b = lookup(acc->Identifier_);
            Value idx = gen_expr(acc->Index_);
            std::string idx_op = idx.operand;
            if (!idx.type.is_int_literal){
                const unsigned w = static_cast<unsigned>(ast::bit_width(idx.type.primitive_type));
                if (w < 64){
                    const std::string z = new_tmp();
                    emit(z + " = zext " + ir_type(idx.type.primitive_type) + " " + idx.operand + " to i64");
                    idx_op = z;
                } else if (w > 64){
                    const std::string t = new_tmp();
                    emit(t + " = trunc " + ir_type(idx.type.primitive_type) + " " + idx.operand + " to i64");
                    idx_op = t;
                }
            }
            Value g = gen_array_element_ptr(b, idx_op);
            const std::string fn = "@aegis_" + node->FnName_ + "_" + ast::primitive_name(b.type.primitive_type);
            ensure_declared_intrinsic("declare void " + fn + "(ptr)");
            emit("call void " + fn + "(ptr " + g.operand + ")");
        } else {
            throw std::runtime_error("internal: " + node->FnName_ + " needs a variable or an array element");
        }
        Value out;
        out.type = TypeInfo::make_void();
        return out;
    }

    if (node->FnName_ == "print" || node->FnName_ == "print_hex"){
        for (ast::Node* a_node : node->Arguments_){
            Value a = gen_expr(a_node);
            const std::string sfx = ast::primitive_name(a.type.primitive_type);
            if (a.type.is_array() || a.pointer){
                const std::string fn = "@aegis_" + node->FnName_ + "_" + sfx + "_array";
                ensure_declared_intrinsic("declare void " + fn + "(ptr, i64)");
                emit("call void " + fn + "(ptr " + a.operand + ", i64 " + std::to_string(a.type.array_size) + ")");
            } else {
                const PrimitiveType pt = a.type.primitive_type;
                const bool narrow = (pt == PrimitiveType::BOOL || pt == PrimitiveType::U8 || pt == PrimitiveType::U16);
                const std::string param = ir_type(pt) + (narrow ? " zeroext" : "");
                const std::string fn = "@aegis_" + node->FnName_ + "_" + sfx;
                ensure_declared_intrinsic("declare void " + fn + "(" + param + ")");
                emit("call void " + fn + "(" + param + " " + a.operand + ")");
            }
        }

        ensure_declared_intrinsic("declare void @aegis_print_end()");
        emit("call void @aegis_print_end()");
        Value out;
        out.type = TypeInfo::make_void();
        return out;
    }

    auto it = fns_.find(node->FnName_);
    if (it == fns_.end()){
        throw std::runtime_error("undefined function '" + node->FnName_ + "'");
    }
    const FunctionSig& fsig = it->second;

    // Build the operand list.
    std::string operands;
    std::vector<std::string> arg_ptrs;
    for (std::size_t i = 0; i < fsig.params.size() && i < node->Arguments_.size(); ++i){
        const TypeInfo& pt = fsig.params[i];
        Value a = gen_expr(node->Arguments_[i]);
        if (pt.is_array()){
            if (!a.pointer){
                throw std::runtime_error("internal: array parameter needs a pointer operand");
            }
            arg_ptrs.push_back(a.operand);
            if (!operands.empty()){
                operands += ", ";
            }
            operands += "ptr " + a.operand;
            continue;
        }
        a = promote_literal(a, pt.primitive_type);
        if (!operands.empty()){
            operands += ", ";
        }
        operands += ir_type(pt.primitive_type) + " " + a.operand;
    }

    Value v;
    if (fsig.ret.is_array()){
        // Caller supplies sret buffer
        std::string dest = sret_dest ? *sret_dest : (new_tmp() + "_sretbuf");
        if (!sret_dest){
            emit_prologue(dest + " = alloca [" + std::to_string(fsig.ret.array_size) + " x "
                          + ir_type(fsig.ret.primitive_type) + "]");
            if (fsig.ret.is_secret()){
                zeroize_list_.push_back(ZeroBuf{dest, true, fsig.ret});
            }
        }
        const std::string extra_args = operands.empty() ? "" : (", " + operands);
        emit("call void " + fn_symbol(fsig.name) + "(ptr sret(["
             + std::to_string(fsig.ret.array_size) + " x "
             + ir_type(fsig.ret.primitive_type) + "]) "
             + dest + extra_args + ")");
        v.operand = dest;
        v.type = fsig.ret;
        v.pointer = true;
        return v;
    }

    if (fsig.ret.is_void){
        if (is_c_entry_main(fsig)){
            emit(new_tmp() + " = call i32 " + fn_symbol(fsig.name) + "()");   // result ignored
        }
        else{
            emit("call void " + fn_symbol(fsig.name) + "(" + operands + ")");
        }
        Value out;
        out.type = TypeInfo::make_void();
        (void)arg_ptrs;
        return out;
    }

    Value out;
    out.operand = new_tmp();
    emit(out.operand + " = call " + ir_type(fsig.ret.primitive_type) + " "
         + fn_symbol(fsig.name) + "(" + operands + ")");
    out.type = fsig.ret;
    (void)arg_ptrs;
    return out;
}

// AEGIS intrinsics

Value CodeGenerator::gen_aegis(ast::AEGISNode* node){
    switch (node->Op_){
        case AEGISOperator::DECLASSIFY: {
            Value v = gen_expr(node->Arguments_[0]);
            v.type.secrecy = Secrecy::PUB;
            return v;
        }
        case AEGISOperator::LEN: {
            const TypeInfo& at = node->Arguments_[0]->cached_type();
            if (!at.is_array()){
                throw std::runtime_error("internal: len() over a non-array");
            }
            Value v;
            v.type = TypeInfo::make_scalar(PrimitiveType::U32, Secrecy::PUB);
            v.operand = std::to_string(at.array_size);
            return v;
        }
        case AEGISOperator::ROTL:
        case AEGISOperator::ROTR: {
            Value x = gen_expr(node->Arguments_[0]);
            Value k = gen_expr(node->Arguments_[1]);
            if (k.type.is_secret()){
                throw std::runtime_error("internal: rotate amount must be public");
            }
            // Funnel shift intrinsic for constant-time rotate
            const std::string it = ir_type(x.type.primitive_type);
            const std::string intrinsic = node->Op_ == AEGISOperator::ROTL
                ? "@llvm.fshl." + it : "@llvm.fshr." + it;
            ensure_declared_intrinsic("declare "
                + it + " " + intrinsic + "(" + it + ", " + it + ", " + it + ")");

            std::string k_op = k.operand;
            if (!k.type.is_int_literal){
                k = promote_literal(k, x.type.primitive_type);
                k_op = k.operand;
            }

            Value v;
            v.operand = new_tmp();
            emit(v.operand + " = call " + it + " " + intrinsic
                 + "(" + it + " " + x.operand + ", " + it + " " + x.operand
                 + ", " + it + " " + k_op + ")");
            v.type = TypeInfo::make_scalar(x.type.primitive_type, x.type.secrecy);
            return v;
        }
        case AEGISOperator::CT_MUL:
        case AEGISOperator::CT_DIV:
        case AEGISOperator::CT_REM: {
            Value a = gen_expr(node->Arguments_[0]);
            Value b = gen_expr(node->Arguments_[1]);
            PrimitiveType prim;
            if (node->has_cached_type() && !node->cached_type().is_int_literal){
                prim = node->cached_type().primitive_type;
            }
            else if (a.type.is_int_literal && b.type.is_int_literal){
                prim = literal_default_type(std::max(a.type.literal_value, b.type.literal_value));
            }
            else if (a.type.is_int_literal){
                prim = b.type.primitive_type;
            }
            else if (b.type.is_int_literal){
                prim = a.type.primitive_type;
            }
            else{
                prim = a.type.primitive_type;
            }
            a = promote_literal(a, prim);
            b = promote_literal(b, prim);
            const std::string it = ir_type(prim);
            const char* which = node->Op_ == AEGISOperator::CT_MUL ? "mul"
                : (node->Op_ == AEGISOperator::CT_DIV ? "div" : "rem");
            ensure_ct_helper(prim, node->Op_ != AEGISOperator::CT_MUL, node->Op_ == AEGISOperator::CT_REM);
            Value v;
            v.operand = new_tmp();
            emit(v.operand + " = call " + it + " @aegis.ct_" + which + "." + it
                 + "(" + it + " " + a.operand + ", " + it + " " + b.operand + ")");
            v.type = TypeInfo::make_scalar(prim, ast::join(a.type.secrecy, b.type.secrecy));
            return v;
        }
    }
    throw std::runtime_error("internal: unknown AEGIS intrinsic");
}

void CodeGenerator::ensure_declared_intrinsic(const std::string& line){
    if (declared_intrinsics_.insert(line).second){
        helpers_ << line << "\n";
    }
}

void CodeGenerator::ensure_ct_helper(ast::PrimitiveType w, bool div_mode, bool rem_mode){
    std::string key = (div_mode ? (rem_mode ? "rem_" : "div_") : "mul_") + ir_type(w);
    if (!emitted_helpers_.insert(key).second){
        return;
    }
    if (!div_mode){
        emit_ct_mul_helper(w);
    } else if (rem_mode){
        emit_ct_rem_helper(w);
    } else {
        emit_ct_div_helper(w);
    }
}

void CodeGenerator::emit_ct_mul_helper(ast::PrimitiveType w){
    const std::string it = ir_type(w);
    const unsigned bits = static_cast<unsigned>(ast::bit_width(w));
    helpers_ << "define internal " << it << " @aegis.ct_mul." << it << "(" << it << " %a, " << it << " %b) {\n";
    helpers_ << "entry:\n";
    helpers_ << "  br label %loop.head\n";
    helpers_ << "loop.head:\n";
    helpers_ << "  %i = phi " << it << " [ 0, %entry ], [ %i.next, %loop.body ]\n";
    helpers_ << "  %acc = phi " << it << " [ 0, %entry ], [ %acc.next, %loop.body ]\n";
    helpers_ << "  %cond = icmp ult " << it << " %i, " << bits << "\n";
    helpers_ << "  br i1 %cond, label %loop.body, label %loop.exit\n";
    helpers_ << "loop.body:\n";
    helpers_ << "  %a_sh = shl " << it << " %a, %i\n";
    helpers_ << "  %b_sh = lshr " << it << " %b, %i\n";
    helpers_ << "  %b_bit = and " << it << " %b_sh, 1\n";
    helpers_ << "  %msk_raw = sub " << it << " 0, %b_bit\n";
    const std::string msk_bar = emit_helper_barrier(helpers_, bits, "%msk_raw", "msk");
    helpers_ << "  %term = and " << it << " %a_sh, " << msk_bar << "\n";
    helpers_ << "  %acc.next = add " << it << " %acc, %term\n";
    helpers_ << "  %i.next = add " << it << " %i, 1\n";
    helpers_ << "  br label %loop.head\n";
    helpers_ << "loop.exit:\n";
    helpers_ << "  ret " << it << " %acc\n";
    helpers_ << "}\n\n";
}

static void emit_div_or_rem(std::ostringstream& out, ast::PrimitiveType w, bool is_rem){
    const std::string it = CodeGenerator::ir_type(w);
    const unsigned bits = static_cast<unsigned>(ast::bit_width(w));
    const std::string fn_name = std::string(is_rem ? "@aegis.ct_rem." : "@aegis.ct_div.") + it;

    out << "define internal " << it << " " << fn_name << "(" << it << " %a, " << it << " %b) {\n";
    out << "entry:\n";
    out << "  %b_is_nz = icmp ne " << it << " %b, 0\n";
    out << "  %b_nz_z = zext i1 %b_is_nz to " << it << "\n";
    out << "  %nz_mask_raw = sub " << it << " 0, %b_nz_z\n";
    const std::string nz_mask = emit_helper_barrier(out, bits, "%nz_mask_raw", "nz");
    out << "  br label %loop.head\n";
    out << "loop.head:\n";
    out << "  %step = phi " << it << " [ 0, %entry ], [ %step.next, %loop.body ]\n";
    out << "  %rem = phi " << it << " [ 0, %entry ], [ %rem.next, %loop.body ]\n";
    out << "  %quot = phi " << it << " [ 0, %entry ], [ %quot.next, %loop.body ]\n";
    out << "  %cond = icmp ult " << it << " %step, " << bits << "\n";
    out << "  br i1 %cond, label %loop.body, label %loop.exit\n";
    out << "loop.body:\n";
    out << "  %shift = sub " << it << " " << (bits - 1) << ", %step\n";
    out << "  %a_sh = lshr " << it << " %a, %shift\n";
    out << "  %bit = and " << it << " %a_sh, 1\n";
    out << "  %rem_sh1 = shl " << it << " %rem, 1\n";
    out << "  %rem_cur = or " << it << " %rem_sh1, %bit\n";
    out << "  %ge = icmp uge " << it << " %rem_cur, %b\n";
    out << "  %ge_z = zext i1 %ge to " << it << "\n";
    out << "  %sub_msk_raw = sub " << it << " 0, %ge_z\n";
    const std::string sub_bar = emit_helper_barrier(out, bits, "%sub_msk_raw", "sub");
    out << "  %b_sub = and " << it << " %b, " << sub_bar << "\n";
    out << "  %rem.next = sub " << it << " %rem_cur, %b_sub\n";
    out << "  %qbit = and " << it << " " << sub_bar << ", 1\n";
    out << "  %q_pos = shl " << it << " %qbit, %shift\n";
    out << "  %quot.next = or " << it << " %quot, %q_pos\n";
    out << "  %step.next = add " << it << " %step, 1\n";
    out << "  br label %loop.head\n";
    out << "loop.exit:\n";
    out << "  %res_safe = and " << it << " " << (is_rem ? "%rem" : "%quot") << ", " << nz_mask << "\n";
    out << "  ret " << it << " %res_safe\n";
    out << "}\n\n";
}

void CodeGenerator::emit_ct_div_helper(ast::PrimitiveType w){
    emit_div_or_rem(helpers_, w, false);
}

void CodeGenerator::emit_ct_rem_helper(ast::PrimitiveType w){
    emit_div_or_rem(helpers_, w, true);
}

// Helper to determine if a statement unconditionally returns
bool CodeGenerator::always_returns(ast::Node* n){
    if (dynamic_cast<ast::ReturnNode*>(n)){
        return true;
    }
    if (auto* block = dynamic_cast<ast::BlockNode*>(n)){
        for (ast::Node* s : block->BlockStatements_){
            if (always_returns(s)){
                return true;
            }
        }
        return false;
    }
    if (auto* ifn = dynamic_cast<ast::IfNode*>(n)){
        return always_returns(ifn->IfBody_) && always_returns(ifn->ElseBody_);
    }
    return false;
}

}   // namespace codegen
