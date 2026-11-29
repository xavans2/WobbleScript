#include "Formatter.hpp"
#include "../Compiler/Lexer/Lexer.hpp"
#include "../Compiler/Parser/Parser.hpp"

#include <iostream>
#include <string>

int main()
{
    const std::string source =
        "namespace Main{\n"
        "/// entry docs\n"
        "class Program{void Main(){string text=\"a { b } // c\";/* block */if(true){print(text);}for(int i=0;i<3;i++){while(i<2){i++;}}}int Add(int a,int b){return a+b;}}\n"
        "}\n";
    const auto formatted = wobble::Formatter::format(source, "formatter-test.wbs");
    if (!formatted.successful()) { std::cerr << formatted.errors.front() << '\n'; return 1; }
    if (formatted.text.find("namespace Main\n{") == std::string::npos ||
        formatted.text.find("string text = \"a { b } // c\";") == std::string::npos ||
        formatted.text.find("/// entry docs") == std::string::npos ||
        formatted.text.find("/* block */") == std::string::npos)
    { std::cerr << "Formatter did not preserve/format expected syntax and comments.\n"; return 1; }
    auto parsedTokens = wobble::Lexer(formatted.text, "formatter-test.wbs").tokenize();
    auto parsed = wobble::Parser(std::move(parsedTokens)).parse();
    if (!parsed.successful()) { std::cerr << "Formatted complete program did not parse.\n"; return 1; }
    const auto again = wobble::Formatter::format(formatted.text, "formatter-test.wbs");
    if (!again.successful() || again.text != formatted.text)
    { std::cerr << "Formatter is not idempotent.\n"; return 1; }

    wobble::FormatterOptions knr;
    knr.braceStyle = wobble::BraceStyle::KAndR;
    knr.indentWidth = 2;
    const auto configured = wobble::Formatter::format("void Main(){print(1);}", "formatter-test.wbs", knr);
    if (!configured.successful() || configured.text.find("void Main() {") == std::string::npos ||
        configured.text.find("  print(1);") == std::string::npos)
    { std::cerr << "K&R or custom indentation option failed.\n"; return 1; }

    const auto incomplete = wobble::Formatter::format("void Main(){if(", "incomplete.wbs");
    if (!incomplete.successful() || incomplete.text.empty())
    { std::cerr << "Formatter rejected incomplete but lexically valid input.\n"; return 1; }
    const auto invalid = wobble::Formatter::format("void Main(){ @ }", "invalid.wbs");
    if (invalid.successful()) { std::cerr << "Formatter accepted invalid lexical input.\n"; return 1; }

    const auto options = wobble::Formatter::loadOptions(
        R"({"indentStyle":"tabs","indentWidth":2,"braceStyle":"K&R","maxLineLength":90,"wrapLines":true,"spaceAroundOperators":false,"spaceAfterComma":false,"spaceInsideParentheses":true,"blankLineBetweenDeclarations":false,"sortImports":true,"finalNewline":false})");
    if (options.indentStyle != wobble::IndentStyle::Tabs || options.indentWidth != 2 ||
        options.braceStyle != wobble::BraceStyle::KAndR || options.maxLineLength != 90 ||
        !options.wrapLines || options.spaceAroundOperators || options.spaceAfterComma ||
        !options.spaceInsideParentheses || options.blankLineBetweenDeclarations || !options.sortImports || options.finalNewline)
    { std::cerr << "Formatter configuration parsing failed.\n"; return 1; }
    const auto sorted = wobble::Formatter::format("using Zeta;\nusing Alpha;\n", "imports.wbs", options);
    if (!sorted.successful() || sorted.text.find("using Alpha;") > sorted.text.find("using Zeta;"))
    { std::cerr << "Safe import sorting failed.\n"; return 1; }
    const auto wrapped = wobble::Formatter::format("void Main(){print(123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890, 2);}", "wrap.wbs", options);
    if (!wrapped.successful() || wrapped.text.find(",\n") == std::string::npos)
    { std::cerr << "Configured argument wrapping failed.\n"; return 1; }
    return 0;
}
