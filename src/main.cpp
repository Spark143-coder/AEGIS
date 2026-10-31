#include <iostream>
#include <cstdio>
#include "parser.tab.hpp"
#include <spdlog/spdlog.h>
#include "ast/node.hpp"
#include "semantic/semantic_analyzer.hpp"

extern FILE* yyin;
extern void yyrestart(FILE* input_file);

ast::ProgramNode* global_ast_root = nullptr;

int main(int argc, char** argv){
    if (argc > 1){
        FILE* file = std::fopen(argv[1], "r");

        if (!file){
            std::cerr << "Error: Could not open input file: " << argv[1] << std::endl;
            return 1;
        }

        std::cout << "[DEBUG] Successfully opened: " << argv[1] << std::endl;

        yyin = file;
        yyrestart(file);
    }
    else{
        std::cout << "Reading from standard input(stdin)..." << std::endl;
    }

    yy::location loc;
    yy::parser parser(&loc);

    int parse_result = parser.parse();
    const bool parsed_ok = (parse_result == 0);

    std::cout << "[DEBUG] Parsing finished with code: " << parse_result << std::endl;
    spdlog::shutdown();

    if (argc > 1 && yyin){
        std::fclose(yyin);
    }

    if (parse_result == 0 && global_ast_root){
        semantic::SemanticAnalyzer analyzer;
        bool semantic_ok = analyzer.analyze(global_ast_root);

        if (!semantic_ok){
            for (const auto& error : analyzer.errors()){
                std::cerr << "Semantic error: " << error << std::endl;
            }

            parse_result = 1;
        }
        else{
            std::cout << "Semantic analysis passed." << std::endl;
        }
    }

    if (global_ast_root){
        // print the AST only if parsing succeeds, failed parses may leave a partial tree.
        // Keep the dump for semantic errors, since parsing itself succeeded.
        if (parsed_ok){
            std::cout << global_ast_root->to_string(0);
        }
        delete global_ast_root;
        global_ast_root = nullptr;
    }

    return parse_result;
}