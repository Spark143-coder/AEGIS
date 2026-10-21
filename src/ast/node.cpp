#include "ast/node.hpp"
#include <iostream>


using namespace ast;


std::string Node::to_string_make_indent(const std::size_t indent){
    return std::string(indent, '\t');
}

// Parameterized constructors definition
ProgramNode::ProgramNode(std::vector<Node*> declarations):declarations_(declarations){}

SymbolNode::SymbolNode(Mutability mutability,Secrecy secrecy,PrimitiveType primitive_type,SymbolType symbol_type,std::string identifier,std::size_t array_size)
    :mutability_(mutability),secrecy_(secrecy),primitive_type_(primitive_type),symbol_type_(symbol_type),identifier_(identifier),array_size_(array_size){}

BlockNode::BlockNode(std::vector<Node*> BlockStatements):BlockStatements_(BlockStatements){}

FunctionNode::FunctionNode(std::string fn_identifier,std::vector<SymbolNode*> fn_arguments,SymbolNode* return_signature,BlockNode* fn_block)
    :fn_identifier_(fn_identifier),fn_arguments_(fn_arguments),return_signature_(return_signature),fn_block_(fn_block){}

VariableNode::VariableNode(SymbolNode* variable,Node* init_exp):variable_(variable),init_exp_(init_exp){}

AssignmentNode::AssignmentNode(Node* target,Node* expression):target_(target),expression_(expression){}

IfNode::IfNode(Node* condExp,BlockNode* IfBody,BlockNode* ElseBody)
    :condExp_(condExp),IfBody_(IfBody),ElseBody_(ElseBody){}

ForLoopNode::ForLoopNode(Node* InitStatement,Node* CondExpression,Node* UpdateStatement,BlockNode* Body)
    :InitStatement_(InitStatement),CondExpression_(CondExpression),UpdateStatement_(UpdateStatement),Body_(Body){}

WhileLoopNode::WhileLoopNode(Node* CondExpression,BlockNode* Body):CondExpression_(CondExpression),Body_(Body){}

ReturnNode::ReturnNode(Node* ReturnExp):ReturnExp_(ReturnExp){}

ZeroizeNode::ZeroizeNode(Node* Target):Target_(Target){}

BinaryOperationNode::BinaryOperationNode(Node* LeftExp,Operator BinOp,Node* RightExp)
    :LeftExp_(LeftExp),BinOp_(BinOp),RightExp_(RightExp){}

UnaryOperationNode::UnaryOperationNode(UnaryOperator UnOp,Node* TargetExp):UnOp_(UnOp),TargetExp_(TargetExp){}

TernaryNode::TernaryNode(Node* CondExpression,Node* TruePath,Node* FalsePath)
    :CondExpression_(CondExpression),TruePath_(TruePath),FalsePath_(FalsePath){}

TypeCastNode::TypeCastNode(Node* Expression,PrimitiveType Type):Expression_(Expression),Type_(Type){}

FunctionCallNode::FunctionCallNode(std::string FnName,std::vector<Node*> Arguments):FnName_(FnName),Arguments_(Arguments){}

AEGISNode::AEGISNode(AEGISOperator Op,std::vector<Node*> Arguments):Op_(Op),Arguments_(Arguments){}

ArrayAccessNode::ArrayAccessNode(std::string Identifier,Node* Index):Identifier_(Identifier),Index_(Index){}

IdentifierNode::IdentifierNode(std::string Identifier):Identifier_(Identifier){}

IntegerNode::IntegerNode(std::string RawValue):RawValue_(RawValue){}

BooleanNode::BooleanNode(bool value):value_(value){}

ArrayInitNode::ArrayInitNode(std::vector<Node*> InitValue):InitValue_(InitValue){}

//Helper functions for enums to strings wrapped in anonymous namespace
namespace{
    std::string Secrecy_to_string(Secrecy secrecy){

        switch(secrecy){
            case Secrecy::SEC: return "sec";
            case Secrecy::PUB: return "pub";
            default : return "unknown";
        }
    }

    std::string PrimitiveType_to_string(PrimitiveType primitiveType){

        switch(primitiveType){
            case PrimitiveType::BOOL: return "bool";
            case PrimitiveType::U128: return "u128";
            case PrimitiveType::U64: return "u64";
            case PrimitiveType::U32: return "u32";
            case PrimitiveType::U16: return "u16";
            case PrimitiveType::U8: return "u8";
            default : return "unknown";
        }
    }

    std::string SymbolType_to_string(SymbolType symbolType){

        switch(symbolType){
            case SymbolType::ARRAY: return "array";
            case SymbolType::VARIABLE: return "variable";
            default : return "unknown";
        }
    }

    std::string Mutability_to_string(Mutability mutability){

        switch(mutability){
            case Mutability::CONST: return "const";
            case Mutability::MUT: return "mut";
            default : return "unknown";
        }
    }

    std::string Operator_to_string(Operator operator_){

        switch(operator_){
            case Operator::PLUS: return "+";
            case Operator::MINUS: return "-";
            case Operator::MUL: return "*";
            case Operator::DIV: return "/";
            case Operator::MODULO: return "%";
            case Operator::BIT_AND: return "&";
            case Operator::BIT_OR: return "|";
            case Operator::BIT_XOR: return "^";
            case Operator::BIT_SHIFT_LEFT: return "<<";
            case Operator::BIT_SHIFT_RIGHT: return ">>";
            case Operator::GREATER_THAN: return ">";
            case Operator::GREATER_THAN_EQUALS_TO: return ">=";
            case Operator::LESS_THAN: return "<";
            case Operator::LESS_THAN_EQUALS_TO: return "<=";
            case Operator::EQUALS_TO: return "==";
            case Operator::NOT_EQUALS_TO: return "!=";
            case Operator::LOGICAL_AND: return "&&";
            case Operator::LOGICAL_OR: return "||";
            default : return "unknown";
        }
    }

    std::string UnaryOperator_to_string(UnaryOperator unaryOperator){

        switch(unaryOperator){
            case UnaryOperator::BIT_NOT: return "~";
            case UnaryOperator::LOGICAL_NOT: return "!";
            default : return "unknown";
        }
    }

    std::string AEGISOperator_to_string(AEGISOperator AEGISoperator){

        switch(AEGISoperator){
            case AEGISOperator::CT_DIV: return "ct_div";
            case AEGISOperator::CT_MUL: return "ct_mul";
            case AEGISOperator::CT_REM: return "ct_rem";
            case AEGISOperator::DECLASSIFY: return "declassify";
            case AEGISOperator::LEN: return "len";
            case AEGISOperator::ROTL: return "rotl";
            case AEGISOperator::ROTR: return "rotr";
            default : return "unknown";
        }
    }
}
