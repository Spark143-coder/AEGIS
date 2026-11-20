#include <iostream>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <filesystem>
#include "parser.tab.hpp"
#include <spdlog/spdlog.h>
#include "ast/node.hpp"
#include "semantic/semantic_analyzer.hpp"
#include "codegen/codegen.hpp"

extern FILE* yyin;
extern void yyrestart(FILE* input_file);

ast::ProgramNode* global_ast_root = nullptr;

namespace fs = std::filesystem;

static void remove_stale_output(const std::string& output_path, const std::string& input_path){
    if (output_path.empty()){
        return;
    }
    std::error_code ec;
    if (!fs::is_regular_file(output_path, ec)){
        return;
    }
    if (!input_path.empty() && fs::exists(input_path, ec) && fs::equivalent(output_path, input_path, ec)){
        return;
    }
    fs::remove(output_path, ec);
}

int main(int argc, char** argv){
    std::string input_path;
    std::string output_path;
    bool output_given = false;
    bool emit_llvm = false;
    bool simd = false;

    auto usage_error = [](const std::string& message){
        std::cerr << "Error: " << message << std::endl;
        std::cerr << "Usage: aegis <input.aegis> [--emit-llvm] [--simd] [-o <output.ll>]" << std::endl;
        return 1;
    };

    for (int i = 1; i < argc; ++i){
        std::string arg = argv[i];
        if (arg.empty()){
            return usage_error("empty argument");
        }
        if (arg == "--emit-llvm"){
            emit_llvm = true;
        }
        else if (arg == "--simd"){
            simd = true;
        }
        else if (arg == "-o"){
            if (i + 1 >= argc || argv[i + 1][0] == '-' || argv[i + 1][0] == '\0'){
                return usage_error("option -o requires a file name");
            }
            if (output_given){
                return usage_error("option -o given more than once");
            }
            output_path = argv[++i];
            output_given = true;
        }
        else if (arg.size() > 1 && arg[0] == '-'){
            return usage_error("unknown option: " + arg);
        }
        else if (input_path.empty()){
            input_path = arg;
        }
        else{
            return usage_error("unexpected extra argument: " + arg);
        }
    }

    if (!input_path.empty()){
        FILE* file = std::fopen(input_path.c_str(), "r");

        if (!file){
            std::cerr << "Error: Could not open input file: " << input_path << std::endl;
            remove_stale_output(output_path, input_path);
            return 1;
        }

        std::cout << "[DEBUG] Successfully opened: " << input_path << std::endl;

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

    if (!input_path.empty() && yyin){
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

            codegen::CodeGenerator codegen;
            codegen.set_simd(simd);
            std::stringstream ir_stream;
            bool codegen_ok = codegen.generate(global_ast_root, ir_stream);

            if (!codegen_ok){
                std::cerr << "Codegen failed." << std::endl;
                std::cerr << ir_stream.str() << std::endl;
                parse_result = 1;
            }
            else{
                if (!output_path.empty()){
                    std::ofstream ofs(output_path);
                    if (!ofs.is_open()){
                        std::cerr << "Error: Could not open output file: " << output_path << std::endl;
                        parse_result = 1;
                    }
                    else{
                        ofs << ir_stream.str();
                        ofs.close();
                        if (ofs.fail()){
                            std::cerr << "Error: Could not write output file: " << output_path << std::endl;
                            parse_result = 1;
                        }
                    }
                }
                if (emit_llvm){
                    std::cout << ir_stream.str() << std::endl;
                }
            }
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

    if (parse_result != 0){
        remove_stale_output(output_path, input_path);
    }

    return parse_result;
}