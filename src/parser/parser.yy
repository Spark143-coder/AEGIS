%skeleton "lalr1.cc"
%require "3.2"
%defines "parser.tab.hpp"
%define api.token.constructor
%define api.value.type variant
%define parse.assert
%locations

%param { yy::location* yylloc }

%code requires {
    #include <cstddef>
    #include <stdexcept>
    #include <string>
    #include <vector>
    #include <iostream>
    #include "ast/node.hpp"

    // Helper struct for array declarations
    struct ArrayTypeData {
        ast::PrimitiveType type;
        std::size_t size;
    };

    // global variable to hold the final tree
    // TODO : set the variable to nullptr in main.cpp
    extern ast::ProgramNode* global_ast_root;

    // Must be in %code requires so parser.tab.hpp exports it to main.cpp
    extern bool has_error;
}

%code {
    #include "parser.tab.hpp"
    yy::parser::symbol_type yylex(yy::location* yylloc);
    bool has_error = false;
}


%token SEC PUB
%token LET
%token CONST
%token FN
%token RETURN

%token BOOL U8 U16 U32 U64 U128
%token BOOL_TRUE BOOL_FALSE
%token AS

%token IF ELSE
%token WHILE
%token FOR
%token TERNARY_QUESTION TERNARY_COLON

%token DECLASSIFY
%token LEN
%token ROTL
%token ROTR
%token CT_DIV CT_MUL CT_REM
%token ZEROIZE
%token READ READ_HEX
%token PRINT PRINT_HEX

%token PLUS MINUS MUL DIV MODULO
%token BIT_AND BIT_OR BIT_NOT BIT_XOR BIT_SHIFT_LEFT BIT_SHIFT_RIGHT

%token GREATER_THAN GREATER_THAN_EQUALS_TO
%token LESS_THAN LESS_THAN_EQUALS_TO
%token EQUALS_TO NOT_EQUALS_TO

%token LOGICAL_AND LOGICAL_OR LOGICAL_NOT

%token SEMICOLON
%token ASSIGN
%token FN_ARROW
%token COMMA

%token CURLY_BRACKET_OPEN CURLY_BRACKET_CLOSE
%token PARENTHESIS_OPEN PARENTHESIS_CLOSE
%token SQUARE_BRACKET_OPEN SQUARE_BRACKET_CLOSE

%token <std::string> INTEGER_STRING
%token <std::string> HEX_STRING
%token <std::string> IDENTIFIER

// AST Node Types
%type <ast::Node*> evaluatable_expr
%type <ast::Node*> raw_int
%type <ast::PrimitiveType> int_type array_elem_type
%type <ast::Node*> ternary array_access const_time_eval_ops function_call
%type <std::vector<ast::Node*>> fn_call_list fn_call_list_nonempty
%type <ast::Node*> statement assign_statement modify_statement return_statement iteration_statement selection_statement
%type <std::vector<ast::Node*>> statement_list
%type <ast::BlockNode*> optional_else
%type <ast::Mutability> modifiability
%type <ast::Secrecy> secrecy
%type <ast::Node*>  for_assign_statement for_evaluatable_expr for_modify_statement
%type <std::vector<ast::ArgumentNode*>> argument_list argument_list_nonempty
%type <ast::ArgumentNode*> argument_declaration
%type <ast::ReturnTypeNode*> return_type
%type <ArrayTypeData> array_type_int
%type <ast::Node*> array_init_int
%type <std::vector<ast::Node*>> array_init_int_helper
%type <ast::Node*> declarations global_const_declaration function_definition
%type <std::vector<ast::Node*>> declarations_list

// Only delete pointers if the parser is in error mode!
%destructor { if (has_error) delete $$; } <ast::Node*> <ast::ArgumentNode*> <ast::ReturnTypeNode*> <ast::BlockNode*>
%destructor { if (has_error) { for(auto n : $$) delete n; } } <std::vector<ast::Node*>> <std::vector<ast::ArgumentNode*>>


// PRECEDENCE:
// fixme: recheck all precedence rules @language

// fuck a = b = c type statements (we write this rule in modify_statement, so this rule is useless)
/* %nonassoc ASSIGN */

// ternary
%right TERNARY_QUESTION TERNARY_COLON

// logical operators
%left LOGICAL_OR
%left LOGICAL_AND

// bitwise operators
%left BIT_OR
%left BIT_XOR
%left BIT_AND

// comparision operators (not allowed: a == b == c)
%nonassoc EQUALS_TO NOT_EQUALS_TO
%nonassoc GREATER_THAN GREATER_THAN_EQUALS_TO LESS_THAN LESS_THAN_EQUALS_TO

// bitwise shift
%left BIT_SHIFT_LEFT BIT_SHIFT_RIGHT

// arithmetic operators
%left PLUS MINUS
%left MUL DIV MODULO

// type casting
%precedence AS

// unary (logical not and bitwise not): highest preference
%precedence UNARY_OPERATOR




%%

program
    : declarations_list {global_ast_root = new ast::ProgramNode($1);}
    ;
    // | program declarations  {
    //     $$ = $1;
    //     $$.push_back($2);
        
    //     // Overwrite the root with the latest vector
    //     delete global_ast_root;
    //     global_ast_root = new ast::ProgramNode($$);
    // }
    // ;

declarations_list
    : declarations {$$ = std::vector<ast::Node*>{$1};}
    | declarations_list declarations {$$ = $1;$$.push_back($2);}
    ;

declarations
    : global_const_declaration  {$$ = $1;}
    | function_definition   {$$ = $1;}
    ;


global_const_declaration
    : assign_statement SEMICOLON    {$$ = $1;}
    ;


secrecy
    : SEC   {$$ = ast::Secrecy::SEC;}
    | PUB   {$$ = ast::Secrecy::PUB;}
    ;


function_definition
    : FN IDENTIFIER PARENTHESIS_OPEN argument_list PARENTHESIS_CLOSE FN_ARROW return_type CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE {
        ast::BlockNode* body = new ast::BlockNode($9);
        $$ = new ast::FunctionNode($2,$4,$7,body);
    }
    | FN IDENTIFIER PARENTHESIS_OPEN argument_list PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE{
        ast::BlockNode* body = new ast::BlockNode($7);
        $$ = new ast::FunctionNode($2,$4,nullptr,body);
    }
    // fixeme: do we allow this? function declaration. linker?? @language
    // | FN IDENTIFIER PARENTHESIS_OPEN argument_list PARENTHESIS_CLOSE FN_ARROW return_type SEMICOLON
    ;


// global_declaration
//     : int_type IDENTIFIER ASSIGN evaluatable_expr
//     | array_type_int IDENTIFIER // fixme: who's going to use an array of all 0s? @language
//     | array_type_int IDENTIFIER ASSIGN array_init_int
//     // fixme: assuming bools should also be assigned while initializing. @language
//     // | BOOL IDENTIFIER
//     | BOOL IDENTIFIER ASSIGN evaluatable_expr
//     // fixme: no bool arrays? :(    @language -> should change stuff in other places too if accepted
//     ;


int_type
    : U8    {$$ = ast::PrimitiveType::U8;}
    | U16   {$$ = ast::PrimitiveType::U16;}
    | U32   {$$ = ast::PrimitiveType::U32;}
    | U64   {$$ = ast::PrimitiveType::U64;}
    | U128  {$$ = ast::PrimitiveType::U128;}
    ;


evaluatable_expr
    : raw_int   {$$ = $1;}
    | BOOL_TRUE     {$$ = new ast::BooleanNode(true);}
    | BOOL_FALSE    {$$ = new ast::BooleanNode(false);}
    | IDENTIFIER    {$$ = new ast::IdentifierNode($1);}
    | evaluatable_expr AS int_type  {$$ = new ast::TypeCastNode($1,$3);}
    | function_call {$$ = $1;}
    | ternary       {$$ = $1;}
    | array_access  {$$ = $1;}
    | PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE   {$$ = $2;}
    // operators
    | evaluatable_expr PLUS evaluatable_expr    {$$ = new ast::BinaryOperationNode($1,ast::Operator::PLUS,$3);}
    | evaluatable_expr MINUS evaluatable_expr   {$$ = new ast::BinaryOperationNode($1,ast::Operator::MINUS,$3);}
    | evaluatable_expr MUL evaluatable_expr     {$$ = new ast::BinaryOperationNode($1,ast::Operator::MUL,$3);}
    | evaluatable_expr DIV evaluatable_expr     {$$ = new ast::BinaryOperationNode($1,ast::Operator::DIV,$3);}
    | evaluatable_expr MODULO evaluatable_expr  {$$ = new ast::BinaryOperationNode($1,ast::Operator::MODULO,$3);}
    // bitwise
    | evaluatable_expr BIT_AND evaluatable_expr     {$$ = new ast::BinaryOperationNode($1,ast::Operator::BIT_AND,$3);}
    | evaluatable_expr BIT_OR evaluatable_expr      {$$ = new ast::BinaryOperationNode($1,ast::Operator::BIT_OR,$3);}
    | BIT_NOT evaluatable_expr %prec UNARY_OPERATOR {$$ = new ast::UnaryOperationNode(ast::UnaryOperator::BIT_NOT,$2);}
    | evaluatable_expr BIT_XOR evaluatable_expr         {$$ = new ast::BinaryOperationNode($1,ast::Operator::BIT_XOR,$3);}
    | evaluatable_expr BIT_SHIFT_LEFT evaluatable_expr  {$$ = new ast::BinaryOperationNode($1,ast::Operator::BIT_SHIFT_LEFT,$3);}
    | evaluatable_expr BIT_SHIFT_RIGHT evaluatable_expr {$$ = new ast::BinaryOperationNode($1,ast::Operator::BIT_SHIFT_RIGHT,$3);}
    // comparisions
    | evaluatable_expr GREATER_THAN evaluatable_expr            {$$ = new ast::BinaryOperationNode($1,ast::Operator::GREATER_THAN,$3);}
    | evaluatable_expr GREATER_THAN_EQUALS_TO evaluatable_expr  {$$ = new ast::BinaryOperationNode($1,ast::Operator::GREATER_THAN_EQUALS_TO,$3);}
    | evaluatable_expr LESS_THAN evaluatable_expr               {$$ = new ast::BinaryOperationNode($1,ast::Operator::LESS_THAN,$3);}
    | evaluatable_expr LESS_THAN_EQUALS_TO evaluatable_expr     {$$ = new ast::BinaryOperationNode($1,ast::Operator::LESS_THAN_EQUALS_TO,$3);}
    | evaluatable_expr EQUALS_TO evaluatable_expr               {$$ = new ast::BinaryOperationNode($1,ast::Operator::EQUALS_TO,$3);}
    | evaluatable_expr NOT_EQUALS_TO evaluatable_expr           {$$ = new ast::BinaryOperationNode($1,ast::Operator::NOT_EQUALS_TO,$3);}
    // boolean operators
    | evaluatable_expr LOGICAL_AND evaluatable_expr             {$$ = new ast::BinaryOperationNode($1,ast::Operator::LOGICAL_AND,$3);}
    | LOGICAL_NOT evaluatable_expr %prec UNARY_OPERATOR         {$$ = new ast::UnaryOperationNode(ast::UnaryOperator::LOGICAL_NOT,$2);}
    | evaluatable_expr LOGICAL_OR evaluatable_expr              {$$ = new ast::BinaryOperationNode($1,ast::Operator::LOGICAL_OR,$3);}
    // compiler functions
    | const_time_eval_ops                                       {$$ = $1;}
    ;


raw_int
    : INTEGER_STRING {$$ = new ast::IntegerNode($1);}
    | HEX_STRING     {$$ = new ast::IntegerNode($1);}
    ;


const_time_eval_ops
    : DECLASSIFY PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE    {std::vector<ast::Node*> args = {$3};$$ = new ast::AEGISNode(ast::AEGISOperator::DECLASSIFY,args);}
    | LEN PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE           {std::vector<ast::Node*> args = {$3};$$ = new ast::AEGISNode(ast::AEGISOperator::LEN,args);}
    | ROTR PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE   {std::vector<ast::Node*> args = {$3,$5};$$ = new ast::AEGISNode(ast::AEGISOperator::ROTR,args);}
    | ROTL PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE   {std::vector<ast::Node*> args = {$3,$5};$$ = new ast::AEGISNode(ast::AEGISOperator::ROTL,args);}
    | CT_MUL PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE {std::vector<ast::Node*> args = {$3,$5};$$ = new ast::AEGISNode(ast::AEGISOperator::CT_MUL,args);}
    | CT_DIV PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE {std::vector<ast::Node*> args = {$3,$5};$$ = new ast::AEGISNode(ast::AEGISOperator::CT_DIV,args);}
    | CT_REM PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE {std::vector<ast::Node*> args = {$3,$5};$$ = new ast::AEGISNode(ast::AEGISOperator::CT_REM,args);}
    // no zeroize, it doesn't return. it's in modify_statement
    ;


ternary
    : evaluatable_expr TERNARY_QUESTION evaluatable_expr TERNARY_COLON evaluatable_expr {$$ = new ast::TernaryNode($1,$3,$5);}
    ;


array_access
    : IDENTIFIER SQUARE_BRACKET_OPEN evaluatable_expr SQUARE_BRACKET_CLOSE  {$$ = new ast::ArrayAccessNode($1,$3);}
    ;


// Array element types: any primitive type, including bool (spec 1.3: T[N] for a primitive T)
array_elem_type
    : int_type  {$$ = $1;}
    | BOOL      {$$ = ast::PrimitiveType::BOOL;}
    ;

array_type_int
    : array_elem_type SQUARE_BRACKET_OPEN raw_int SQUARE_BRACKET_CLOSE {
        ast::IntegerNode* size_node = static_cast<ast::IntegerNode*>($3);
        std::size_t arr_size = 0;

        // Parse sizes as decimal by default, or hexadecimal if prefixed with 0x.
        // Avoid base-0 parsing, which treats leading zeros as octal.
        const std::string& raw_size = size_node->get_value();
        const bool is_hex = raw_size.size() > 2 && raw_size[0] == '0'
                            && (raw_size[1] == 'x' || raw_size[1] == 'X');

        try{
            arr_size = std::stoull(raw_size, nullptr, is_hex ? 16 : 10);
        }
        catch(const std::out_of_range&){
            error(@3, "Array size is too large");
            delete size_node;
            $3 = nullptr;
            YYERROR;
        }

        const std::size_t max_array_bytes = (std::size_t(1) << 63) - 1;
        if (arr_size > max_array_bytes / ast::byte_width($1)){
            error(@3, "Array size is too large: total size must not exceed 2^63-1 bytes");
            delete size_node;
            $3 = nullptr;
            YYERROR;
        }

        delete size_node;
        $$ = {$1, arr_size};
    }
    // fixme: do we allow const ints in array declarations? @language
    // | int_type SQUARE_BRACKET_OPEN IDENTIFIER SQUARE_BRACKET_CLOSE IDENTIFIER
    ;


array_init_int
    : SQUARE_BRACKET_OPEN array_init_int_helper SQUARE_BRACKET_CLOSE {
        $$ = new ast::ArrayInitNode($2);
    }
    ;
// spec 2.2: `let` arrays take `[ <expr>, ... ]`; the semantic analyzer restricts
// global const arrays to compile-time constants
array_init_int_helper
    : evaluatable_expr   {$$ = std::vector<ast::Node*>{$1};}
    | array_init_int_helper COMMA evaluatable_expr   {$$ = $1; $$.push_back($3);}
    ;


function_call
    : IDENTIFIER PARENTHESIS_OPEN fn_call_list PARENTHESIS_CLOSE {$$ = new ast::FunctionCallNode($1,$3);}
    | READ PARENTHESIS_OPEN fn_call_list PARENTHESIS_CLOSE       {$$ = new ast::FunctionCallNode("read",$3);}
    | READ_HEX PARENTHESIS_OPEN fn_call_list PARENTHESIS_CLOSE   {$$ = new ast::FunctionCallNode("read_hex",$3);}
    | PRINT PARENTHESIS_OPEN fn_call_list PARENTHESIS_CLOSE      {$$ = new ast::FunctionCallNode("print",$3);}
    | PRINT_HEX PARENTHESIS_OPEN fn_call_list PARENTHESIS_CLOSE  {$$ = new ast::FunctionCallNode("print_hex",$3);}
    ;


fn_call_list
    : %empty    {$$ = std::vector<ast::Node*>();}
    | fn_call_list_nonempty {$$ = $1;}
    ;

fn_call_list_nonempty
    : evaluatable_expr  {$$ = std::vector<ast::Node*> {$1};}
    | fn_call_list_nonempty COMMA evaluatable_expr  {$$ = $1; $$.push_back($3);}
    ;


argument_list
    : %empty    {$$ = std::vector<ast::ArgumentNode*>();}
    | argument_list_nonempty    {$$ = $1;}
    ;

argument_list_nonempty
    : argument_declaration  {$$ = std::vector<ast::ArgumentNode*> {$1};}
    | argument_list_nonempty COMMA argument_declaration {$$ = $1; $$.push_back($3);}
    ;


argument_declaration
    : secrecy int_type IDENTIFIER   {$$ = new ast::ArgumentNode($1,$2,ast::SymbolType::VARIABLE,$3,0,false);}
    | secrecy BOOL IDENTIFIER       {$$ = new ast::ArgumentNode($1,ast::PrimitiveType::BOOL,ast::SymbolType::VARIABLE,$3,0,false);}
    | secrecy array_type_int IDENTIFIER {$$ = new ast::ArgumentNode($1,$2.type,ast::SymbolType::ARRAY,$3,$2.size,false);}
    | CONST secrecy array_type_int IDENTIFIER {$$ = new ast::ArgumentNode($2,$3.type,ast::SymbolType::ARRAY,$4,$3.size,true); }
    ;


return_type
    : secrecy int_type  {$$ = new ast::ReturnTypeNode($1,$2,ast::SymbolType::VARIABLE,0);}
    // arrays cannot be returned: they are passed by reference
    | secrecy BOOL      {$$ = new ast::ReturnTypeNode($1,ast::PrimitiveType::BOOL,ast::SymbolType::VARIABLE,0);}
    ;


statement_list
    : %empty    {$$ = std::vector<ast::Node*>();}
    | statement_list statement  {$$ = $1;$$.push_back($2);}
    ;


statement
    : assign_statement SEMICOLON    {$$ = $1;}
    | modify_statement SEMICOLON    {$$ = $1;}
    | iteration_statement           {$$ = $1;}
    | selection_statement           {$$ = $1;}
    | evaluatable_expr SEMICOLON    {$$ = $1;}
    | return_statement SEMICOLON    {$$ = $1;}
    ;


modifiability
    : LET   {$$ = ast::Mutability::MUT;}
    | CONST {$$ = ast::Mutability::CONST;}
    ;


// @langauge is modifiability allowed here? if it is, change function argument signature
assign_statement
    : modifiability secrecy int_type IDENTIFIER ASSIGN evaluatable_expr     {
        ast::SymbolNode* sym = new ast::SymbolNode($1,$2,$3,ast::SymbolType::VARIABLE,$4,0);
        $$ = new ast::VariableNode(sym,$6);
    }
    | modifiability secrecy array_type_int IDENTIFIER {
        ast::SymbolNode* sym = new ast::SymbolNode($1,$2,$3.type,ast::SymbolType::ARRAY,$4,$3.size);
        $$ = new ast::VariableNode(sym, nullptr);
    }
    | modifiability secrecy array_type_int IDENTIFIER ASSIGN array_init_int{
        ast::SymbolNode* sym = new ast::SymbolNode($1,$2,$3.type,ast::SymbolType::ARRAY,$4,$3.size);
        $$ = new ast::VariableNode(sym, $6);
    }
    | modifiability secrecy BOOL IDENTIFIER ASSIGN evaluatable_expr {
        ast::SymbolNode* sym = new ast::SymbolNode($1,$2,ast::PrimitiveType::BOOL,ast::SymbolType::VARIABLE,$4,0);
        $$ = new ast::VariableNode(sym, $6);
    }
    ;


modify_statement
    : IDENTIFIER ASSIGN evaluatable_expr    {ast::Node* target = new ast::IdentifierNode($1);$$ = new ast::AssignmentNode(target,$3);}
    | array_access ASSIGN evaluatable_expr  {$$ = new ast::AssignmentNode($1,$3);}
    | ZEROIZE PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE   {$$ = new ast::ZeroizeNode($3);}
    ;


iteration_statement
    : FOR PARENTHESIS_OPEN for_assign_statement SEMICOLON for_evaluatable_expr SEMICOLON for_modify_statement PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE {
        ast::BlockNode* body = new ast::BlockNode($10);
        $$ = new ast::ForLoopNode($3, $5, $7, body);
    }
    | WHILE PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE   {ast::BlockNode* body = new ast::BlockNode($6);$$ = new ast::WhileLoopNode($3,body);}
    ;

// just added it directly to above rule
// for_control
//     : for_assign_statement SEMICOLON for_evaluatable_expr SEMICOLON for_modify_statement
//     ;

for_assign_statement
    : %empty    {$$ = nullptr;} // can this be empty @language
    | assign_statement {$$ = $1;}
    | modify_statement {$$ = $1;}   // spec 2.4: the init clause "declares or initializes" the counter
    ;

for_evaluatable_expr
    : evaluatable_expr  {$$ = $1;}
    // cannot be empty because no break/return, @language, correct?
    ;

for_modify_statement
    : %empty    {$$ = nullptr;} // can this be empty @language
    | modify_statement  {$$ = $1;}
    ;


selection_statement
    :  IF PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE optional_else {
        ast::BlockNode* if_body = new ast::BlockNode($6);
        $$ = new ast::IfNode($3,if_body,$8);
    }
    ;

// compulsory_if
//     : IF PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE
//     ;

optional_else
    : %empty    {$$ = nullptr;}
    | ELSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE    {$$ = new ast::BlockNode($3);}
    ;


return_statement
    : RETURN evaluatable_expr   {$$ = new ast::ReturnNode($2);}
    | RETURN                    {$$ = new ast::ReturnNode(nullptr);}
    ;

%%


void yy::parser::error(const location_type& loc, const std::string& msg) {
    has_error = true;
    std::cerr << "Syntax error at line " << loc.begin.line << ": " << msg << std::endl;
}