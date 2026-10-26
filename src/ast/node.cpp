#include "ast/node.hpp"
#include <iostream>
#include<cstring>
#include <utility>


using namespace ast;


std::string Node::to_string_make_indent(const std::size_t indent){
    return std::string(indent, '\t');
}

// Parameterized constructors definition
ProgramNode::ProgramNode(std::vector<Node*> declarations): declarations_(std::move(declarations)){}

SymbolNode::SymbolNode(Mutability mutability,Secrecy secrecy,PrimitiveType primitive_type,SymbolType symbol_type,std::string identifier,std::size_t array_size)
    :mutability_(mutability),secrecy_(secrecy),primitive_type_(primitive_type),symbol_type_(symbol_type),identifier_(identifier),array_size_(array_size){}

ArgumentNode::ArgumentNode(Secrecy secrecy,PrimitiveType primitive_type,SymbolType symbol_type,std::string identifier,std::size_t array_size,bool is_const_ref)
    :secrecy_(secrecy),primitive_type_(primitive_type),symbol_type_(symbol_type),identifier_(identifier),array_size_(array_size),is_const_ref_(is_const_ref){}

ReturnTypeNode::ReturnTypeNode(Secrecy secrecy,PrimitiveType primitive_type,SymbolType symbol_type,std::size_t array_size)
    :secrecy_(secrecy),primitive_type_(primitive_type),symbol_type_(symbol_type),array_size_(array_size){}

BlockNode::BlockNode(std::vector<Node*> BlockStatements):BlockStatements_(std::move(BlockStatements)){}

FunctionNode::FunctionNode(std::string fn_identifier,std::vector<ArgumentNode*> fn_arguments,ReturnTypeNode* return_signature,BlockNode* fn_block)
    :fn_identifier_(std::move(fn_identifier)), fn_arguments_(std::move(fn_arguments)), return_signature_(return_signature), fn_block_(fn_block){}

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

FunctionCallNode::FunctionCallNode(std::string FnName,std::vector<Node*> Arguments):FnName_(std::move(FnName)),Arguments_(std::move(Arguments)){}

AEGISNode::AEGISNode(AEGISOperator Op,std::vector<Node*> Arguments):Op_(Op),Arguments_(std::move(Arguments)){}

ArrayAccessNode::ArrayAccessNode(std::string Identifier,Node* Index):Identifier_(Identifier),Index_(Index){}

IdentifierNode::IdentifierNode(std::string Identifier):Identifier_(Identifier){}

IntegerNode::IntegerNode(std::string RawValue):RawValue_(RawValue){}

BooleanNode::BooleanNode(bool value):value_(value){}

ArrayInitNode::ArrayInitNode(std::vector<Node*> InitValue):InitValue_(std::move(InitValue)){}

// Destructor definitions
ProgramNode::~ProgramNode() {
    for (Node* decl : declarations_) delete decl;
}
BlockNode::~BlockNode() {
    for (Node* stmt : BlockStatements_) delete stmt;
}
FunctionNode::~FunctionNode() {
    for (ArgumentNode* arg : fn_arguments_) delete arg;
    delete return_signature_;
    delete fn_block_;
}
VariableNode::~VariableNode() {
    delete variable_;
    delete init_exp_;
}
AssignmentNode::~AssignmentNode() {
    delete target_;
    delete expression_;
}
IfNode::~IfNode() {
    delete condExp_;
    delete IfBody_;
    delete ElseBody_;
}
ForLoopNode::~ForLoopNode() {
    delete InitStatement_;
    delete CondExpression_;
    delete UpdateStatement_;
    delete Body_;
}
WhileLoopNode::~WhileLoopNode() {
    delete CondExpression_;
    delete Body_;
}
ReturnNode::~ReturnNode() {
    delete ReturnExp_;
}
ZeroizeNode::~ZeroizeNode() {
    delete Target_;
}
BinaryOperationNode::~BinaryOperationNode() {
    delete LeftExp_;
    delete RightExp_;
}
UnaryOperationNode::~UnaryOperationNode() {
    delete TargetExp_;
}
TernaryNode::~TernaryNode() {
    delete CondExpression_;
    delete TruePath_;
    delete FalsePath_;
}
TypeCastNode::~TypeCastNode() {
    delete Expression_;
}
FunctionCallNode::~FunctionCallNode() {
    for (Node* arg : Arguments_) delete arg;
}
AEGISNode::~AEGISNode() {
    for (Node* arg : Arguments_) delete arg;
}
ArrayAccessNode::~ArrayAccessNode() {
    delete Index_;
}
ArrayInitNode::~ArrayInitNode() {
    for (Node* val : InitValue_) delete val;
}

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

// to_string function definitions for printing node
std::string ProgramNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "ProgramNode:\n";
    for(Node* decl : declarations_){
        if(decl)nodeInfo += decl->to_string(indent + 1);
    }
    return nodeInfo;
}

std::string IntegerNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Integer Node: "+RawValue_+"\n";
    return nodeInfo;
}

std::string BooleanNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    std::string boolValue =((value_)? "true" : "false");
    nodeInfo += "Boolean Node: "+ boolValue + "\n";
    return nodeInfo;
}

std::string IdentifierNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Identifier Node: "+Identifier_+"\n";
    return nodeInfo;
}

std::string ArrayInitNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "ArrayInit Node: \n";
    for(auto initValue:InitValue_){
        if(initValue)nodeInfo+= initValue->to_string(indent+1);
    }
    return nodeInfo;
}

std::string SymbolNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Symbol Node: " + Mutability_to_string(mutability_)+ " " + Secrecy_to_string(secrecy_)+ " " + PrimitiveType_to_string(primitive_type_);
    if(symbol_type_ == SymbolType::ARRAY){
        nodeInfo += "[" + std::to_string(array_size_)+ "]";
    }
    if(!identifier_.empty()){
        nodeInfo += " " + identifier_;
    }
    nodeInfo += "\n";
    return nodeInfo;
}

std::string ArgumentNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Argument: ";
    if(symbol_type_ == SymbolType::ARRAY && is_const_ref_)nodeInfo += "const ";
    nodeInfo += Secrecy_to_string(secrecy_) + " " + PrimitiveType_to_string(primitive_type_);
    
    if(symbol_type_ == SymbolType::ARRAY) nodeInfo += "[" + std::to_string(array_size_) + "]";
    nodeInfo += " " + identifier_ + "\n";
    return nodeInfo;
}

std::string ReturnTypeNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Return Type: " + Secrecy_to_string(secrecy_) + " " + PrimitiveType_to_string(primitive_type_);
    if(symbol_type_ == SymbolType::ARRAY) nodeInfo += "[" + std::to_string(array_size_) + "]";
    nodeInfo += "\n";
    return nodeInfo;
}

std::string BlockNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Block Node:\n";
    for(Node* stmt : BlockStatements_){
        if(stmt)nodeInfo += stmt->to_string(indent + 1);
    }
    return nodeInfo;
}

std::string FunctionNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Function Node: " + fn_identifier_ + "\n";
    if(!fn_arguments_.empty()){
        nodeInfo += to_string_make_indent(indent + 1)+ "Arguments:\n";
        for(ArgumentNode* arg : fn_arguments_){
            if(arg)nodeInfo += arg->to_string(indent + 2);
        }
    }
    if(return_signature_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Return Type:\n";
        nodeInfo += return_signature_->to_string(indent + 2);
    }
    if(fn_block_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Body:\n";
        nodeInfo += fn_block_->to_string(indent + 2);
    }
    return nodeInfo;
}

std::string VariableNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Variable Declaration:\n";
    if(variable_)nodeInfo += variable_->to_string(indent + 1);
    
    if(init_exp_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Initialized with:\n";
        nodeInfo += init_exp_->to_string(indent + 2);
    }
    return nodeInfo;
}

std::string AssignmentNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Assignment Node:\n";
    if(target_)nodeInfo += target_->to_string(indent + 1);
    if(expression_)nodeInfo += expression_->to_string(indent + 1);
    return nodeInfo;
}

std::string IfNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "If Node:\n";
    if(condExp_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Condition:\n";
        nodeInfo += condExp_->to_string(indent + 2);
    }
    if(IfBody_){
        nodeInfo += to_string_make_indent(indent + 1)+ "If Path:\n";
        nodeInfo += IfBody_->to_string(indent + 2);
    }
    if(ElseBody_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Else Path:\n";
        nodeInfo += ElseBody_->to_string(indent + 2);
    }
    return nodeInfo;
}

std::string ForLoopNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "For Loop Node:\n";
    if(InitStatement_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Init:\n";
        nodeInfo += InitStatement_->to_string(indent + 2);
    }
    if(CondExpression_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Condition:\n";
        nodeInfo += CondExpression_->to_string(indent + 2);
    }
    if(UpdateStatement_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Update:\n";
        nodeInfo += UpdateStatement_->to_string(indent + 2);
    }
    if(Body_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Body:\n";
        nodeInfo += Body_->to_string(indent + 2);
    }
    return nodeInfo;
}

std::string WhileLoopNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "While Loop Node:\n";
    if(CondExpression_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Condition:\n";
        nodeInfo += CondExpression_->to_string(indent + 2);
    }
    if(Body_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Body:\n";
        nodeInfo += Body_->to_string(indent + 2);
    }
    return nodeInfo;
}

std::string ReturnNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Return Node:\n";
    if(ReturnExp_)nodeInfo += ReturnExp_->to_string(indent + 1);
    return nodeInfo;
}

std::string ZeroizeNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Zeroize Node:\n";
    if(Target_)nodeInfo += Target_->to_string(indent + 1);
    return nodeInfo;
}

std::string BinaryOperationNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Binary Operation Node: " + Operator_to_string(BinOp_)+ "\n";
    if(LeftExp_)nodeInfo += LeftExp_->to_string(indent + 1);
    if(RightExp_)nodeInfo += RightExp_->to_string(indent + 1);
    return nodeInfo;
}

std::string UnaryOperationNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Unary Operation Node: " + UnaryOperator_to_string(UnOp_)+ "\n";
    if(TargetExp_)nodeInfo += TargetExp_->to_string(indent + 1);
    return nodeInfo;
}

std::string TernaryNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Ternary Node:\n";
    if(CondExpression_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Condition:\n";
        nodeInfo += CondExpression_->to_string(indent + 2);
    }
    if(TruePath_){
        nodeInfo += to_string_make_indent(indent + 1)+ "True Path:\n";
        nodeInfo += TruePath_->to_string(indent + 2);
    }
    if(FalsePath_){
        nodeInfo += to_string_make_indent(indent + 1)+ "False Path:\n";
        nodeInfo += FalsePath_->to_string(indent + 2);
    }
    return nodeInfo;
}

std::string TypeCastNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "TypeCast Node: as " + PrimitiveType_to_string(Type_)+ "\n";
    if(Expression_)nodeInfo += Expression_->to_string(indent + 1);
    return nodeInfo;
}

std::string FunctionCallNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "FunctionCall Node: " + FnName_ + "\n";
    for(Node* arg : Arguments_){
        if(arg)nodeInfo += arg->to_string(indent + 1);
    }
    return nodeInfo;
}

std::string AEGISNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "AEGIS Intrinsic: " + AEGISOperator_to_string(Op_)+ "\n";
    for(Node* arg : Arguments_){
        if(arg)nodeInfo += arg->to_string(indent + 1);
    }
    return nodeInfo;
}

std::string ArrayAccessNode::to_string(std::size_t indent) const {
    std::string nodeInfo = to_string_make_indent(indent);
    nodeInfo += "Array Access Node: " + Identifier_ + "\n";
    if(Index_){
        nodeInfo += to_string_make_indent(indent + 1)+ "Index Expression:\n";
        nodeInfo += Index_->to_string(indent + 2);
    }
    return nodeInfo;
}
