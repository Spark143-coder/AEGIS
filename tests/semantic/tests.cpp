// Semantic analyzer tests built from hand-made ASTs (no lexer/parser needed).
#include "ast/node.hpp"
#include "semantic/semantic_analyzer.hpp"
#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

using namespace ast;
using M  = Mutability;
using Sc = Secrecy;
using P  = PrimitiveType;
using Op = Operator;

// ---- tiny AST builders -----------------------------------------------------
static Node* Int(const char* s)  { return new IntegerNode(s); }
static Node* Id(const char* s)   { return new IdentifierNode(s); }
static Node* Idx(const char* a, Node* i) { return new ArrayAccessNode(a, i); }
static Node* Bin(Node* l, Op o, Node* r) { return new BinaryOperationNode(l, o, r); }
// A declaration spec. It becomes a SymbolNode (let/const), an ArgumentNode
// (function parameter) or a ReturnTypeNode (return type) depending on where it is used,
// matching the current AST API (FunctionNode takes ArgumentNode* / ReturnTypeNode*).
struct Decl { M m; Sc s; P p; SymbolType st; std::string n; size_t sz; };
static Decl Sym(M m, Sc s, P p, const char* n)           { return {m, s, p, SymbolType::VARIABLE, n, 0}; }
static Decl Arr(M m, Sc s, P p, const char* n, size_t sz) { return {m, s, p, SymbolType::ARRAY, n, sz}; }
static Node* Let(const Decl& d, Node* init) { return new VariableNode(new SymbolNode(d.m, d.s, d.p, d.st, d.n, d.sz), init); }
static ArgumentNode* Param(const Decl& d) { return new ArgumentNode(d.s, d.p, d.st, d.n, d.sz, d.m == M::CONST); }
static ReturnTypeNode* RetType(const Decl& d) { return new ReturnTypeNode(d.s, d.p, d.st, d.sz); }
static Node* Assign(Node* t, Node* e) { return new AssignmentNode(t, e); }
static Node* Ret(Node* e) { return new ReturnNode(e); }
static BlockNode* Blk(std::vector<Node*> s) { return new BlockNode(std::move(s)); }

static Node* MakeFn(const char* name, const std::vector<Decl>& params, ReturnTypeNode* ret, std::vector<Node*> body) {
    std::vector<ArgumentNode*> args;
    for (const Decl& d : params) args.push_back(Param(d));
    return new FunctionNode(name, std::move(args), ret, Blk(std::move(body)));
}
// `fn name(params) { body }` (pass nullptr as ret) and `fn name(params) -> ret { body }`
static Node* Fn(const char* name, const std::vector<Decl>& params, std::nullptr_t, std::vector<Node*> body) {
    return MakeFn(name, params, nullptr, std::move(body));
}
static Node* Fn(const char* name, const std::vector<Decl>& params, const Decl& ret, std::vector<Node*> body) {
    return MakeFn(name, params, RetType(ret), std::move(body));
}
static ProgramNode* Prog(std::vector<Node*> decls) { return new ProgramNode(std::move(decls)); }
// Wraps statements into `fn f(params) -> ret { body }`
static ProgramNode* InF(std::vector<Node*> body, const std::vector<Decl>& params = {}) {
    return Prog({ Fn("f", params, nullptr, std::move(body)) });
}
static ProgramNode* InF(std::vector<Node*> body, const std::vector<Decl>& params, const Decl& ret) {
    return Prog({ Fn("f", params, ret, std::move(body)) });
}

// ---- harness ---------------------------------------------------------------
static int g_failed = 0, g_total = 0;

// expect.empty() -> program must be accepted; otherwise it must be rejected
// and the first error must contain `expect`.
static void check(const char* name, ProgramNode* p, const std::string& expect = "") {
    semantic::SemanticAnalyzer a;
    bool ok = a.analyze(p);
    bool pass = expect.empty() ? ok : (!ok && a.errors()[0].find(expect) != std::string::npos);
    ++g_total;
    std::cout << (pass ? "PASS  " : "FAIL  ") << name << "\n";
    if (!pass) {
        ++g_failed;
        std::cout << "      expected: " << (expect.empty() ? "no errors" : expect) << "\n";
        for (auto& e : a.errors()) std::cout << "      got:      " << e << "\n";
    }
    delete p;   // the analyzer does not own the tree
}

int main() {
    // ===== valid programs =====================================================
    check("empty main", Prog({ Fn("main", {}, nullptr, {}) }));

    check("scalar arithmetic + literal coercion", InF({
        Let(Sym(M::MUT, Sc::PUB, P::U32, "x"), Bin(Int("1"), Op::PLUS, Int("2"))),
        Assign(Id("x"), Bin(Id("x"), Op::MUL, Int("4"))) }));

    check("public -> secret flow is fine", InF({
        Assign(Id("s"), Id("p")) }, { Sym(M::MUT, Sc::SEC, P::U32, "s"), Sym(M::MUT, Sc::PUB, P::U32, "p") }));

    check("declassify sec -> pub", InF({
        Assign(Id("p"), new AEGISNode(AEGISOperator::DECLASSIFY, { Id("s") })) },
        { Sym(M::MUT, Sc::SEC, P::U32, "s"), Sym(M::MUT, Sc::PUB, P::U32, "p") }));

    check("secret-index read of 256-entry table", Prog({
        Let(Arr(M::CONST, Sc::PUB, P::U8, "T", 256), nullptr == nullptr ? new ArrayInitNode([]{ std::vector<Node*> v; for (int i = 0; i < 256; ++i) v.push_back(Int("1")); return v; }()) : nullptr),
        Fn("f", { Sym(M::MUT, Sc::SEC, P::U8, "k") }, Sym(M::MUT, Sc::SEC, P::U8, ""), { Ret(Idx("T", Id("k"))) }) }));

    check("public for loop + array write", InF({
        new ForLoopNode(Let(Sym(M::MUT, Sc::PUB, P::U32, "i"), Int("0")),
                        Bin(Id("i"), Op::LESS_THAN, Int("4")),
                        Assign(Id("i"), Bin(Id("i"), Op::PLUS, Int("1"))),
                        Blk({ Assign(Idx("a", Id("i")), Int("0")) })) },
        { Arr(M::MUT, Sc::SEC, P::U8, "a", 4) }));

    check("sequential loops may reuse the loop variable name", InF({
        new ForLoopNode(Let(Sym(M::MUT, Sc::PUB, P::U32, "i"), Int("0")), Bin(Id("i"), Op::LESS_THAN, Int("2")),
                        Assign(Id("i"), Bin(Id("i"), Op::PLUS, Int("1"))), Blk({})),
        new ForLoopNode(Let(Sym(M::MUT, Sc::PUB, P::U32, "i"), Int("0")), Bin(Id("i"), Op::LESS_THAN, Int("2")),
                        Assign(Id("i"), Bin(Id("i"), Op::PLUS, Int("1"))), Blk({})) }));

    check("array equality pub vs sec -> sec bool", InF({
        Let(Sym(M::MUT, Sc::SEC, P::BOOL, "m"), Bin(Id("a"), Op::EQUALS_TO, Id("b"))) },
        { Arr(M::MUT, Sc::PUB, P::U8, "a", 16), Arr(M::MUT, Sc::SEC, P::U8, "b", 16) }));

    check("ternary on secret condition", InF({
        Let(Sym(M::MUT, Sc::SEC, P::U32, "r"), new TernaryNode(Id("c"), Id("x"), Id("y"))) },
        { Sym(M::MUT, Sc::SEC, P::BOOL, "c"), Sym(M::MUT, Sc::SEC, P::U32, "x"), Sym(M::MUT, Sc::SEC, P::U32, "y") }));

    check("ternary of two literals (xtime style)", InF({
        Let(Sym(M::MUT, Sc::SEC, P::U8, "r"), new TernaryNode(Bin(Id("h"), Op::EQUALS_TO, Int("1")), Int("0x1b"), Int("0"))) },
        { Sym(M::MUT, Sc::SEC, P::U8, "h") }));

    check("rotl / ct_div with secret operands", InF({
        Let(Sym(M::MUT, Sc::SEC, P::U32, "r"), new AEGISNode(AEGISOperator::ROTL, { Id("x"), Int("7") })),
        Let(Sym(M::MUT, Sc::SEC, P::U32, "q"), new AEGISNode(AEGISOperator::CT_DIV, { Id("x"), Id("x") })) },
        { Sym(M::MUT, Sc::SEC, P::U32, "x") }));

    check("cast keeps secrecy", InF({
        Let(Sym(M::MUT, Sc::SEC, P::U32, "w"), new TypeCastNode(Id("b"), P::U32)) },
        { Sym(M::MUT, Sc::SEC, P::U8, "b") }));

    check("call before definition + valid args", Prog({
        Fn("main", {}, nullptr, { new FunctionCallNode("g", { Int("1") }) }),
        Fn("g", { Sym(M::MUT, Sc::PUB, P::U32, "n") }, nullptr, {}) }));

    check("return on both if/else branches", InF({
        new IfNode(Bin(Id("p"), Op::EQUALS_TO, Int("1")), Blk({ Ret(Int("1")) }), Blk({ Ret(Int("2")) })) },
        { Sym(M::MUT, Sc::PUB, P::U32, "p") }, Sym(M::MUT, Sc::PUB, P::U32, "")));

    // ===== must be rejected ===================================================
    check("if on secret", InF({ new IfNode(Bin(Id("k"), Op::EQUALS_TO, Int("1")), Blk({}), nullptr) },
        { Sym(M::MUT, Sc::SEC, P::U8, "k") }), "secret-dependent control flow");

    check("while on secret", InF({ new WhileLoopNode(Bin(Id("k"), Op::LESS_THAN, Int("9")), Blk({})) },
        { Sym(M::MUT, Sc::SEC, P::U8, "k") }), "secret-dependent control flow");

    check("for on secret condition", InF({
        new ForLoopNode(Let(Sym(M::MUT, Sc::PUB, P::U32, "i"), Int("0")), Bin(Id("i"), Op::LESS_THAN, Id("k")),
                        Assign(Id("i"), Bin(Id("i"), Op::PLUS, Int("1"))), Blk({})) },
        { Sym(M::MUT, Sc::SEC, P::U32, "k") }), "secret-dependent control flow");

    check("if condition not bool", InF({ new IfNode(Int("1"), Blk({}), nullptr) }), "must be of type bool");

    check("sec -> pub assignment", InF({ Assign(Id("p"), Id("k")) },
        { Sym(M::MUT, Sc::SEC, P::U8, "k"), Sym(M::MUT, Sc::PUB, P::U8, "p") }), "flow into a public");

    check("sec -> pub return", InF({ Ret(Id("k")) }, { Sym(M::MUT, Sc::SEC, P::U8, "k") }, Sym(M::MUT, Sc::PUB, P::U8, "")),
        "flow into a public");

    check("sec -> pub argument", Prog({
        Fn("g", { Sym(M::MUT, Sc::PUB, P::U8, "n") }, nullptr, {}),
        Fn("f", { Sym(M::MUT, Sc::SEC, P::U8, "k") }, nullptr, { new FunctionCallNode("g", { Id("k") }) }) }), "flow into a public");

    check("u32 + u64", InF({ Let(Sym(M::MUT, Sc::PUB, P::U64, "x"), Bin(Id("a"), Op::PLUS, Id("b"))) },
        { Sym(M::MUT, Sc::PUB, P::U32, "a"), Sym(M::MUT, Sc::PUB, P::U64, "b") }), "type mismatch");

    check("bool + int", InF({ Let(Sym(M::MUT, Sc::PUB, P::U8, "x"), Bin(Id("b"), Op::PLUS, Int("1"))) },
        { Sym(M::MUT, Sc::PUB, P::BOOL, "b") }), "expected an integer");

    check("secret division", InF({ Ret(Bin(Id("a"), Op::DIV, Int("3"))) },
        { Sym(M::MUT, Sc::SEC, P::U32, "a") }, Sym(M::MUT, Sc::SEC, P::U32, "")), "ct_div");

    check("secret shift amount", InF({ Ret(Bin(Id("a"), Op::BIT_SHIFT_LEFT, Id("n"))) },
        { Sym(M::MUT, Sc::SEC, P::U32, "a"), Sym(M::MUT, Sc::SEC, P::U32, "n") }, Sym(M::MUT, Sc::SEC, P::U32, "")),
        "must be public");

    check("secret rotation count", InF({ Ret(new AEGISNode(AEGISOperator::ROTL, { Id("a"), Id("n") })) },
        { Sym(M::MUT, Sc::SEC, P::U32, "a"), Sym(M::MUT, Sc::SEC, P::U32, "n") }, Sym(M::MUT, Sc::SEC, P::U32, "")),
        "must be public");

    check("secret index on write", InF({ Assign(Idx("t", Id("k")), Int("1")) },
        { Sym(M::MUT, Sc::SEC, P::U32, "k"), Arr(M::MUT, Sc::SEC, P::U8, "t", 4) }), "public index");

    check("secret index into table > 256", InF({ Let(Sym(M::MUT, Sc::SEC, P::U8, "v"), Idx("t", Id("k"))) },
        { Sym(M::MUT, Sc::SEC, P::U32, "k"), Arr(M::MUT, Sc::PUB, P::U8, "t", 257) }), "larger than 256");

    check("literal index out of bounds", InF({ Let(Sym(M::MUT, Sc::PUB, P::U8, "v"), Idx("t", Int("20"))) },
        { Arr(M::MUT, Sc::PUB, P::U8, "t", 16) }), "out of bounds");

    check("shadowing", InF({ Let(Sym(M::MUT, Sc::PUB, P::U32, "a"), Int("1")) },
        { Sym(M::MUT, Sc::PUB, P::U32, "a") }), "shadows");

    check("redeclaration in same scope", InF({
        Let(Sym(M::MUT, Sc::PUB, P::U32, "a"), Int("1")), Let(Sym(M::MUT, Sc::PUB, P::U32, "a"), Int("2")) }), "redeclaration");

    check("undeclared identifier", InF({ Assign(Id("nope"), Int("1")) }), "undeclared");

    check("scalar without initializer", InF({ Let(Sym(M::MUT, Sc::PUB, P::U32, "a"), nullptr) }), "must be initialized");

    check("wrong array initializer length", InF({
        Let(Arr(M::MUT, Sc::PUB, P::U8, "a", 4), new ArrayInitNode({ Int("1"), Int("2") })) }), "expected 4 elements");

    check("assign to const", InF({ Let(Sym(M::CONST, Sc::PUB, P::U32, "c"), Int("1")), Assign(Id("c"), Int("2")) }), "const");

    check("whole-array assignment", InF({ Assign(Id("a"), Id("b")) },
        { Arr(M::MUT, Sc::PUB, P::U8, "a", 4), Arr(M::MUT, Sc::PUB, P::U8, "b", 4) }), "whole-array");

    check("literal does not fit", InF({ Let(Sym(M::MUT, Sc::PUB, P::U8, "x"), Int("300")) }), "does not fit");

    check("global must be const", Prog({ Let(Sym(M::MUT, Sc::PUB, P::U32, "G"), Int("1")) }), "must be declared 'const'");

    check("global const from folded constants / bool literal", Prog({
        Let(Sym(M::CONST, Sc::PUB, P::U64, "BIG"), Bin(Int("1"), Op::BIT_SHIFT_LEFT, Int("40"))),
        Let(Sym(M::CONST, Sc::PUB, P::BOOL, "ON"), new BooleanNode(true)) }));

    check("global const initializer must be a compile-time constant", Prog({
        Let(Sym(M::CONST, Sc::PUB, P::U32, "A"), Int("5")),
        Let(Sym(M::CONST, Sc::PUB, P::U32, "B"), Bin(Id("A"), Op::PLUS, Int("1"))) }), "compile-time constant");

    check("wrong argument count", Prog({
        Fn("g", { Sym(M::MUT, Sc::PUB, P::U8, "n") }, nullptr, {}),
        Fn("f", {}, nullptr, { new FunctionCallNode("g", {}) }) }), "expects 1 argument");

    check("wrong argument type", Prog({
        Fn("g", { Sym(M::MUT, Sc::PUB, P::U8, "n") }, nullptr, {}),
        Fn("f", { Sym(M::MUT, Sc::PUB, P::U64, "w") }, nullptr, { new FunctionCallNode("g", { Id("w") }) }) }), "type mismatch");

    check("array label invariance", Prog({
        Fn("g", { Arr(M::MUT, Sc::SEC, P::U8, "a", 4) }, nullptr, {}),
        Fn("f", { Arr(M::MUT, Sc::PUB, P::U8, "p", 4) }, nullptr, { new FunctionCallNode("g", { Id("p") }) }) }), "invariant");

    check("undefined function", InF({ new FunctionCallNode("nope", {}) }), "undefined function");

    check("declassify keeps const-ness of arrays", Prog({
        Let(Arr(M::CONST, Sc::SEC, P::U8, "K", 2), new ArrayInitNode({ Int("1"), Int("2") })),
        Fn("w", { Arr(M::MUT, Sc::PUB, P::U8, "b", 2) }, nullptr, {}),
        Fn("f", {}, nullptr, { new FunctionCallNode("w", { new AEGISNode(AEGISOperator::DECLASSIFY, { Id("K") }) }) }) }),
        "const array cannot be passed");

    check("declassified const array may go to a const parameter", Prog({
        Let(Arr(M::CONST, Sc::SEC, P::U8, "K", 2), new ArrayInitNode({ Int("1"), Int("2") })),
        Fn("r", { Arr(M::CONST, Sc::PUB, P::U8, "b", 2) }, nullptr, {}),
        Fn("f", {}, nullptr, { new FunctionCallNode("r", { new AEGISNode(AEGISOperator::DECLASSIFY, { Id("K") }) }) }) }));

    check("missing return on one branch", InF({
        new IfNode(Bin(Id("p"), Op::EQUALS_TO, Int("1")), Blk({ Ret(Int("1")) }), nullptr) },
        { Sym(M::MUT, Sc::PUB, P::U32, "p") }, Sym(M::MUT, Sc::PUB, P::U32, "")), "not all control paths");

    check("return value in void function", InF({ Ret(Int("1")) }), "no return type");

    check("duplicate function", Prog({ Fn("f", {}, nullptr, {}), Fn("f", {}, nullptr, {}) }), "more than once");

    check("aegis_ prefix is reserved for the runtime", Prog({ Fn("aegis_print_u32", {}, nullptr, {}) }), "reserved");

    check("cast int -> bool", InF({ Let(Sym(M::MUT, Sc::PUB, P::BOOL, "b"), new TypeCastNode(Id("x"), P::BOOL)) },
        { Sym(M::MUT, Sc::PUB, P::U8, "x") }), "cannot cast");

    // ===== error recovery: two broken functions -> two errors ================
    {
        semantic::SemanticAnalyzer a;
        ProgramNode* p = Prog({
            Fn("f1", { Sym(M::MUT, Sc::SEC, P::U8, "k") }, nullptr, { new IfNode(Id("k"), Blk({}), nullptr) }),
            Fn("f2", {}, nullptr, { Assign(Id("zz"), Int("1")) }) });
        bool ok = a.analyze(p);
        delete p;
        ++g_total;
        bool pass = !ok && a.errors().size() == 2;
        std::cout << (pass ? "PASS  " : "FAIL  ") << "collects one error per broken function\n";
        if (!pass) ++g_failed;
    }

    std::cout << "\n" << (g_total - g_failed) << "/" << g_total << " tests passed\n";
    return g_failed == 0 ? 0 : 1;
}