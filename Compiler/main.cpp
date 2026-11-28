#include "Lexer/Lexer.hpp"
#include "Parser/AST.hpp"
#include "Parser/Parser.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace
{
int printUsage(const char* executable)
{
    std::cerr << "Usage: " << executable << " [lexer|parse] <source.wbs>\n";
    return 2;
}
} // namespace

int main(const int argc, char* argv[])
{
    int pathArgument = 1;
    std::string command = "lexer";
    if (argc == 3 && (std::string(argv[1]) == "lexer" || std::string(argv[1]) == "parse"))
    {
        command = argv[1];
        pathArgument = 2;
    }
    else if (argc != 2)
    {
        return printUsage(argv[0]);
    }

    const std::string filename = argv[pathArgument];
    std::ifstream sourceFile(filename, std::ios::binary);
    if (!sourceFile)
    {
        std::cerr << "Could not read source file: " << filename << '\n';
        return 1;
    }

    const std::string source{std::istreambuf_iterator<char>(sourceFile),
                             std::istreambuf_iterator<char>()};
    try
    {
        wobble::Lexer lexer(source, filename);
        std::vector<wobble::Token> tokens = lexer.tokenize();
        if (command == "parse")
        {
            wobble::Parser parser(std::move(tokens));
            wobble::ParseResult result = parser.parse();
            std::cout << wobble::printAst(*result.program);
            for (const wobble::ParserError& error : result.errors)
            {
                std::cerr << error.what() << "\n\n";
            }
            return result.successful() ? 0 : 1;
        }
        for (const wobble::Token& token : tokens)
        {
            std::cout << token.toString() << '\n';
        }
    }
    catch (const wobble::LexerError& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << "WobbleScript error: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
