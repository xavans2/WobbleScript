#include "Lexer/Lexer.hpp"
#include "Parser/AST.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "Diagnostics/Diagnostic.hpp"
#include "Bytecode/BytecodeGenerator.hpp"
#include "Bytecode/BytecodeReader.hpp"
#include "Bytecode/BytecodeWriter.hpp"
#include "Bytecode/Disassembler.hpp"
#include "../VM/VM.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace
{
int usage(const char* exe)
{
    std::cerr<<"Usage: "<<exe<<" [lexer|parse|check] <source.wbs>\n       "<<exe
             <<" compile <source.wbs> [-o output.wbc]\n       "<<exe
             <<" disassemble <input.wbc>\n       "<<exe<<" run <program.wbc|program.wbs> [--memory-stats]\n";
    return 2;
}

void printWarnings(const std::vector<wobble::Diagnostic>& warnings)
{
    for(const auto& warning:warnings)wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Warning,warning);
}

std::optional<wobble::Bytecode> compileSource(const std::string& path)
{
    std::ifstream input(path,std::ios::binary);
    if(!input){wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"IO001","Could not read source file.",{path,1,1});return std::nullopt;}
    const std::string source{std::istreambuf_iterator<char>(input),{}};
    wobble::Lexer lexer(source,path);auto tokens=lexer.tokenize();
    wobble::Parser parser(std::move(tokens));auto parsed=parser.parse();
    if(!parsed.successful())
    {
        for(const auto& error:parsed.errors)wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"PARSE",error.description(),error.location());
        return std::nullopt;
    }
    wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*parsed.program);
    printWarnings(semantic.warnings);
    if(!semantic.successful())
    {
        for(const auto& error:semantic.errors)wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,error.code(),error.description(),error.location());
        return std::nullopt;
    }
    wobble::BytecodeGenerator generator;
    return generator.generate(*parsed.program,semantic,path);
}

int compileFile(const std::string& input,const std::string& output)
{
    auto bytecode=compileSource(input);if(!bytecode)return 1;
    wobble::BytecodeWriter::writeFile(*bytecode,output);
    std::cout<<"Compiled "<<input<<" -> "<<output<<'\n';return 0;
}

int runFile(const std::string& path,const bool showMemoryStats)
{
    wobble::Bytecode bytecode;
    if(std::filesystem::path(path).extension()==".wbs")
    {
        auto compiled=compileSource(path);if(!compiled)return 1;bytecode=std::move(*compiled);
    }
    else if(std::filesystem::path(path).extension()==".wbc")
        bytecode=wobble::BytecodeReader::readFile(path);
    else
    {std::cerr<<"run expects a .wbs source file or .wbc bytecode file.\n";return 2;}
    wobble::VirtualMachine machine(std::move(bytecode));static_cast<void>(machine.run());
    if(showMemoryStats)
    {
        const auto& s=machine.memoryStatistics();
        std::cout<<"Memory Statistics\n-----------------\n"
                 <<"Manual Allocated:      "<<s.manualAllocatedBytes<<" bytes\n"
                 <<"Managed Allocated:     "<<s.managedAllocatedBytes<<" bytes\n"
                 <<"Peak Memory:           "<<s.peakMemoryBytes<<" bytes\n"
                 <<"Active Allocations:    "<<s.activeAllocations<<"\n"
                 <<"Total Allocations:     "<<s.totalAllocationCount<<"\n"
                 <<"Total Deallocations:   "<<s.totalDeallocationCount<<"\n"
                 <<"Garbage Collections:   "<<s.collectionCount<<'\n';
    }
    return 0;
}
}

int main(const int argc,char* argv[])
{
    try
    {
        if(argc>=3&&std::string(argv[1])=="compile")
        {
            std::string output=std::filesystem::path(argv[2]).replace_extension(".wbc").string();
            for(int i=3;i<argc;++i)
            {if(std::string(argv[i])=="-o"&&i+1<argc)output=argv[++i];else return usage(argv[0]);}
            return compileFile(argv[2],output);
        }
        if(argc==3&&std::string(argv[1])=="disassemble")
        {const auto code=wobble::BytecodeReader::readFile(argv[2]);wobble::Disassembler::write(code,std::cout);return 0;}
        if(argc>=3&&argc<=4&&std::string(argv[1])=="run")
        {const bool stats=argc==4&&std::string(argv[3])=="--memory-stats";if(argc==4&&!stats)return usage(argv[0]);return runFile(argv[2],stats);}

        std::string command="lexer";int path=1;
        if(argc==3&&(std::string(argv[1])=="lexer"||std::string(argv[1])=="parse"||std::string(argv[1])=="check"))
        {command=argv[1];path=2;}
        else if(argc!=2)return usage(argv[0]);
        std::ifstream file(argv[path],std::ios::binary);if(!file){wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"IO001","Could not read source file.",{argv[path],1,1});return 1;}
        const std::string source{std::istreambuf_iterator<char>(file),{}};wobble::Lexer lexer(source,argv[path]);auto tokens=lexer.tokenize();
        if(command=="lexer"){for(const auto& token:tokens)std::cout<<token.toString()<<'\n';return 0;}
        wobble::Parser parser(std::move(tokens));auto parsed=parser.parse();
        if(!parsed.successful())
        {if(command=="parse")std::cout<<wobble::printAst(*parsed.program);for(const auto& error:parsed.errors)wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"PARSE",error.description(),error.location());return 1;}
        if(command=="parse"){std::cout<<wobble::printAst(*parsed.program);return 0;}
        wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*parsed.program);
        printWarnings(semantic.warnings);
        if(!semantic.successful()){for(const auto& error:semantic.errors)wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,error.code(),error.description(),error.location());return 1;}
        std::cout<<"Semantic analysis completed successfully.\nNo semantic errors found.\n";return 0;
    }
    catch(const wobble::LexerError& error)
    {wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"LEXER",error.description(),{error.filename(),error.line(),error.column()});return 1;}
    catch(const wobble::RuntimeError& error)
    {wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"RUNTIME",error.description(),error.location());return 1;}
    catch(const wobble::BytecodeError& error)
    {wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"BYTECODE",error.description,error.location);return 1;}
    catch(const std::exception& error)
    {wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"CLI",error.what(),{});return 1;}
}
