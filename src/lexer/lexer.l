%{
#include "parser.tab.hpp" 
#include <string>
#include <spdlog/spdlog.h>
#include "spdlog/sinks/basic_file_sink.h"

auto file_sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>("lexer.log", true);
auto logger = []() {
    auto l = std::make_shared<spdlog::logger>("lexer", file_sink);
    l->set_pattern("[%n] [%l] %v");
    return l;
}();

#define YY_DECL yy::parser::symbol_type yylex(yy::location* yylloc)

#define YY_USER_ACTION \
    yylloc->step(); \
    yylloc->columns(yyleng); \
    if (yytext[0] != ' ' && yytext[0] != '\t' && yytext[0] != '\r' && yytext[0] != '\n') { \
        logger->info("[Lexer] Line {}:{}-{}: '{}'", \
                      yylloc->begin.line, yylloc->begin.column, yylloc->end.column, yytext); \
    }
%}

%option noyywrap
%option nounput
%option noinput
%x C_COMMENT

/*
todo: insert later
"read"                          { return yy::parser::make_READ(*yylloc); }
"read_hex"                      { return yy::parser::make_READ_HEX(*yylloc); }
"print"                         { return yy::parser::make_PRINT(*yylloc); }
"print_hex"                     { return yy::parser::make_PRINT_HEX(*yylloc); }
*/


%%

[ \t\r]+                        { /* whitespaces (\r so CRLF files lex) */ }
\n                              { yylloc->lines(yyleng); }
"//".*                          { /* single line comments */ }

"/*"                            { BEGIN(C_COMMENT); }
<C_COMMENT>"*/"                 { BEGIN(INITIAL); }
<C_COMMENT>\n                   { yylloc->lines(1); }
<C_COMMENT>.                    { /* comment */ }
<C_COMMENT><<EOF>>              { 
                                  logger->error("Unterminated block comment at line {}", yylloc->begin.line); 
                                  throw yy::parser::syntax_error(*yylloc, "Unterminated block comment");
                                }

"sec"                           { return yy::parser::make_SEC(*yylloc); }
"pub"                           { return yy::parser::make_PUB(*yylloc); }
"let"                           { return yy::parser::make_LET(*yylloc); }
"const"                         { return yy::parser::make_CONST(*yylloc); }
"fn"                            { return yy::parser::make_FN(*yylloc); }
"return"                        { return yy::parser::make_RETURN(*yylloc); }

"bool"                          { return yy::parser::make_BOOL(*yylloc); }
"u8"                            { return yy::parser::make_U8(*yylloc); }
"char"                          { return yy::parser::make_U8(*yylloc); }
"u16"                           { return yy::parser::make_U16(*yylloc); }
"u32"                           { return yy::parser::make_U32(*yylloc); }
"u64"                           { return yy::parser::make_U64(*yylloc); }
"u128"                          { return yy::parser::make_U128(*yylloc); }
"as"                            { return yy::parser::make_AS(*yylloc); }

"if"                            { return yy::parser::make_IF(*yylloc); }
"else"                          { return yy::parser::make_ELSE(*yylloc); }
"while"                         { return yy::parser::make_WHILE(*yylloc); }
"for"                           { return yy::parser::make_FOR(*yylloc); }
"true"                          { return yy::parser::make_BOOL_TRUE(*yylloc); }
"false"                         { return yy::parser::make_BOOL_FALSE(*yylloc); }
"?"                             { return yy::parser::make_TERNARY_QUESTION(*yylloc); }
":"                             { return yy::parser::make_TERNARY_COLON(*yylloc); }

"declassify"                    { return yy::parser::make_DECLASSIFY(*yylloc); }
"len"                           { return yy::parser::make_LEN(*yylloc); }
"rotl"                          { return yy::parser::make_ROTL(*yylloc); }
"rotr"                          { return yy::parser::make_ROTR(*yylloc); }
"ct_div"                        { return yy::parser::make_CT_DIV(*yylloc); }
"ct_mul"                        { return yy::parser::make_CT_MUL(*yylloc); }
"ct_rem"                        { return yy::parser::make_CT_REM(*yylloc); }
"zeroize"                       { return yy::parser::make_ZEROIZE(*yylloc); }

"+"                             { return yy::parser::make_PLUS(*yylloc); }
"-"                             { return yy::parser::make_MINUS(*yylloc); }
"*"                             { return yy::parser::make_MUL(*yylloc); }
"/"                             { return yy::parser::make_DIV(*yylloc); }
"%"                             { return yy::parser::make_MODULO(*yylloc); }
"&"                             { return yy::parser::make_BIT_AND(*yylloc); }
"|"                             { return yy::parser::make_BIT_OR(*yylloc); }
"~"                             { return yy::parser::make_BIT_NOT(*yylloc); }
"^"                             { return yy::parser::make_BIT_XOR(*yylloc); }
"<<"                            { return yy::parser::make_BIT_SHIFT_LEFT(*yylloc); }
">>"                            { return yy::parser::make_BIT_SHIFT_RIGHT(*yylloc); }

">"                             { return yy::parser::make_GREATER_THAN(*yylloc); }
">="                            { return yy::parser::make_GREATER_THAN_EQUALS_TO(*yylloc); }
"<"                             { return yy::parser::make_LESS_THAN(*yylloc); }
"<="                            { return yy::parser::make_LESS_THAN_EQUALS_TO(*yylloc); }
"=="                            { return yy::parser::make_EQUALS_TO(*yylloc); }
"!="                            { return yy::parser::make_NOT_EQUALS_TO(*yylloc); }

"&&"                            { return yy::parser::make_LOGICAL_AND(*yylloc); }
"||"                            { return yy::parser::make_LOGICAL_OR(*yylloc); }
"!"                             { return yy::parser::make_LOGICAL_NOT(*yylloc); }

";"                             { return yy::parser::make_SEMICOLON(*yylloc); }
"="                             { return yy::parser::make_ASSIGN(*yylloc); }
"->"                            { return yy::parser::make_FN_ARROW(*yylloc); }
","                             { return yy::parser::make_COMMA(*yylloc); }

"("                             { return yy::parser::make_PARENTHESIS_OPEN(*yylloc); }
")"                             { return yy::parser::make_PARENTHESIS_CLOSE(*yylloc); }
"{"                             { return yy::parser::make_CURLY_BRACKET_OPEN(*yylloc); }
"}"                             { return yy::parser::make_CURLY_BRACKET_CLOSE(*yylloc); }
"["                             { return yy::parser::make_SQUARE_BRACKET_OPEN(*yylloc); }
"]"                             { return yy::parser::make_SQUARE_BRACKET_CLOSE(*yylloc); }

[a-zA-Z_][a-zA-Z0-9_]*          { return yy::parser::make_IDENTIFIER(std::string(yytext), *yylloc); }
[0-9]+                          { return yy::parser::make_INTEGER_STRING(std::string(yytext), *yylloc); }
0[xX][0-9A-Fa-f]+               { return yy::parser::make_HEX_STRING(std::string(yytext), *yylloc); }


<<EOF>>                         { return yy::parser::make_YYEOF(*yylloc); }

.                               { logger->error("Unrecognized token at line {}: '{}'", yylloc->begin.line, yytext); std::string msg = "Unrecognized token: "; msg += yytext;throw yy::parser::syntax_error(*yylloc, msg); }

%%