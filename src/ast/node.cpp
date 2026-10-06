#include "ast/node.hpp"
#include <iostream>


using namespace ast;


std::string Node::to_string_make_indent(const std::size_t indent){
    return std::string(indent, '\t');
}


