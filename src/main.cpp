#include <iostream>
#include <cstdio>
#include "parser.tab.hpp"
#include <spdlog/spdlog.h>
#include "ast/node.hpp"

extern FILE* yyin;
extern void yyrestart(FILE* input_file); // Flex's built-in reset function

ast::ProgramNode* global_ast_root = nullptr;
int main(int argc,char** argv){
    if(argc > 1){
        FILE* file = std::fopen(argv[1],"r");
        if(!file){
            std::cerr <<"Error: Could not open input file: " <<argv[1] <<std::endl;
            return 1;
        }
        std::cout<<"[DEBUG] Successfully opened: " <<argv[1] <<std::endl;
        
        yyin = file;
        yyrestart(file); // FORCE Flex to read from this file instead of stdin
    }
    else{
        std::cout<<"Reading from standard input(stdin)..." <<std::endl;
    }
    yy::location loc;
    yy::parser parser(&loc);
    int parse_result = parser.parse();

    std::cout<<"[DEBUG] Parsing finished with code: " <<parse_result <<std::endl;
    spdlog::shutdown();

    if(argc > 1 && yyin){
        std::fclose(yyin);
    }

    if(global_ast_root){std::cout << global_ast_root->to_string(0);delete global_ast_root;}
    return parse_result;
}