%skeleton "lalr1.cc"
%require "3.2"
%defines "parser.tab.hpp"
%define api.token.constructor
%define api.value.type variant
%define parse.assert
%locations

%param { yy::location* yylloc }

%code requires {
    #include <string>
    #include <iostream>
}

%code {
    #include "parser.tab.hpp"
    yy::parser::symbol_type yylex(yy::location* yylloc);
}


%token SEC PUB
%token LET
%token CONST
%token FN
%token RETURN

%token BOOL U8 U16 U32 U64 U128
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
/* %token READ READ_HEX
%token PRINT PRINT_HEX */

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
%right UNARY_OPERATOR




%%

program
    : declarations
    | program declarations
    ;


declarations
    : global_const_declaration
    | function_definition
    ;


global_const_declaration
    : assign_statement SEMICOLON
    ;


secrecy
    : SEC
    | PUB
    ;


function_definition
    : FN IDENTIFIER PARENTHESIS_OPEN argument_list PARENTHESIS_CLOSE FN_ARROW return_type CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE
    | FN IDENTIFIER PARENTHESIS_OPEN argument_list PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE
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
    : U8
    | U16
    | U32
    | U64
    | U128
    ;


evaluatable_expr
    : raw_int
    | IDENTIFIER
    | evaluatable_expr AS int_type
    | function_call
    | ternary
    | array_access
    | PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE
    // operators
    | evaluatable_expr PLUS evaluatable_expr
    | evaluatable_expr MINUS evaluatable_expr
    | evaluatable_expr MUL evaluatable_expr
    | evaluatable_expr DIV evaluatable_expr
    | evaluatable_expr MODULO evaluatable_expr
    // bitwise
    | evaluatable_expr BIT_AND evaluatable_expr
    | evaluatable_expr BIT_OR evaluatable_expr
    | BIT_NOT evaluatable_expr %prec UNARY_OPERATOR
    | evaluatable_expr BIT_XOR evaluatable_expr
    | evaluatable_expr BIT_SHIFT_LEFT evaluatable_expr
    | evaluatable_expr BIT_SHIFT_RIGHT evaluatable_expr
    // comparisions
    | evaluatable_expr GREATER_THAN evaluatable_expr
    | evaluatable_expr GREATER_THAN_EQUALS_TO evaluatable_expr
    | evaluatable_expr LESS_THAN evaluatable_expr
    | evaluatable_expr LESS_THAN_EQUALS_TO evaluatable_expr
    | evaluatable_expr EQUALS_TO evaluatable_expr
    | evaluatable_expr NOT_EQUALS_TO evaluatable_expr
    // boolean operators
    | evaluatable_expr LOGICAL_AND evaluatable_expr
    | LOGICAL_NOT evaluatable_expr %prec UNARY_OPERATOR
    | evaluatable_expr LOGICAL_OR evaluatable_expr
    // compiler functions
    | const_time_eval_ops
    ;


raw_int
    : INTEGER_STRING
    | HEX_STRING
    ;


const_time_eval_ops
    : DECLASSIFY PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE
    | LEN PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE
    | ROTR PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE
    | ROTL PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE
    | CT_MUL PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE
    | CT_DIV PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE
    | CT_REM PARENTHESIS_OPEN evaluatable_expr COMMA evaluatable_expr PARENTHESIS_CLOSE
    // no zeroize, it doesn't return. it's in modify_statement
    ;


ternary
    : evaluatable_expr TERNARY_QUESTION evaluatable_expr TERNARY_COLON evaluatable_expr
    ;


array_access
    : IDENTIFIER SQUARE_BRACKET_OPEN evaluatable_expr SQUARE_BRACKET_CLOSE
    ;


array_type_int
    : int_type SQUARE_BRACKET_OPEN raw_int SQUARE_BRACKET_CLOSE
    // fixme: do we allow const ints in array declarations? @language
    // | int_type SQUARE_BRACKET_OPEN IDENTIFIER SQUARE_BRACKET_CLOSE IDENTIFIER
    ;


array_init_int
    : SQUARE_BRACKET_OPEN array_init_int_helper SQUARE_BRACKET_CLOSE
    ;
array_init_int_helper
    : raw_int
    | raw_int COMMA array_init_int_helper
    | %empty
    ;


function_call
    : IDENTIFIER PARENTHESIS_OPEN fn_call_list PARENTHESIS_CLOSE
    ;


fn_call_list
    : %empty
    | evaluatable_expr
    | evaluatable_expr COMMA fn_call_list
    ;


argument_list
    : argument_declaration
    | argument_declaration COMMA argument_list
    | %empty
    ;


argument_declaration
    : secrecy int_type IDENTIFIER
    | secrecy BOOL IDENTIFIER
    | secrecy array_type_int IDENTIFIER
    ;


return_type
    : secrecy int_type
    | secrecy array_type_int
    | secrecy BOOL
    ;


statement_list
    : %empty
    | statement_list statement
    ;


statement
    : assign_statement SEMICOLON
    | modify_statement SEMICOLON
    | iteration_statement
    | selection_statement
    | evaluatable_expr SEMICOLON
    | return_statement SEMICOLON
    ;


modifiability
    : LET
    | CONST
    ;


// @langauge is modifiability allowed here? if it is, change function argument signature
assign_statement
    : modifiability secrecy int_type IDENTIFIER ASSIGN evaluatable_expr
    | modifiability secrecy array_type_int IDENTIFIER
    | modifiability secrecy array_type_int IDENTIFIER ASSIGN array_init_int
    | modifiability secrecy BOOL IDENTIFIER ASSIGN evaluatable_expr
    ;


modify_statement
    : IDENTIFIER ASSIGN evaluatable_expr
    | array_access ASSIGN evaluatable_expr
    | ZEROIZE PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE
    ;


iteration_statement
    : FOR PARENTHESIS_OPEN for_control PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE
    | WHILE PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE
    ;


for_control
    : for_assign_statement SEMICOLON for_evaluatable_expr SEMICOLON for_modify_statement
    ;

for_assign_statement
    : %empty    // can this be empty @language
    | assign_statement
    ;

for_evaluatable_expr
    : evaluatable_expr
    // cannot be empty because no break/return, @language, correct?
    ;

for_modify_statement
    : %empty    // can this be empty @language
    | modify_statement
    ;


selection_statement
    :  compulsory_if optional_else
    ;

compulsory_if
    : IF PARENTHESIS_OPEN evaluatable_expr PARENTHESIS_CLOSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE
    ;

optional_else
    : %empty
    | ELSE CURLY_BRACKET_OPEN statement_list CURLY_BRACKET_CLOSE
    ;


return_statement
    : RETURN evaluatable_expr
    | RETURN
    ;

%%


void yy::parser::error(const location_type& loc, const std::string& msg) {
    std::cout << "Parser error. Try to fix parser rules." << std::endl;
}