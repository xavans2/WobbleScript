#include "Bytecode/BytecodeGenerator.hpp"
#include "Bytecode/BytecodeReader.hpp"
#include "Bytecode/BytecodeWriter.hpp"
#include "Bytecode/Disassembler.hpp"
#include "Lexer/Lexer.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"

#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace
{
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
wobble::Bytecode compile(const std::string& source)
{
    wobble::Lexer lexer(source,"test.wbs");wobble::Parser parser(lexer.tokenize());auto parsed=parser.parse();
    require(parsed.successful(),"test source did not parse");wobble::SemanticAnalyzer analyzer;auto sem=analyzer.analyze(*parsed.program);
    if(!sem.successful()){for(const auto& error:sem.errors)std::cerr<<error.what()<<'\n';throw std::runtime_error("test source failed semantic analysis");}wobble::BytecodeGenerator gen;return gen.generate(*parsed.program,sem,"test.wbs");
}
bool has(const wobble::Bytecode& b,wobble::Opcode op){return std::any_of(b.instructions.begin(),b.instructions.end(),[&](const auto& i){return i.opcode==op;});}
}
int main()
{
    try
    {
        const std::string src=R"(
namespace Main {
  int shared = 7;
  class Box { public int value = 1; public int get() { return value; } }
  void add(int a, int b) { int result = a + b; print(result); }
  class Program { void Main() {
    int x = 2 + 3; bool ok = x > 2; double widened = 5; double defaulted; float widenedFloat = 6;
    if (ok) { x += 1; } else { x = 0; }
    int i = 0; while (i < 2) { i++; if (i == 1) continue; break; }
    for (int j = 0; j < 2; j++) { print(j); }
    Box box = new Box(); box.value = x; int y = box.get();
    int[] values = {1, 2}; values[0] = y; int z = values[0]; int n = values.Length;
    add(x, y); return;
  } }
}
)";
        auto code=compile(src);
        for(const auto op:{wobble::Opcode::PushInt,wobble::Opcode::Add,wobble::Opcode::StoreLocal,
            wobble::Opcode::JumpIfFalse,wobble::Opcode::Jump,wobble::Opcode::Call,wobble::Opcode::Return,
            wobble::Opcode::NewObject,wobble::Opcode::GetField,wobble::Opcode::SetField,
            wobble::Opcode::NewArray,wobble::Opcode::ArrayGet,wobble::Opcode::ArraySet,wobble::Opcode::ArrayLength})
            if(!has(code,op)){std::cerr<<"Missing opcode "<<wobble::opcodeName(op)<<'\n';throw std::runtime_error("expected opcode missing from generated output");}
        require(has(code,wobble::Opcode::PushDouble)&&has(code,wobble::Opcode::ConvertDouble)&&
                has(code,wobble::Opcode::ConvertFloat),"numeric widening bytecode missing");
        require(has(code,wobble::Opcode::StoreGlobal),"global initialization was not emitted");
        for(const auto& instruction:code.instructions)
        {
            require(instruction.line>0&&instruction.column>0,"instruction lost source location");
            if(instruction.opcode==wobble::Opcode::Jump||instruction.opcode==wobble::Opcode::JumpIfFalse||instruction.opcode==wobble::Opcode::JumpIfTrue)
                require(instruction.operands.size()==1&&instruction.operands[0]>=0&&static_cast<std::size_t>(instruction.operands[0])<=code.instructions.size(),"jump placeholder was not patched");
        }
        require(code.entryFunctionId<code.functions.size(),"entry function metadata missing");
        std::stringstream binary(std::ios::in|std::ios::out|std::ios::binary);
        wobble::BytecodeWriter::write(code,binary);binary.seekg(0);const auto decoded=wobble::BytecodeReader::read(binary);
        require(decoded.instructions.size()==code.instructions.size(),"WBC round trip changed instruction count");
        require(decoded.functions.size()==code.functions.size(),"WBC round trip changed functions");
        std::ostringstream text;wobble::Disassembler::write(decoded,text);
        require(text.str().find("PUSH_INT")!=std::string::npos,"disassembler omitted instructions");
        wobble::Lexer badLexer("void f() { missing; }","bad.wbs");wobble::Parser badParser(badLexer.tokenize());auto badAst=badParser.parse();
        require(badAst.successful(),"invalid-semantic fixture did not parse");wobble::SemanticAnalyzer analyzer;auto badSem=analyzer.analyze(*badAst.program);
        require(!badSem.successful(),"invalid-semantic fixture was accepted");bool rejected=false;
        try{wobble::BytecodeGenerator gen;static_cast<void>(gen.generate(*badAst.program,badSem,"bad.wbs"));}catch(const wobble::BytecodeError&){rejected=true;}
        require(rejected,"generator emitted bytecode after semantic errors");
        std::cout<<"Bytecode tests passed.\n";return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
