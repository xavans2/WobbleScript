#include "Lexer/Lexer.hpp"
#include "Parser/AST.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "Diagnostics/Diagnostic.hpp"
#include "Bytecode/BytecodeGenerator.hpp"
#include "Bytecode/BytecodeReader.hpp"
#include "Bytecode/BytecodeWriter.hpp"
#include "Bytecode/Disassembler.hpp"
#include "Optimizer/BytecodeOptimizer.hpp"
#include "../VM/Debugger/DebuggerCLI.hpp"
#include "Modules/ImportResolver.hpp"
#include "Packages/PackageManager.hpp"
#include "Documentation/DocumentationGenerator.hpp"
#include "Formatter/Formatter.hpp"
#include "../VM/VM.hpp"
#include "../Runtime/Input/InputManager.hpp"

#include <filesystem>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <iostream>
#include <iterator>
#include <optional>
#include <regex>
#include <string>
#include <cstdlib>
#include <functional>
#include <sstream>
#include <unordered_set>
#include <vector>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#else
#include <cstdio>
#endif

namespace
{
bool jsonDiagnostics=false;
void emitDiagnostic(std::ostream& output,wobble::DiagnosticSeverity severity,const wobble::Diagnostic& diagnostic)
{if(jsonDiagnostics)wobble::writeDiagnosticJson(output,severity,diagnostic);else wobble::writeDiagnostic(output,severity,diagnostic);}
void emitDiagnostic(std::ostream& output,wobble::DiagnosticSeverity severity,const std::string& code,const std::string& message,const wobble::SourceLocation& location)
{emitDiagnostic(output,severity,wobble::Diagnostic{code,message,location});}

std::filesystem::path locateExecutable(const char* argument)
{
    const std::filesystem::path supplied(argument);
    std::error_code ec;
    if(supplied.has_parent_path()||std::filesystem::exists(supplied))return std::filesystem::absolute(supplied,ec);
    const char* pathValue=std::getenv("PATH");
    if(pathValue)
    {
#ifdef _WIN32
        constexpr char separator=';';
#else
        constexpr char separator=':';
#endif
        std::stringstream paths(pathValue);std::string directory;
        while(std::getline(paths,directory,separator))
        {
            auto candidate=std::filesystem::path(directory)/supplied;
#ifdef _WIN32
            if(!candidate.has_extension())candidate += ".exe";
#endif
            if(std::filesystem::is_regular_file(candidate,ec))return std::filesystem::absolute(candidate,ec);
        }
    }
    return std::filesystem::absolute(supplied,ec);
}

int usage(const char* exe)
{
    std::cerr<<"WobbleScript "<<WOBBLESCRIPT_VERSION<<"\nUsage: "<<exe<<" [lexer|parse|check] <source.wbs> [--json]\n       "<<exe
             <<" compile <source.wbs> [-o output.wbc] [-O0|-O1|-O2|-O3] [--verbose-opt]\n       "<<exe
             <<" build <project-directory|project.wbsproj> [--debug|--release] [-O0|-O1|-O2|-O3]\n       "<<exe
             <<" debug <source.wbs|project-directory|program.wbc>\n       "<<exe
             <<" disassemble <input.wbc>\n       "<<exe<<" run <program.wbc|program.wbs|project-directory> [--memory-stats] [--profile[-all|-functions|-opcodes|-memory|-threads]] [--profile-json <file>]\n       "<<exe
             <<" new <project-name> [--template console|windowed|empty]\n       "<<exe<<" doctor\n       "<<exe<<" clean [project-directory|project.wbsproj]\n       "<<exe<<" --version | --help\n";
    std::cerr<<"       "<<exe<<" docs [generate|check] [source.wbs|project|project.wbsproj|package.wbspkg] [--format markdown|html|all] [-o directory]\n";
    std::cerr<<"       "<<exe<<" format [file.wbs|directory] [--write|--check|--diff|--stdout] [--config file.json]\n";
    std::cerr<<"       "<<exe<<" format --stdin [--config file.json] [--indent-style spaces|tabs] [--indent-width N] [--brace-style allman|kr]\n";
    std::cerr<<"       "<<exe<<" install|add|remove|update|restore|list|search|info|pack|publish|cache|check ...\n";
    return 2;
}

void printWarnings(const std::vector<wobble::Diagnostic>& warnings)
{
    for(const auto& warning:warnings)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Warning,warning);
}

std::filesystem::path templateRoot(const char* executable)
{
    std::error_code ec;
    const auto exe=locateExecutable(executable);
    if(!ec)
    {
        const auto installed=exe.parent_path().parent_path()/"share"/"wobblescript"/"templates";
        if(std::filesystem::is_directory(installed))return installed;
    }
    return WOBBLESCRIPT_SOURCE_TEMPLATE_DIR;
}

int createProject(const char* executable,const std::string& name,const std::string& templateName)
{
    if(!std::regex_match(name,std::regex("[A-Za-z_][A-Za-z0-9_-]*")))
    {std::cerr<<"Project name must start with a letter or underscore and contain only letters, digits, underscores, or hyphens.\n";return 2;}
    if(templateName!="console"&&templateName!="windowed"&&templateName!="empty")
    {std::cerr<<"Unknown template '"<<templateName<<"'. Choose console, windowed, or empty.\n";return 2;}
    const auto destination=std::filesystem::current_path()/name;
    if(std::filesystem::exists(destination)){std::cerr<<"Destination already exists: "<<destination.string()<<'\n';return 1;}
    const auto source=templateRoot(executable)/templateName;
    if(!std::filesystem::is_directory(source)){std::cerr<<"SDK template is missing: "<<source.string()<<'\n';return 1;}
    std::error_code ec;
    std::filesystem::copy(source,destination,std::filesystem::copy_options::recursive,ec);
    if(ec){std::cerr<<"Could not create project: "<<ec.message()<<'\n';return 1;}
    for(const auto& entry:std::filesystem::recursive_directory_iterator(destination))
    {
        if(!entry.is_regular_file())continue;
        std::ifstream in(entry.path(),std::ios::binary);std::string contents{std::istreambuf_iterator<char>(in),{}};
        const std::string token="{{PROJECT_NAME}}";
        for(std::size_t pos=0;(pos=contents.find(token,pos))!=std::string::npos;pos+=name.size())contents.replace(pos,token.size(),name);
        std::ofstream out(entry.path(),std::ios::binary|std::ios::trunc);out<<contents;
        if(!out){std::cerr<<"Could not write project file: "<<entry.path().string()<<'\n';return 1;}
    }
    std::cout<<"Created "<<templateName<<" project at "<<destination.string()<<"\nNext: cd "<<name<<" && wobble build .\n";
    return 0;
}

int doctor(const char* executable)
{
#ifdef _WIN32
    const char* platform="Windows";
#elif __APPLE__
    const char* platform="macOS";
#elif __linux__
    const char* platform="Linux";
#else
    const char* platform="unknown platform";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
    const char* arch="arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    const char* arch="x64";
#else
    const char* arch="unknown architecture";
#endif
    const auto exe=locateExecutable(executable);
    const auto share=exe.parent_path().parent_path()/"share"/"wobblescript";
    std::cout<<"WobbleScript Doctor "<<WOBBLESCRIPT_VERSION<<"\nPlatform: "<<platform<<" / "<<arch
             <<"\nCLI/compiler/WVM: "<<exe.string()<<" (combined executable)\nSDK data: "
             <<(std::filesystem::is_directory(share)?share.string():"not found beside executable")
             <<"\nWBC reader: versions 1-2\nStandard library: built into the compiler/runtime\nWindow backend: "
             <<(wobble::InputManager::windowBackendAvailable()?"SDL2 available":"unavailable (install SDL2 and rebuild to enable Wm windows)")<<'\n';
    if(!std::filesystem::exists(exe)){std::cout<<"Problem: executable path cannot be verified. Check PATH or wobblescript.compilerPath.\n";return 1;}
    if(std::string(platform)=="unknown platform"||std::string(arch)=="unknown architecture")
    {std::cout<<"Problem: this operating system or CPU architecture is not a supported build target.\n";return 1;}
    if(!std::filesystem::is_directory(share)&&!std::filesystem::is_directory(templateRoot(executable)))
    {std::cout<<"Problem: project templates are missing. Reinstall the SDK package.\n";return 1;}
    return 0;
}

int cleanProject(const std::filesystem::path& input)
{
    const bool explicitProject=input.extension()==".wbsproj";
    auto root=explicitProject?input.parent_path():input;
    if(root.empty())root=".";
    if(!std::filesystem::is_directory(root)){std::cerr<<"Project directory not found: "<<root.string()<<'\n';return 1;}
    std::string output;
    auto project=explicitProject?input:root/(root.filename().string()+".wbsproj");
    if(!std::filesystem::exists(project))
        for(const auto& entry:std::filesystem::directory_iterator(root))
            if(entry.is_regular_file()&&entry.path().extension()==".wbsproj"){project=entry.path();break;}
    std::ifstream in(project);
    const bool hasProjectConfiguration=static_cast<bool>(in);
    if(hasProjectConfiguration)
    {
        const std::string json{std::istreambuf_iterator<char>(in),{}};
        std::smatch match;
        if(std::regex_search(json,match,std::regex("\\\"output\\\"\\s*:\\s*\\\"([^\\\"]+)\\\"")))output=match[1].str();
    }
    if(output.empty())output=hasProjectConfiguration?"Build/"+root.filename().string()+".wbc":"Build";
    const std::filesystem::path relativeOutput(output);
    if(relativeOutput.is_absolute()||(!relativeOutput.empty()&&*relativeOutput.begin()==".."))
    {std::cerr<<"Project output path escapes the project directory; refusing to clean it.\n";return 2;}
    const auto target=root/relativeOutput;
    std::error_code ec;
    if(std::filesystem::is_directory(target))
    {
        for(const auto& entry:std::filesystem::directory_iterator(target))
            if(entry.is_regular_file()&&entry.path().extension()==".wbc")std::filesystem::remove(entry.path(),ec);
        if(!ec&&std::filesystem::is_empty(target))std::filesystem::remove(target,ec);
    }
    else if(std::filesystem::exists(target))std::filesystem::remove(target,ec);
    if(ec){std::cerr<<"Could not clean '"<<target.string()<<"': "<<ec.message()<<'\n';return 1;}
    std::cout<<"Cleaned build output: "<<target.string()<<'\n';return 0;
}

std::optional<wobble::Bytecode> compileInput(const std::filesystem::path& path,
                                             const bool includeAllSources,
                                             wobble::ModuleLoadResult* loadedResult=nullptr,
                                             const bool includeDebugInfo=true,
                                             const wobble::OptimizationLevel optimizationLevel=wobble::OptimizationLevel::O0,
                                             wobble::OptimizationStatistics* optimizationStats=nullptr)
{
    wobble::ImportResolver resolver;auto loaded=resolver.load(path,includeAllSources);
    for(const auto& diagnostic:loaded.diagnostics)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,diagnostic);
    if(!loaded.successful())return std::nullopt;
    wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*loaded.program);
    printWarnings(semantic.warnings);
    if(!semantic.successful())
    {
        for(const auto& error:semantic.errors)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,error.code(),error.description(),error.location());
        return std::nullopt;
    }
    wobble::BytecodeGenerator generator;
    auto result=generator.generate(*loaded.program,semantic,loaded.configuration.entry.generic_string(),includeDebugInfo);
    if(optimizationLevel!=wobble::OptimizationLevel::O0||optimizationStats)
    {
        const auto stats=wobble::BytecodeOptimizer::optimize(result,{optimizationLevel});
        if(optimizationStats)*optimizationStats=stats;
    }
    if(loadedResult)*loadedResult=std::move(loaded);
    return result;
}

std::optional<wobble::Bytecode> compileSource(const std::string& path)
{return compileInput(path,false);}

int compileFile(const std::string& input,const std::string& output,
                const wobble::OptimizationLevel optimizationLevel,const bool verboseOptimization)
{
    const auto compilationStart=std::chrono::steady_clock::now();
    wobble::OptimizationStatistics stats;
    const bool reportOptimization=optimizationLevel!=wobble::OptimizationLevel::O0||verboseOptimization;
    auto bytecode=compileInput(input,false,nullptr,true,optimizationLevel,reportOptimization?&stats:nullptr);if(!bytecode)return 1;
    if(reportOptimization)stats.compilationMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-compilationStart).count();
    wobble::BytecodeWriter::writeFile(*bytecode,output);
    std::cout<<"Compiled "<<input<<" -> "<<output<<'\n';
    if(reportOptimization)
        std::cout<<wobble::BytecodeOptimizer::formatReport(stats,verboseOptimization);
    return 0;
}

int runFile(const std::string& path,const bool showMemoryStats,const bool enableProfile,
            const wobble::ProfileDisplayOptions profileSections,const std::string& profileJsonPath)
{
    wobble::Bytecode bytecode;
    const std::filesystem::path sourcePath(path);
    if(std::filesystem::is_directory(sourcePath)||sourcePath.extension()==".wbsproj")
    {
        auto compiled=compileInput(sourcePath,true);if(!compiled)return 1;bytecode=std::move(*compiled);
    }
    else if(sourcePath.extension()==".wbs")
    {
        auto compiled=compileSource(path);if(!compiled)return 1;bytecode=std::move(*compiled);
    }
    else if(std::filesystem::path(path).extension()==".wbc")
        bytecode=wobble::BytecodeReader::readFile(path);
    else
    {std::cerr<<"run expects a .wbs source file or .wbc bytecode file.\n";return 2;}
    wobble::VMOptions options;options.enableProfiler=enableProfile;
    wobble::VirtualMachine machine(std::move(bytecode),std::cin,std::cout,options);
    const auto writeProfile=[&]
    {
        const auto profile=machine.profilerReport();
        if(!profile)return;
        if(!profileJsonPath.empty())
        {
            std::ofstream json(profileJsonPath,std::ios::binary);
            if(!json)throw std::runtime_error("Could not create profiler JSON output: "+profileJsonPath);
            json<<wobble::profileReportJson(*profile);
            if(!json)throw std::runtime_error("Could not write profiler JSON output: "+profileJsonPath);
        }
        std::cerr<<wobble::formatProfileReport(*profile,profileSections);
        if(!profileJsonPath.empty())std::cerr<<"Profile JSON written to "<<profileJsonPath<<'\n';
    };
    try{static_cast<void>(machine.run());}
    catch(...){writeProfile();throw;}
    writeProfile();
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

int buildProject(const std::filesystem::path& path,const std::string& configuration,
                 const wobble::OptimizationLevel optimizationLevel,const bool verboseOptimization)
{
    const auto compilationStart=std::chrono::steady_clock::now();
    wobble::ModuleLoadResult project;
    wobble::OptimizationStatistics stats;
    const bool reportOptimization=optimizationLevel!=wobble::OptimizationLevel::O0||verboseOptimization;
    auto bytecode=compileInput(path,true,&project,configuration!="release",optimizationLevel,reportOptimization?&stats:nullptr);if(!bytecode)return 1;
    if(reportOptimization)stats.compilationMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-compilationStart).count();
    auto output=project.projectRoot/project.configuration.output;
    std::error_code ec;std::filesystem::create_directories(output.parent_path(),ec);
    if(ec){wobble::writeDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"E3007","Could not create project output directory: "+ec.message(),{output.string(),1,1});return 1;}
    wobble::BytecodeWriter::writeFile(*bytecode,output);
    std::cout<<"WobbleScript Compiler\n\n"
             <<"Project: "<<project.configuration.name<<" ("<<configuration<<")\n"
             <<"Files discovered: "<<project.sourceFiles.size()<<'\n'
             <<"Modules resolved: "<<project.modulesResolved<<'\n'
             <<"Dependencies: ";
    std::size_t dependencyCount=0;for(const auto& module:project.program->modules)dependencyCount+=module->dependencies.size();
    std::cout<<dependencyCount<<"\n\nLexer:       OK\nParser:      OK\nSemantic:    OK\nBytecode:    OK\n\nBuild successful.\nOutput: "<<output.string()<<'\n';
    if(reportOptimization)
        std::cout<<wobble::BytecodeOptimizer::formatReport(stats,verboseOptimization);
    return 0;
}

std::optional<std::string> documentationJsonString(const std::string& json,const std::string& key)
{
    const std::regex expression("\\\""+key+"\\\"\\s*:\\s*\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"");std::smatch match;
    if(!std::regex_search(json,match,expression))return std::nullopt;
    std::string value=match[1].str();std::string decoded;decoded.reserve(value.size());
    for(std::size_t i=0;i<value.size();++i)if(value[i]=='\\'&&i+1<value.size()){const char c=value[++i];decoded+=c=='n'?'\n':c=='t'?'\t':c; }else decoded+=value[i];
    return decoded;
}

std::optional<bool> documentationJsonBool(const std::string& json,const std::string& key)
{
    const std::regex expression("\\\""+key+"\\\"\\s*:\\s*(true|false)");std::smatch match;
    if(!std::regex_search(json,match,expression))return std::nullopt;return match[1].str()=="true";
}

std::vector<std::string> documentationJsonArray(const std::string& json,const std::string& key)
{
    const std::regex expression("\\\""+key+"\\\"\\s*:\\s*\\[([^\\]]*)\\]");std::smatch match;
    if(!std::regex_search(json,match,expression))return {};
    const std::string contents=match[1].str();const std::regex stringExpression("\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"");
    std::vector<std::string> values;for(std::sregex_iterator it(contents.begin(),contents.end(),stringExpression),end;it!=end;++it)values.push_back((*it)[1].str());return values;
}

std::vector<std::pair<std::string,std::string>> documentationJsonObject(const std::string& json,const std::string& key)
{
    const std::regex objectExpression("\\\""+key+"\\\"\\s*:\\s*\\{([^}]*)\\}");std::smatch object;
    if(!std::regex_search(json,object,objectExpression))return {};
    const std::string contents=object[1].str();const std::regex pairExpression("\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"\\s*:\\s*\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"");
    std::vector<std::pair<std::string,std::string>> values;
    for(std::sregex_iterator it(contents.begin(),contents.end(),pairExpression),end;it!=end;++it)values.emplace_back((*it)[1].str(),(*it)[2].str());
    return values;
}

bool documentationPathExcluded(const std::filesystem::path& file,const std::filesystem::path& root,
                               const std::vector<std::string>& patterns)
{
    const auto relative=std::filesystem::relative(file,root).generic_string();
    for(const auto& pattern:patterns)
    {
        std::string expression="(^|.*/)";
        for(const char ch:pattern)
        {
            if(ch=='*')expression+=".*";
            else if(ch=='?')expression+='.';
            else {if(std::string(".\\+()[]{}^$|").find(ch)!=std::string::npos)expression+='\\';expression+=ch;}
        }
        expression+='$';
        if(std::regex_match(relative,std::regex(expression)))return true;
    }
    return false;
}

bool loadDocumentationConfiguration(const std::filesystem::path& root,const std::filesystem::path& explicitConfig,
                                    wobble::docs::DocumentationOptions& options)
{
    auto file=explicitConfig;
    if(file.empty())
        for(const auto& candidate:{root/"wbsdoc.json",root/".wbsdoc.json"})if(std::filesystem::is_regular_file(candidate)){file=candidate;break;}
    if(file.empty())return true;
    std::ifstream input(file,std::ios::binary);if(!input){std::cerr<<"Could not read documentation config: "<<file.string()<<'\n';return false;}
    const std::string json{std::istreambuf_iterator<char>(input),{}};
    if(const auto value=documentationJsonString(json,"projectName"))options.projectName=*value;
    if(const auto value=documentationJsonString(json,"description"))options.description=*value;
    if(const auto value=documentationJsonString(json,"version"))options.version=*value;
    if(const auto value=documentationJsonString(json,"author"))options.author=*value;
    if(const auto value=documentationJsonString(json,"homepage"))options.homepage=*value;
    if(const auto value=documentationJsonString(json,"theme"))options.theme=*value;
    if(const auto value=documentationJsonString(json,"outputDirectory"))options.outputDirectory=*value;
    if(const auto value=documentationJsonString(json,"template"))options.templatePath=file.parent_path()/(*value);
    if(const auto value=documentationJsonBool(json,"includePrivate"))options.includePrivate=*value;
    if(const auto value=documentationJsonBool(json,"warnUndocumented"))options.warnUndocumented=*value;
    if(const auto value=documentationJsonBool(json,"includeBuiltins"))options.includeBuiltins=*value;
    if(const auto value=documentationJsonBool(json,"validateExamples"))options.validateExamples=*value;
    const auto formats=documentationJsonArray(json,"formats");if(!formats.empty())options.formats=formats;
    options.includedNamespaces=documentationJsonArray(json,"includeNamespaces");
    options.navigation=documentationJsonArray(json,"navigation");
    for(const auto& item:documentationJsonArray(json,"sourceDirectories"))options.sourceDirectories.emplace_back(item);
    options.excludePatterns=documentationJsonArray(json,"exclude");
    return true;
}

std::unique_ptr<wobble::Program> parseDocumentationSources(const std::filesystem::path& root,
                                                            const std::vector<std::filesystem::path>& sources)
{
    auto program=std::make_unique<wobble::Program>(wobble::SourceLocation{root.string(),1,1});
    for(const auto& file:sources)
    {
        std::ifstream input(file,std::ios::binary);
        if(!input){std::cerr<<"Could not read source file: "<<file.string()<<'\n';return nullptr;}
        const std::string source{std::istreambuf_iterator<char>(input),{}};
        try
        {
            wobble::Lexer lexer(source,file.string());wobble::Parser parser(lexer.tokenize());auto parsed=parser.parse();
            if(!parsed.successful())
            {for(const auto& error:parsed.errors)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"DOC_PARSE",error.description(),error.location());return nullptr;}
            if(auto relative=std::filesystem::relative(file,root);!relative.empty())
            {
                auto module=std::make_unique<wobble::ModuleDeclaration>(wobble::SourceLocation{file.string(),1,1});
                module->name=relative.replace_extension().generic_string();std::replace(module->name.begin(),module->name.end(),'/','.');module->filePath=file.string();
                program->modules.push_back(std::move(module));
            }
            for(auto& declaration:parsed.program->declarations)program->declarations.push_back(std::move(declaration));
        }
        catch(const wobble::LexerError& error)
        {emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"DOC_PARSE",error.description(),{error.filename(),error.line(),error.column()});return nullptr;}
    }
    return program;
}

int documentationCommand(int argc,char* argv[])
{
    int optionStart=2;std::string action="generate";
    if(argc>2&&(std::string(argv[2])=="generate"||std::string(argv[2])=="check"||std::string(argv[2])=="serve"))action=argv[optionStart++];
    if(action=="serve"){std::cerr<<"docs serve is not available; open docs/index.html in a browser for the offline preview.\n";return 2;}
    std::filesystem::path input=".";std::filesystem::path configFile;bool inputSet=false,checkExamples=false;
    bool formatExplicit=false,outputExplicit=false,templateExplicit=false,privateExplicit=false,builtinsExplicit=false,warnExplicit=false;
    std::string cliFormat;std::filesystem::path cliOutput,cliTemplate;
    wobble::docs::DocumentationOptions options;
    for(int i=optionStart;i<argc;++i)
    {
        const std::string value=argv[i];
        if(value=="--format"&&i+1<argc){cliFormat=argv[++i];options.formats={cliFormat};formatExplicit=true;}
        else if((value=="-o"||value=="--output")&&i+1<argc){cliOutput=argv[++i];options.outputDirectory=cliOutput;outputExplicit=true;}
        else if(value=="--config"&&i+1<argc)configFile=argv[++i];
        else if(value=="--template"&&i+1<argc){cliTemplate=argv[++i];options.templatePath=cliTemplate;templateExplicit=true;}
        else if(value=="--include-private"){options.includePrivate=true;privateExplicit=true;}
        else if(value=="--builtins"){options.includeBuiltins=true;builtinsExplicit=true;}
        else if(value=="--sdk"){options.includeBuiltins=true;builtinsExplicit=true;}
        else if(value=="--warn-undocumented"){options.warnUndocumented=true;warnExplicit=true;}
        else if(value=="--check-examples")checkExamples=true;
        else if(!value.empty()&&value[0]=='-'){std::cerr<<"Unknown docs option: "<<value<<'\n';return 2;}
        else if(!inputSet){input=value;inputSet=true;}
        else return usage(argv[0]);
    }
    std::error_code ec;const auto absoluteInput=std::filesystem::absolute(input,ec);if(ec){std::cerr<<ec.message()<<'\n';return 1;}
    std::filesystem::path root=std::filesystem::is_directory(absoluteInput)?absoluteInput:absoluteInput.parent_path();
    if(!loadDocumentationConfiguration(root,configFile,options))return 1;
    if(formatExplicit)options.formats={cliFormat};
    if(outputExplicit)options.outputDirectory=cliOutput;
    if(templateExplicit)options.templatePath=cliTemplate;
    if(privateExplicit)options.includePrivate=true;
    if(builtinsExplicit)options.includeBuiltins=true;
    if(warnExplicit)options.warnUndocumented=true;
    if(options.formats.empty()||std::any_of(options.formats.begin(),options.formats.end(),[](const auto& format){return format!="all"&&format!="markdown"&&format!="html";}))
    {std::cerr<<"Documentation format must be markdown, html, or all.\n";return 2;}
    checkExamples=checkExamples||options.validateExamples;
    if(options.outputDirectory.is_relative())options.outputDirectory=root/options.outputDirectory;
    if(!options.templatePath.empty()&&options.templatePath.is_relative())options.templatePath=root/options.templatePath;
    std::unique_ptr<wobble::Program> program;
    std::vector<std::filesystem::path> sourceFiles;
    auto manifestPath=absoluteInput;
    if(std::filesystem::is_directory(absoluteInput))
    {
        manifestPath=absoluteInput/"package.wbspkg";
        if(!std::filesystem::is_regular_file(manifestPath))
            for(const auto& entry:std::filesystem::directory_iterator(absoluteInput,ec))
                if(entry.is_regular_file()&&entry.path().extension()==".wbspkg"){manifestPath=entry.path();break;}
    }
    const bool package=std::filesystem::is_regular_file(manifestPath)&&manifestPath.extension()==".wbspkg";
    if(absoluteInput.extension()==".wbs"||package)
    {
        if(package)
        {
            std::ifstream manifest(manifestPath,std::ios::binary);const std::string text{std::istreambuf_iterator<char>(manifest),{}};
            if(const auto name=documentationJsonString(text,"name");name&&options.projectName=="WobbleScript")options.projectName=*name;
            if(const auto version=documentationJsonString(text,"version");version&&options.version.empty())options.version=*version;
            if(const auto description=documentationJsonString(text,"description");description&&options.description.empty())options.description=*description;
            if(const auto author=documentationJsonString(text,"author");author&&options.author.empty())options.author=*author;
            if(const auto homepage=documentationJsonString(text,"documentation");homepage&&options.homepage.empty())options.homepage=*homepage;
            const auto dependencies=documentationJsonObject(text,"dependencies");
            if(!dependencies.empty()){options.description+="\n\nPackage dependencies: ";for(std::size_t i=0;i<dependencies.size();++i){if(i)options.description+=", ";options.description+=dependencies[i].first+" "+dependencies[i].second;}}
            root=manifestPath.parent_path();std::vector<std::filesystem::path> roots;
            for(auto directory:options.sourceDirectories)roots.push_back(directory.is_absolute()?directory:root/directory);
            if(roots.empty()){const auto src=root/"src";roots.push_back(std::filesystem::is_directory(src)?src:root);}
            for(const auto& sourceRoot:roots)
                for(std::filesystem::recursive_directory_iterator it(sourceRoot,ec),end;it!=end&&!ec;it.increment(ec))
                    if(it->is_regular_file()&&it->path().extension()==".wbs"&&!documentationPathExcluded(it->path(),root,options.excludePatterns))sourceFiles.push_back(it->path());
            std::sort(sourceFiles.begin(),sourceFiles.end());
            if(sourceFiles.empty()){std::cerr<<"Package contains no .wbs source files.\n";return 1;}
            if(std::filesystem::is_regular_file(root/"README.md"))
            {std::ifstream readme(root/"README.md",std::ios::binary);options.description+="\n\n"+std::string(std::istreambuf_iterator<char>(readme),{});}
        }
        else sourceFiles.push_back(absoluteInput);
        program=parseDocumentationSources(root,sourceFiles);
    }
    else if(absoluteInput.extension()==".wbsproj"||std::filesystem::is_regular_file(root/"project.wbsproj")||std::filesystem::is_directory(absoluteInput))
    {
        wobble::ImportResolver resolver;auto loaded=resolver.load(absoluteInput,true);
        for(const auto& diagnostic:loaded.diagnostics)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,diagnostic);
        if(!loaded.successful())return 1;
        if(options.projectName=="WobbleScript")options.projectName=loaded.configuration.name;
        if(options.version.empty())options.version=loaded.configuration.version;root=loaded.projectRoot;
        program=std::move(loaded.program);
    }
    else {std::cerr<<"docs expects a .wbs source, project directory, .wbsproj, or package.wbspkg.\n";return 2;}
    if(!program)return 1;
    for(auto& directory:options.sourceDirectories)if(directory.is_relative())directory=root/directory;
    if(options.projectName=="WobbleScript")options.projectName=root.filename().string();
    wobble::docs::DocumentationGenerator generator;const auto model=generator.analyze(*program,options);
    const auto diagnostics=generator.validate(model,options.warnUndocumented||action=="check");
    for(const auto& diagnostic:diagnostics)
    {
        wobble::Diagnostic converted{diagnostic.code,diagnostic.message,diagnostic.location};
        emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Warning,converted);
    }
    bool invalidExample=false;
    if(checkExamples)
    {
        std::function<void(const std::vector<wobble::docs::DocumentationDeclaration>&)> validateExamples;
        validateExamples=[&](const auto& declarations)
        {
            for(const auto& declaration:declarations)
            {
                for(std::size_t i=0;i<declaration.examples.size();++i)
                {
                    const std::string wrapped="namespace __DocumentationExample { void Example() {\n"+declaration.examples[i]+"\n} }";
                    wobble::Lexer lexer(wrapped,"<documentation-example>");wobble::Parser parser(lexer.tokenize());auto parsed=parser.parse();
                    if(!parsed.successful())
                    {
                        invalidExample=true;
                        for(const auto& error:parsed.errors)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"DOC3001",error.description(),error.location());
                        continue;
                    }
                    wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*parsed.program);
                    if(!semantic.successful())
                    {
                        invalidExample=true;
                        for(const auto& error:semantic.errors)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,error.code(),error.description(),error.location());
                    }
                }
                validateExamples(declaration.children);
            }
        };
        validateExamples(model.declarations);
    }
    if(action=="check")
    {
        std::cout<<"Documentation check: "<<diagnostics.size()<<" finding(s).\n";
        return invalidExample||std::any_of(diagnostics.begin(),diagnostics.end(),[](const auto& d){return d.code=="DOC2001";})?1:0;
    }
    if(invalidExample)return 1;
    try
    {
        const auto files=generator.generate(model,options);
        for(const auto& file:files)std::cout<<"Generated "<<file.string()<<'\n';
        std::cout<<"Documented declarations: ";
        std::function<std::size_t(const std::vector<wobble::docs::DocumentationDeclaration>&)> count=[&](const auto& declarations){std::size_t n=0;for(const auto& item:declarations){++n;n+=count(item.children);}return n;};
        std::cout<<count(model.declarations)<<"\n";
    }
    catch(const std::exception& error){std::cerr<<"Documentation generation failed: "<<error.what()<<'\n';return 1;}
    return 0;
}

int debugProgram(const std::filesystem::path& path)
{
    wobble::Bytecode bytecode;std::string defaultSource;
    if(path.extension()==".wbc")
    {
        bytecode=wobble::BytecodeReader::readFile(path);
        if(bytecode.entryFunctionId<bytecode.functions.size()&&bytecode.debugInfoEnabled&&
           bytecode.entryFunctionId<bytecode.functionSourceFiles.size())
        {
            const auto file=bytecode.functionSourceFiles[bytecode.entryFunctionId];
            if(file<bytecode.stringTable.size())defaultSource=bytecode.stringTable[file];
        }
        if(!std::filesystem::exists(defaultSource)&&bytecode.debugInfoEnabled)
        {
            const auto useExistingSource=[&](const std::uint32_t id)
            {
                if(id<bytecode.stringTable.size()&&std::filesystem::exists(bytecode.stringTable[id]))
                {defaultSource=bytecode.stringTable[id];return true;}
                return false;
            };
            bool found=false;
            for(const auto& module:bytecode.debugModules)
                if(useExistingSource(module.sourceFile)){found=true;break;}
            if(!found)for(const auto file:bytecode.functionSourceFiles)
                if(useExistingSource(file)){found=true;break;}
        }
    }
    else
    {
        wobble::ModuleLoadResult project;
        const bool isProject=std::filesystem::is_directory(path)||path.extension()==".wbsproj";
        auto compiled=compileInput(path,isProject,&project,true);if(!compiled)return 1;bytecode=std::move(*compiled);
        defaultSource=isProject?(project.projectRoot/project.configuration.entry).string():std::filesystem::absolute(path).string();
    }
    return wobble::DebuggerCLI::run(std::move(bytecode),std::move(defaultSource),std::cin,std::cout);
}

std::filesystem::path findFormatConfig(const std::filesystem::path& target)
{
    auto directory = std::filesystem::is_directory(target) ? target : target.parent_path();
    if (directory.empty()) directory = ".";
    while (!directory.empty())
    {
        for (const auto* name : {".wobbleformat.json", "wobbleformat.json"})
        {
            const auto candidate = directory / name;
            if (std::filesystem::is_regular_file(candidate)) return candidate;
        }
        const auto parent = directory.parent_path();
        if (parent == directory) break;
        directory = parent;
    }
    return {};
}

bool writeTextAtomically(const std::filesystem::path& destination, const std::string& text)
{
    const auto temporary = destination.string() + ".wobble-format.tmp." +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!output) { std::error_code ignored; std::filesystem::remove(temporary, ignored); return false; }
    }
#ifdef _WIN32
    const auto source = std::filesystem::path(temporary).wstring();
    const auto target = destination.wstring();
    if (MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    std::error_code ignored; std::filesystem::remove(temporary, ignored); return false;
#else
    if (std::rename(temporary.c_str(), destination.string().c_str()) == 0) return true;
    std::error_code ignored; std::filesystem::remove(temporary, ignored); return false;
#endif
}

void printSimpleDiff(const std::filesystem::path& path, const std::string& before, const std::string& after)
{
    if (before == after) return;
    std::cout << "--- " << path.generic_string() << "\n+++ " << path.generic_string() << " (formatted)\n@@\n";
    std::istringstream oldLines(before), newLines(after);
    std::string line;
    while (std::getline(oldLines, line)) std::cout << '-' << line << '\n';
    while (std::getline(newLines, line)) std::cout << '+' << line << '\n';
}

int formatCommand(const int argc, char* argv[])
{
    bool checkOnly = false, preview = false, write = true, standardInput = false;
    std::filesystem::path explicitConfig;
    std::vector<std::filesystem::path> targets;
    wobble::FormatterOptions commandOptions;
    for (int i = 2; i < argc; ++i)
    {
        const std::string argument = argv[i];
        if (argument == "--check") { checkOnly = true; write = false; }
        else if (argument == "--write") write = true;
        else if (argument == "--stdout") write = false;
        else if (argument == "--diff") { preview = true; write = false; }
        else if (argument == "--stdin") { standardInput = true; write = false; }
        else if (argument == "--config" && i + 1 < argc) explicitConfig = argv[++i];
        else if (argument == "--indent-style" && i + 1 < argc)
        {
            const std::string style = argv[++i];
            if (style == "tabs") commandOptions.indentStyle = wobble::IndentStyle::Tabs;
            else if (style == "spaces") commandOptions.indentStyle = wobble::IndentStyle::Spaces;
            else { std::cerr << "--indent-style must be spaces or tabs.\n"; return 2; }
        }
        else if (argument == "--brace-style" && i + 1 < argc)
        {
            const std::string style = argv[++i];
            if (style == "allman") commandOptions.braceStyle = wobble::BraceStyle::Allman;
            else if (style == "kr") commandOptions.braceStyle = wobble::BraceStyle::KAndR;
            else { std::cerr << "--brace-style must be allman or kr.\n"; return 2; }
        }
        else if ((argument == "--indent-width" || argument == "--max-line-length" || argument == "--base-indent") && i + 1 < argc)
        {
            const std::string value = argv[++i];
            try
            {
                const auto number = static_cast<std::size_t>(std::stoul(value));
                if (argument == "--indent-width") commandOptions.indentWidth = number;
                else if (argument == "--max-line-length") commandOptions.maxLineLength = number;
                else commandOptions.baseIndent = number;
            }
            catch (...) { std::cerr << "Invalid numeric formatter option: " << value << '\n'; return 2; }
        }
        else if (argument == "--wrap-lines") commandOptions.wrapLines = true;
        else if (argument == "--no-final-newline") commandOptions.finalNewline = false;
        else if (argument.starts_with('-')) { std::cerr << "Unknown format option: " << argument << '\n'; return 2; }
        else targets.emplace_back(argument);
    }
    if (standardInput && !targets.empty()) { std::cerr << "format --stdin does not accept file paths.\n"; return 2; }
    if (!standardInput && targets.empty()) targets.emplace_back(".");

    auto loadOptions = [&](const std::filesystem::path& target)
    {
        auto options = commandOptions;
        auto config = explicitConfig;
        if (config.empty()) config = findFormatConfig(target);
        if (!config.empty())
        {
            std::ifstream input(config, std::ios::binary);
            if (!input) throw std::runtime_error("Could not read formatter config: " + config.string());
            const std::string json{std::istreambuf_iterator<char>(input), {}};
            options = wobble::Formatter::loadOptions(json, options);
        }
        return options;
    };
    if (standardInput)
    {
        const std::string source{std::istreambuf_iterator<char>(std::cin), {}};
        const auto options = loadOptions(std::filesystem::current_path());
        const auto formatted = wobble::Formatter::format(source, "<stdin>", options);
        if (!formatted.successful()) { for (const auto& error : formatted.errors) std::cerr << error << '\n'; return 2; }
        std::cout << formatted.text;
        return 0;
    }

    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& target : targets)
    {
        if (!std::filesystem::exists(target)) { std::cerr << "Format target not found: " << target.string() << '\n'; return 2; }
        if (std::filesystem::is_regular_file(target))
        {
            if (target.extension() == ".wbs") files.push_back(target);
            else { std::cerr << "Format target must be a .wbs file or directory: " << target.string() << '\n'; return 2; }
        }
        else if (std::filesystem::is_directory(target))
        {
            const auto skip = [](const std::filesystem::path& path)
            {
                const auto name = path.filename().string();
                return name == ".git" || name == "build" || name == "Build" || name == "out" || name == "node_modules" || name == "packages";
            };
            std::filesystem::recursive_directory_iterator iterator(target, std::filesystem::directory_options::skip_permission_denied, ec), end;
            while (!ec && iterator != end)
            {
                if (iterator->is_directory(ec) && skip(iterator->path())) { iterator.disable_recursion_pending(); iterator.increment(ec); continue; }
                if (iterator->is_regular_file(ec) && iterator->path().extension() == ".wbs") files.push_back(iterator->path());
                iterator.increment(ec);
            }
            if (ec) { std::cerr << "Could not scan format directory: " << ec.message() << '\n'; return 2; }
        }
    }
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    bool changed = false;
    for (const auto& file : files)
    {
        std::ifstream input(file, std::ios::binary);
        if (!input) { std::cerr << "Could not read " << file.string() << '\n'; return 2; }
        const std::string source{std::istreambuf_iterator<char>(input), {}};
        wobble::FormatResult formatted;
        try { formatted = wobble::Formatter::format(source, file.string(), loadOptions(file)); }
        catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 2; }
        if (!formatted.successful()) { std::cerr << "Could not format " << file.string() << ":\n"; for (const auto& error : formatted.errors) std::cerr << error << '\n'; return 2; }
        if (formatted.text == source) continue;
        changed = true;
        if (preview) printSimpleDiff(file, source, formatted.text);
        else if (checkOnly) std::cout << "Needs formatting: " << file.string() << '\n';
        else if (write)
        {
            if (!writeTextAtomically(file, formatted.text)) { std::cerr << "Could not safely replace " << file.string() << '\n'; return 2; }
            std::cout << "Formatted " << file.string() << '\n';
        }
        else std::cout << formatted.text;
    }
    if (checkOnly && changed) return 1;
    if (!changed && !checkOnly && !preview) std::cout << "All WobbleScript files are formatted.\n";
    return 0;
}
}

int main(const int argc,char* argv[])
{
    try
    {
        if(argc==2&&(std::string(argv[1])=="--version"||std::string(argv[1])=="-v"))
        {std::cout<<"WobbleScript "<<WOBBLESCRIPT_VERSION<<"\n";return 0;}
        if(argc==2&&(std::string(argv[1])=="--help"||std::string(argv[1])=="-h"))return usage(argv[0])==2?0:0;
        if(argc>=2)
        {
            const std::string command=argv[1];
            static const std::unordered_set<std::string> packageCommands={"install","add","remove","update","restore","list","search","info","pack","publish","cache"};
            if(packageCommands.contains(command)||(command=="check"&&argc==2)||(command=="new"&&argc>=3&&std::string(argv[2])=="package"))
            {
                std::vector<std::string> arguments;
                for(int i=1;i<argc;++i)arguments.emplace_back(argv[i]);
                return wobble::packages::PackageManager{}.run(arguments);
            }
        }
        if(argc>=2&&std::string(argv[1])=="format")return formatCommand(argc,argv);
        if(argc>=2&&std::string(argv[1])=="doctor")return argc==2?doctor(argv[0]):usage(argv[0]);
        if(argc>=2&&std::string(argv[1])=="docs")return documentationCommand(argc,argv);
        if(argc>=3&&std::string(argv[1])=="new")
        {
            std::string selected="console";
            for(int i=3;i<argc;++i)
            {if(std::string(argv[i])=="--template"&&i+1<argc)selected=argv[++i];else return usage(argv[0]);}
            return createProject(argv[0],argv[2],selected);
        }
        if(argc==2&&std::string(argv[1])=="clean")return cleanProject(".");
        if(argc==3&&std::string(argv[1])=="clean")return cleanProject(argv[2]);
        if(argc>=3&&std::string(argv[1])=="build")
        {
            std::string configuration="debug";
            std::optional<wobble::OptimizationLevel> selectedLevel;
            bool verboseOptimization=false;
            for(int i=3;i<argc;++i)
            {
                const std::string option=argv[i];
                if(option=="--debug")configuration="debug";
                else if(option=="--release")configuration="release";
                else if(option=="--verbose-opt")verboseOptimization=true;
                else if(option.size()==3&&option[0]=='-'&&option[1]=='O')selectedLevel=wobble::BytecodeOptimizer::parseLevel(option.substr(1));
                else return usage(argv[0]);
            }
            const auto level=selectedLevel.value_or(configuration=="release"?wobble::OptimizationLevel::O2:wobble::OptimizationLevel::O0);
            return buildProject(argv[2],configuration,level,verboseOptimization);
        }
        if(argc==3&&std::string(argv[1])=="debug")return debugProgram(argv[2]);
        if(argc>=3&&std::string(argv[1])=="compile")
        {
            std::string output=std::filesystem::path(argv[2]).replace_extension(".wbc").string();
            auto level=wobble::OptimizationLevel::O0;bool verboseOptimization=false;
            for(int i=3;i<argc;++i)
            {
                const std::string option=argv[i];
                if(option=="-o"&&i+1<argc)output=argv[++i];
                else if(option=="--verbose-opt")verboseOptimization=true;
                else if(option.size()==3&&option[0]=='-'&&option[1]=='O')level=wobble::BytecodeOptimizer::parseLevel(option.substr(1));
                else return usage(argv[0]);
            }
            return compileFile(argv[2],output,level,verboseOptimization);
        }
        if(argc==3&&std::string(argv[1])=="disassemble")
        {const auto code=wobble::BytecodeReader::readFile(argv[2]);wobble::Disassembler::write(code,std::cout);return 0;}
        if(argc>=3&&std::string(argv[1])=="run")
        {
            bool stats=false,profile=false,profileSelectorSeen=false;
            wobble::ProfileDisplayOptions sections;
            std::string profileJson;
            for(int i=3;i<argc;++i)
            {
                const std::string option=argv[i];
                if(option=="--memory-stats")stats=true;
                else if(option=="--profile"||option=="--profile-all")
                {profile=true;profileSelectorSeen=false;sections={true,true,true,true};}
                else if(option=="--profile-functions"||option=="--profile-opcodes"||option=="--profile-memory"||option=="--profile-threads")
                {
                    profile=true;
                    if(!profileSelectorSeen){sections={false,false,false,false};profileSelectorSeen=true;}
                    if(option=="--profile-functions")sections.functions=true;
                    else if(option=="--profile-opcodes")sections.opcodes=true;
                    else if(option=="--profile-memory")sections.memory=true;
                    else sections.threads=true;
                }
                else if(option=="--profile-json"&&i+1<argc){profile=true;profileJson=argv[++i];}
                else if(option.rfind("--profile-json=",0)==0){profile=true;profileJson=option.substr(15);}
                else return usage(argv[0]);
            }
            if(profile&&!profileSelectorSeen&&sections.functions==false&&sections.opcodes==false&&sections.memory==false&&sections.threads==false)
                sections={true,true,true,true};
            return runFile(argv[2],stats,profile,sections,profileJson);
        }

        std::string command="lexer";int path=1;
        if(argc>=3&&(std::string(argv[1])=="lexer"||std::string(argv[1])=="parse"||std::string(argv[1])=="check"))
        {command=argv[1];path=2;if(command=="check"&&argc==4&&std::string(argv[3])=="--json")jsonDiagnostics=true;else if(argc!=3)return usage(argv[0]);}
        else if(argc!=2)return usage(argv[0]);
        std::ifstream file(argv[path],std::ios::binary);if(!file){emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"IO001","Could not read source file.",{argv[path],1,1});return 1;}
        const std::string source{std::istreambuf_iterator<char>(file),{}};wobble::Lexer lexer(source,argv[path]);auto tokens=lexer.tokenize();
        if(command=="lexer"){for(const auto& token:tokens)std::cout<<token.toString()<<'\n';return 0;}
        wobble::Parser parser(std::move(tokens));auto parsed=parser.parse();
        if(!parsed.successful())
        {if(command=="parse")std::cout<<wobble::printAst(*parsed.program);for(const auto& error:parsed.errors)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"PARSE",error.description(),error.location());return 1;}
        if(command=="parse"){std::cout<<wobble::printAst(*parsed.program);return 0;}
        if(command=="check")
        {
            if(!compileInput(argv[path],false))return 1;
            if(!jsonDiagnostics)std::cout<<"Semantic analysis completed successfully.\nNo semantic errors found.\n";return 0;
        }
        wobble::SemanticAnalyzer analyzer;const auto semantic=analyzer.analyze(*parsed.program);
        printWarnings(semantic.warnings);
        if(!semantic.successful()){for(const auto& error:semantic.errors)emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,error.code(),error.description(),error.location());return 1;}
        std::cout<<"Semantic analysis completed successfully.\nNo semantic errors found.\n";return 0;
    }
    catch(const wobble::LexerError& error)
    {emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"LEXER",error.description(),{error.filename(),error.line(),error.column()});return 1;}
    catch(const wobble::RuntimeError& error)
    {emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"RUNTIME",error.description(),error.location());return 1;}
    catch(const wobble::BytecodeError& error)
    {emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"BYTECODE",error.description,error.location);return 1;}
    catch(const std::exception& error)
    {emitDiagnostic(std::cerr,wobble::DiagnosticSeverity::Error,"CLI",error.what(),{});return 1;}
}
