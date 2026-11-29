#include "Documentation/DocumentationGenerator.hpp"
#include "Lexer/Lexer.hpp"
#include "Parser/Parser.hpp"

#include <filesystem>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace
{
int failures=0;
void expect(bool value,const std::string& message){if(!value){++failures;std::cerr<<"FAIL: "<<message<<'\n';}}

std::unique_ptr<wobble::Program> parseSample()
{
    const std::string source=R"WBS(/// Demo API namespace.
namespace Demo {
    /// Adds two values.
    /// @param a Left operand.
    /// @param b Right operand.
    /// @returns Their sum.
    /// @example
    /// int total = Add(1, 2);
    public int Add(int a, int b) { return a + b; }
    public int MissingDocs() { return 0; }
    /// References a target that is intentionally absent for validation.
    /// @see MissingApi
    public void References() {}
}
)WBS";
    wobble::Lexer lexer(source,"docs-test.wbs");wobble::Parser parser(lexer.tokenize());auto result=parser.parse();
    if(!result.successful())return nullptr;
    return std::move(result.program);
}

void testCommentAssociationAndRendering()
{
    auto program=parseSample();expect(program!=nullptr,"documentation comments parse with the existing WBS parser");if(!program)return;
    wobble::docs::DocumentationOptions options;options.projectName="Sample";options.version="1.2.3";
    wobble::docs::DocumentationGenerator generator;const auto model=generator.analyze(*program,options);
    expect(model.declarations.size()==1&&model.declarations.front().kind=="Namespace","namespace declaration extracted");
    if(model.declarations.empty())return;
    const auto& ns=model.declarations.front();expect(ns.documented&&ns.description=="Demo API namespace.","namespace comment metadata associated");
    expect(ns.children.size()==3,"documented and undocumented functions extracted");if(ns.children.empty())return;
    const auto& add=ns.children.front();expect(add.documented&&add.description=="Adds two values.","function summary extracted");
    expect(add.parameters.size()==2&&add.parameters[0].description=="Left operand.","parameter documentation matched with AST parameters");
    expect(add.returns=="Their sum."&&add.examples.size()==1,"return and example tags extracted");
    const auto markdown=wobble::docs::renderMarkdown(model);expect(markdown.find("@param")==std::string::npos,"Markdown renders parsed metadata rather than raw tag syntax");
    expect(markdown.find("Left operand.")!=std::string::npos&&markdown.find("```wbs")!=std::string::npos,"Markdown includes parameter data and WBS examples");
    const auto html=wobble::docs::renderHtml(model,options);expect(html.find("id=\"search\"")!=std::string::npos&&html.find("prefers-color-scheme")!=std::string::npos,"HTML has offline search and responsive theme styles");
    const auto diagnostics=generator.validate(model,true);expect(!diagnostics.empty(),"missing public documentation is reported");
    expect(std::any_of(diagnostics.begin(),diagnostics.end(),[](const auto& item){return item.code=="DOC2001";}),"unresolved cross references are diagnosed");
}

void testOutputFilesAndBuiltins()
{
    auto program=parseSample();if(!program){expect(false,"sample parse for output generation");return;}
    wobble::docs::DocumentationOptions options;options.formats={"all"};options.includeBuiltins=true;
    options.outputDirectory=std::filesystem::temp_directory_path()/"wobblescript-doc-generation-test";
    wobble::docs::DocumentationGenerator generator;const auto model=generator.analyze(*program,options);
    bool mathFound=false;for(const auto& declaration:model.declarations)if(declaration.qualifiedName=="Math"&&declaration.builtin)mathFound=true;
    expect(mathFound,"built-in documentation comes from the standard library catalog");
    std::error_code ec;std::filesystem::remove_all(options.outputDirectory,ec);
    const auto outputs=generator.generate(model,options);expect(outputs.size()>=4,"Markdown pages and offline HTML are generated");
    expect(std::filesystem::is_regular_file(options.outputDirectory/"index.html"),"HTML index is emitted");
    std::ifstream html(options.outputDirectory/"index.html");const std::string contents{std::istreambuf_iterator<char>(html),{}};
    expect(contents.find("Math.Sin")!=std::string::npos,"HTML includes built-in API and searchable content");
    std::filesystem::remove_all(options.outputDirectory,ec);
}
}

int main(){testCommentAssociationAndRendering();testOutputFilesAndBuiltins();if(failures)return 1;std::cout<<"All documentation generator assertions passed.\n";return 0;}
