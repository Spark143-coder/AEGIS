%{
#include "parser.tab.hh" 
#include <string>
#include <spdlog/spdlog.h>

auto file_sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>("lexer.log", true);
auto logger = std::make_shared<spdlog::logger>("lexer", file_sink);

#define YY_USER_ACTION \
    yylloc->step(); \
    yylloc->columns(yyleng); \
    logger->info("[Lexer] Line {}:{}-{}: '{}'", \
                  yylloc->begin.line, yylloc->begin.column, yylloc->end.column, YYText());
%}

%option c++
%option noyywrap
%option bison-locations

%%

[ \t]+                          { /* skip whitespace */ }
\n                              { yylloc->lines(1); yylloc->step(*yyloc); }
"//".*                          { /* skip single-line comments */ }
"/*"([^*]|\*+[^*/])*\*+"*/"     { /* multi-line comments */ }

"sec"                           { return yy::parser::make_SEC(*yyloc); }
"pub"                           { return yy::parser::make_PUB(*yyloc); }
"let"                           { return yy::parser::make_LET(*yyloc); }
"const"                         { return yy::parser::make_CONST(*yyloc); }
"fn"                            { return yy::parser::make_FN(*yyloc); }
"return"                        { return yy::parser::make_RETURN(*yyloc); }

"bool"                          { return yy::parser::make_BOOL(*yyloc); }
"u8"                            { return yy::parser::make_U8(*yyloc); }
"u16"                           { return yy::parser::make_U16(*yyloc); }
"u32"                           { return yy::parser::make_U32(*yyloc); }
"u64"                           { return yy::parser::make_U64(*yyloc); }
"u128"                          { return yy::parser::make_U128(*yyloc); }
"as"                            { return yy::parser::make_AS(*yyloc); }

"if"                            { return yy::parser::make_IF(*yyloc); }
"else"                          { return yy::parser::make_ELSE(*yyloc); }
"while"                         { return yy::parser::make_WHILE(*yyloc); }
"for"                           { return yy::parser::make_FOR(*yyloc); }
"?"                             { return yy::parser::make_TERNARY_QUESTION(*yyloc); }
":"                             { return yy::parser::make_TERNARY_COLON(*yyloc); }

"declassify"                    { return yy::parser::make_DECLASSIFY(*yyloc); }
"len"                           { return yy::parser::make_LEN(*yyloc); }
"rotl"                          { return yy::parser::make_ROTL(*yyloc); }
"rotr"                          { return yy::parser::make_ROTR(*yyloc); }
"ct_div"                        { return yy::parser::make_CT_DIV(*yyloc); }
"ct_mul"                        { return yy::parser::make_CT_MUL(*yyloc); }
"ct_rem"                        { return yy::parser::make_CT_REM(*yyloc); }
"zeroize"                       { return yy::parser::make_ZEROIZE(*yyloc); }
/* "read"                          { return yy::parser::make_READ(*yyloc); }
"read_hex"                      { return yy::parser::make_READ_HEX(*yyloc); }
"print"                         { return yy::parser::make_PRINT(*yyloc); }
"print_hex"                     { return yy::parser::make_PRINT_HEX(*yyloc); } */

"+"                             { return yy::parser::make_PLUS(*yyloc); }
"-"                             { return yy::parser::make_MINUS(*yyloc); }
"*"                             { return yy::parser::make_MUL(*yyloc); }
"/"                             { return yy::parser::make_DIV(*yyloc); }
"%"                             { return yy::parser::make_MODULO(*yyloc); }
"&"                             { return yy::parser::make_BIT_AND(*yyloc); }
"|"                             { return yy::parser::make_BIT_OR(*yyloc); }
"~"                             { return yy::parser::make_BIT_NOT(*yyloc); }
"^"                             { return yy::parser::make_BIT_XOR(*yyloc); }
"<<"                            { return yy::parser::make_BIT_SHIFT_LEFT(*yyloc); }
">>"                            { return yy::parser::make_BIT_SHIFT_RIGHT(*yyloc); }

">"                             { return yy::parser::make_GREATER_THAN(*yyloc); }
">="                            { return yy::parser::make_GREATER_THAN_EQUALS_TO(*yyloc); }
"<"                             { return yy::parser::make_LESS_THAN(*yyloc); }
"<="                            { return yy::parser::make_LESS_THAN_EQUALS_TO(*yyloc); }
"=="                            { return yy::parser::make_EQUALS_TO(*yyloc); }
"!="                            { return yy::parser::make_NOT_EQUALS_TO(*yyloc); }

"&&"                            { return yy::parser::make_LOGICAL_AND(*yyloc); }
"||"                            { return yy::parser::make_LOGICAL_OR(*yyloc); }
"!"                             { return yy::parser::make_LOGICAL_NOT(*yyloc); }

";"                             { return yy::parser::make_SEMICOLON(*yyloc); }
"="                             { return yy::parser::make_ASSIGN(*yyloc); }
"->"                            { return yy::parser::make_FN_ARROW(*yyloc); }
","                             { return yy::parser::make_COMMA(*yyloc); }

"("                             { return yy::parser::make_PARENTHESIS_OPEN(*yyloc); }
")"                             { return yy::parser::make_PARENTHESIS_CLOSE(*yyloc); }
"{"                             { return yy::parser::make_CURLY_BRACKET_OPEN(*yyloc); }
"}"                             { return yy::parser::make_CURLY_BRACKET_CLOSE(*yyloc); }
"["                             { return yy::parser::make_SQUARE_BRACKET_OPEN(*yyloc); }
"]"                             { return yy::parser::make_SQUARE_BRACKET_CLOSE(*yyloc); }

[a-zA-Z_][a-zA-Z0-9_]*          { return yy::parser::make_IDENTIFIER(YYText(), *yyloc); }
[0-9]+                          { return yy::parser::make_INTEGER_STRING(YYText(), *yyloc); }
0[xX][0-9A-Fa-f]+               { return yy::parser::make_HEX_STRING(YYText(), *yyloc); }

.                               { /*todo:*/ }

%%