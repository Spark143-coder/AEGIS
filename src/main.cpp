#include <iostream>
#include "parser.tab.hpp"

int main(int argc, char* argv[]) {
    yy::location loc;
    yy::parser parser(&loc);
    
    int result = parser.parse();
    
    return result;
}