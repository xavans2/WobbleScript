#include "ImportResolver.hpp"

#include "../Lexer/Lexer.hpp"
#include "../Parser/Parser.hpp"

#include <algorithm>
#include <fstream>
#include <functional>
#include <iterator>
#include <regex>
#include <set>
#include <sstream>
#include <unordered_set>

namespace wobble
{
namespace
{
std::string normalizePath(const std::filesystem::path& path)
{
    std::error_code ec;
    auto value=std::filesystem::weakly_canonical(path,ec);
    if(ec)value=std::filesystem::absolute(path,ec).lexically_normal();
    return value.generic_string();
}

std::vector<std::string> splitDotted(const std::string& value)
{
    std::vector<std::string> result;std::size_t begin=0;
    while(begin<value.size())
    {const auto end=value.find('.',begin);result.push_back(value.substr(begin,end==std::string::npos?end:end-begin));if(end==std::string::npos)break;begin=end+1;}
    return result;
}

std::string unescapeJson(std::string value)
{
    std::string out;out.reserve(value.size());
    for(std::size_t i=0;i<value.size();++i)
    {
        if(value[i]=='\\'&&i+1<value.size())
        {const char next=value[++i];switch(next){case 'n':out+='\n';break;case 'r':out+='\r';break;case 't':out+='\t';break;case '"':out+='"';break;case '\\':out+='\\';break;case '/':out+='/';break;default:out+=next;break;}}
        else out+=value[i];
    }
    return out;
}

std::optional<std::string> jsonString(const std::string& json,const std::string& key)
{
    const std::regex expression("\\\""+key+"\\\"\\s*:\\s*\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"");
    std::smatch match;if(!std::regex_search(json,match,expression))return std::nullopt;return unescapeJson(match[1].str());
}

std::vector<std::string> jsonArray(const std::string& json,const std::string& key)
{
    const std::regex keyExpression("\\\""+key+"\\\"\\s*:\\s*\\[");std::smatch keyMatch;
    if(!std::regex_search(json,keyMatch,keyExpression))return {};
    const auto start=static_cast<std::size_t>(keyMatch.position()+keyMatch.length());const auto end=json.find(']',start);if(end==std::string::npos)return {};
    const std::string contents=json.substr(start,end-start);const std::regex stringExpression("\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"");
    std::vector<std::string> result;for(std::sregex_iterator it(contents.begin(),contents.end(),stringExpression),last;it!=last;++it)result.push_back(unescapeJson((*it)[1].str()));return result;
}

std::unordered_map<std::string,std::string> jsonObjectScalars(const std::string& json,const std::string& key)
{
    std::unordered_map<std::string,std::string> result;
    const std::regex keyExpression("\\\""+key+"\\\"\\s*:\\s*\\{");std::smatch match;
    if(!std::regex_search(json,match,keyExpression))return result;
    const auto begin=static_cast<std::size_t>(match.position()+match.length());
    const auto end=json.find('}',begin);if(end==std::string::npos)return result;
    const auto object=json.substr(begin,end-begin);
    const std::regex pairExpression("\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"\\s*:\\s*(\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"|true|false|-?[0-9]+(?:\\.[0-9]+)?)");
    for(std::sregex_iterator it(object.begin(),object.end(),pairExpression),last;it!=last;++it)
    {
        const auto keyValue=unescapeJson((*it)[1].str());
        const auto value=(*it)[2].str().front()=='"'?unescapeJson((*it)[3].str()):(*it)[2].str();
        result.emplace(keyValue,value);
    }
    return result;
}

std::string namespaceFrom(const std::vector<std::unique_ptr<Declaration>>& declarations,const std::string& prefix={})
{
    for(const auto& declaration:declarations)if(declaration)
    {
        if(const auto* ns=dynamic_cast<const NamespaceDeclaration*>(declaration.get()))
            return prefix.empty()?ns->name:prefix+"."+ns->name;
    }
    return prefix;
}

bool containsNamespacePath(const std::vector<std::unique_ptr<Declaration>>& declarations,
                           const std::string& target,const std::string& prefix={})
{
    for(const auto& declaration:declarations)if(const auto* ns=dynamic_cast<const NamespaceDeclaration*>(declaration.get()))
    {
        const std::string full=prefix.empty()?ns->name:prefix+"."+ns->name;
        if(full==target||containsNamespacePath(ns->declarations,target,full))return true;
    }
    return false;
}

void findImports(std::vector<ImportDeclaration*>& imports,std::vector<UsingDeclaration*>& usings,
                 const std::vector<std::unique_ptr<Declaration>>& declarations)
{
    for(const auto& declaration:declarations)if(declaration)
    {
        if(auto* import=dynamic_cast<ImportDeclaration*>(declaration.get()))imports.push_back(import);
        else if(auto* usingDecl=dynamic_cast<UsingDeclaration*>(declaration.get()))usings.push_back(usingDecl);
        else if(auto* ns=dynamic_cast<NamespaceDeclaration*>(declaration.get()))findImports(imports,usings,ns->declarations);
    }
}
} // namespace

bool ImportResolver::readConfiguration(const std::filesystem::path& projectFile,
                                       ProjectConfiguration& configuration,
                                       std::vector<Diagnostic>& diagnostics) const
{
    std::ifstream input(projectFile,std::ios::binary);
    if(!input){diagnostics.push_back({"E3007","Project configuration file could not be read.",{projectFile.string(),1,1}});return false;}
    const std::string json{std::istreambuf_iterator<char>(input),{}};
    if(json.empty()||json.find('{')==std::string::npos||json.rfind('}')==std::string::npos)
    {diagnostics.push_back({"E3007","Invalid project configuration: expected a JSON object.",{projectFile.string(),1,1}});return false;}
    const auto name=jsonString(json,"name"),version=jsonString(json,"version"),entry=jsonString(json,"entry"),output=jsonString(json,"output");
    if(!name||name->empty()||!entry||entry->empty())
    {diagnostics.push_back({"E3007","Project configuration requires non-empty 'name' and 'entry' strings.",{projectFile.string(),1,1}});return false;}
    configuration.name=*name;configuration.version=version.value_or("26.0.5");configuration.entry=*entry;
    configuration.output=output.value_or("Build/"+configuration.name+".wbc");
    for(const auto& directory:jsonArray(json,"sourceDirectories"))configuration.sourceDirectories.emplace_back(directory);
    if(configuration.sourceDirectories.empty())configuration.sourceDirectories.emplace_back(".");
    configuration.dependencyConstraints=jsonObjectScalars(json,"dependencies");
    if(!configuration.dependencyConstraints.empty())
        for(const auto& [name,_]:configuration.dependencyConstraints)configuration.dependencies.push_back(name);
    const auto moduleDependencies=jsonArray(json,"moduleDependencies");
    if(!moduleDependencies.empty())configuration.dependencies.insert(configuration.dependencies.end(),moduleDependencies.begin(),moduleDependencies.end());
    else if(configuration.dependencyConstraints.empty())configuration.dependencies=jsonArray(json,"dependencies");
    configuration.compilerSettings=jsonObjectScalars(json,"compiler");
    configuration.fromProjectFile=true;
    return true;
}

bool ImportResolver::parseModule(const std::filesystem::path& inputPath,std::vector<Diagnostic>& diagnostics)
{
    const auto file=std::filesystem::path(normalizePath(inputPath));const std::string key=file.generic_string();
    std::error_code ec;const auto size=std::filesystem::file_size(file,ec);if(ec)
    {diagnostics.push_back({"E3008","Source file could not be found or read.",{key,1,1}});return false;}
    const auto modified=std::filesystem::last_write_time(file,ec);
    if(auto cached=cache_.find(key);cached!=cache_.end()&&cached->second.program&&cached->second.size==size&&cached->second.modified==modified)return true;
    std::ifstream input(file,std::ios::binary);if(!input)
    {diagnostics.push_back({"E3008","Source file could not be read.",{key,1,1}});return false;}
    const std::string source{std::istreambuf_iterator<char>(input),{}};
    try
    {
        Lexer lexer(source,key);Parser parser(lexer.tokenize());auto parsed=parser.parse();
        if(!parsed.successful())
        {for(const auto& error:parsed.errors)diagnostics.push_back({"PARSE",error.description(),error.location()});return false;}
        ParsedModule unit;unit.path=file;unit.program=std::move(parsed.program);unit.modified=modified;unit.size=size;unit.loaded=true;
        cache_[key]=std::move(unit);return true;
    }
    catch(const LexerError& error)
    {diagnostics.push_back({"LEXER",error.description(),{key,error.line(),error.column()}});return false;}
}

std::string ImportResolver::moduleName(const std::filesystem::path& file,const std::filesystem::path& root) const
{
    std::error_code ec;auto relative=std::filesystem::relative(file,root,ec);if(ec)relative=file.filename();
    relative.replace_extension();std::string result=relative.generic_string();std::replace(result.begin(),result.end(),'/','.');
    return result;
}

std::string ImportResolver::declaredNamespace(const Program& program) const
{return namespaceFrom(program.declarations);}

bool ImportResolver::isBuiltin(const std::string& name) const
{
    static const std::unordered_set<std::string> builtins={"Core","Math","Mm","Wm","UI","InputManager","Input","String"};
    return builtins.contains(name);
}

std::optional<ImportResolver::ResolvedImport> ImportResolver::resolvePath(
    const std::string& dottedPath,const std::filesystem::path& importer,
    const std::vector<std::filesystem::path>& roots,const bool allowSymbolTail) const
{
    const auto parts=splitDotted(dottedPath);if(parts.empty())return std::nullopt;
    // Installed packages use their manifest entry point and participate in the existing module graph.
    if(!parts.front().empty())
    {
        std::set<std::string> packageParents;
        auto parent=std::filesystem::path(normalizePath(importer)).parent_path();
        for(unsigned depth=0;depth<8&&!parent.empty();++depth,parent=parent.parent_path())
        {
            parent=std::filesystem::path(normalizePath(parent));
            if(!packageParents.insert(parent.generic_string()).second)continue;
            const auto packageDirectory=parent/"packages"/parts.front();
            std::error_code ec;
            if(!std::filesystem::is_directory(packageDirectory,ec))continue;
            std::string lockedVersion;
            const auto lockFile=parent/"wobble.lock";
            if(std::filesystem::is_regular_file(lockFile,ec))
            {
                std::ifstream lockInput(lockFile,std::ios::binary);const std::string lock{std::istreambuf_iterator<char>(lockInput),{}};
                const auto escaped=std::regex_replace(parts.front(),std::regex(R"([.^$|()\[\]{}*+?\\])"),R"(\$&)");
                const std::regex versionPattern("\\\""+escaped+"\\\"\\s*:\\s*\\{\\s*\\\"version\\\"\\s*:\\s*\\\"([^\\\"]+)\\\"");
                std::smatch versionMatch;if(std::regex_search(lock,versionMatch,versionPattern))lockedVersion=versionMatch[1].str();
                else continue; // A project lock is authoritative; unlisted packages must not be loaded.
            }
            else continue; // Packages are only exposed to compilation through an explicit lock file.
            for(const auto& version:std::filesystem::directory_iterator(packageDirectory,ec))
            {
                if(!version.is_directory())continue;
                if(version.path().filename()!=lockedVersion)continue;
                const std::vector<std::filesystem::path> manifests={version.path()/(parts.front()+".wbspkg"),version.path()/"package.wbspkg",version.path()/"manifest.wbspkg"};
                for(const auto& manifest:manifests)
                {
                    if(!std::filesystem::is_regular_file(manifest,ec))continue;
                    std::ifstream input(manifest,std::ios::binary);const std::string contents{std::istreambuf_iterator<char>(input),{}};
                    const auto entry=jsonString(contents,"entry").value_or("src/"+parts.front()+".wbs");
                    const auto entryPath=std::filesystem::path(entry);
                    if(entryPath.is_absolute()||std::find(entryPath.begin(),entryPath.end(),"..")!=entryPath.end())continue;
                    const auto source=version.path()/entryPath;
                    if(!std::filesystem::is_regular_file(source,ec))continue;
                    std::string symbol;for(std::size_t i=1;i<parts.size();++i){if(!symbol.empty())symbol+='.';symbol+=parts[i];}
                    return ResolvedImport{std::filesystem::path(normalizePath(source)),parts.front(),symbol};
                }
            }
        }
    }
    std::vector<std::filesystem::path> searchRoots{importer.parent_path()};
    searchRoots.insert(searchRoots.end(),roots.begin(),roots.end());
    std::set<std::string> seenRoots;
    for(auto& root:searchRoots)
    {
        root=std::filesystem::path(normalizePath(root));if(!seenRoots.insert(root.generic_string()).second)continue;
        const std::size_t minimum=allowSymbolTail?1:parts.size();
        for(std::size_t count=parts.size();count>=minimum;--count)
        {
            std::filesystem::path relative;
            for(std::size_t i=0;i<count;++i)relative/=parts[i];
            std::vector<std::filesystem::path> candidates={root/(relative.string()+".wbs"),root/relative/ (parts[count-1]+".wbs")};
            for(const auto& candidate:candidates)
            {
                std::error_code ec;if(!std::filesystem::is_regular_file(candidate,ec))continue;
                std::string symbol;for(std::size_t i=count;i<parts.size();++i){if(!symbol.empty())symbol+='.';symbol+=parts[i];}
                return ResolvedImport{std::filesystem::path(normalizePath(candidate)),relative.generic_string(),symbol};
            }
            if(count==minimum)break;
        }
    }
    return std::nullopt;
}

void ImportResolver::resolveImports(ModuleLoadResult& result,
                                    const std::vector<std::filesystem::path>& roots,
                                    const std::vector<std::filesystem::path>& initialFiles)
{
    std::vector<std::filesystem::path> order;std::unordered_set<std::string> enqueued;
    for(const auto& file:initialFiles){const auto key=normalizePath(file);if(enqueued.insert(key).second){if(parseModule(file,result.diagnostics))order.emplace_back(key);}}
    for(std::size_t index=0;index<order.size();++index)
    {
        const auto path=order[index];if(!parseModule(path,result.diagnostics))continue;
        auto& unit=cache_.at(path.generic_string());
        unit.dependencyFiles.clear();
        if(unit.name.empty())unit.name=moduleName(path,result.projectRoot);
        std::vector<ImportDeclaration*> imports;std::vector<UsingDeclaration*> usings;
        findImports(imports,usings,unit.program->declarations);
        const auto enqueue=[&](const std::filesystem::path& file,const SourceLocation& location)
        {
            const auto key=normalizePath(file);if(enqueued.insert(key).second)
            {if(parseModule(file,result.diagnostics))order.emplace_back(key);}
            else if(!cache_.contains(key))result.diagnostics.push_back({"E3008","Imported source file could not be loaded.",location});
            if(cache_.contains(key)&&std::none_of(unit.dependencyFiles.begin(),unit.dependencyFiles.end(),[&](const auto& dependency){return normalizePath(dependency)==key;}))
                unit.dependencyFiles.emplace_back(key);
        };
        for(ImportDeclaration* import:imports)
        {
            if(!import)continue;
            const auto first=splitDotted(import->path).front();
            if(isBuiltin(first))
            {import->targetKind=ImportTargetKind::Builtin;import->resolvedModule=import->path;continue;}
            const auto resolved=resolvePath(import->path,path,roots,true);
            if(!resolved)
            {result.diagnostics.push_back({"E3001","Module or import target '"+import->path+"' was not found.",import->location});continue;}
            import->resolvedFile=resolved->file.generic_string();import->resolvedModule=resolved->module;import->resolvedSymbol=resolved->symbol;
            import->targetKind=resolved->symbol.empty()?ImportTargetKind::Module:ImportTargetKind::Symbol;
            enqueue(resolved->file,import->location);
            if(const auto target=cache_.find(import->resolvedFile);target!=cache_.end()&&target->second.program)
            {
                const auto ns=declaredNamespace(*target->second.program);import->resolvedNamespace=ns.empty()?resolved->module:ns;
                if(!import->resolvedSymbol.empty())
                {
                    const std::string namespaceTarget=import->resolvedNamespace+"."+import->resolvedSymbol;
                    if(containsNamespacePath(target->second.program->declarations,namespaceTarget))
                    {import->targetKind=ImportTargetKind::Namespace;import->resolvedNamespace=namespaceTarget;import->resolvedSymbol.clear();}
                }
            }
        }
        for(UsingDeclaration* usingDecl:usings)
        {
            if(!usingDecl)continue;
            if(isBuiltin(splitDotted(usingDecl->name).front()))continue;
            const auto resolved=resolvePath(usingDecl->name,path,roots,true);
            if(resolved)enqueue(resolved->file,usingDecl->location);
        }
        if(path.generic_string()==normalizePath(result.projectRoot/result.configuration.entry))
            for(const auto& dependency:result.configuration.dependencies)
                if(const auto resolved=resolvePath(dependency,path,roots,false))
                    enqueue(resolved->file,{(result.projectRoot/"project.wbsproj").string(),1,1});
    }

    std::unordered_map<std::string,std::size_t> moduleOwners;
    for(const auto& file:order)
    {
        const auto found=cache_.find(file.generic_string());if(found==cache_.end()||!found->second.program)continue;
        const auto name=moduleName(file,result.projectRoot);
        if(const auto [it,inserted]=moduleOwners.emplace(name,result.sourceFiles.size());!inserted&&
           normalizePath(result.sourceFiles[it->second])!=file.generic_string())
            result.diagnostics.push_back({"E3006","Duplicate module declaration '"+name+"' from multiple source files.",{file.string(),1,1}});
        if(std::none_of(result.sourceFiles.begin(),result.sourceFiles.end(),[&](const auto& existing){return normalizePath(existing)==file.generic_string();}))result.sourceFiles.push_back(file);
    }

    std::unordered_map<std::string,int> visitState;std::vector<std::string> visitStack;std::vector<std::filesystem::path> sorted;
    std::function<void(const std::filesystem::path&)> visit=[&](const std::filesystem::path& file)
    {
        const auto key=normalizePath(file);if(visitState[key]==2)return;
        if(visitState[key]==1)return;
        visitState[key]=1;visitStack.push_back(key);
        const auto found=cache_.find(key);
        if(found!=cache_.end()&&found->second.program)
        {
            std::vector<ImportDeclaration*> imports;std::vector<UsingDeclaration*> usings;findImports(imports,usings,found->second.program->declarations);
            for(const auto& dependency:found->second.dependencyFiles)
            {
                const auto child=normalizePath(dependency);
                if(visitState[child]==1)
                {
                    std::ostringstream chain;const auto start=std::find(visitStack.begin(),visitStack.end(),child);
                    for(auto it=start;it!=visitStack.end();++it){if(it!=start)chain<<" -> ";chain<<std::filesystem::path(*it).stem().string();}
                    chain<<" -> "<<std::filesystem::path(child).stem().string();
                    SourceLocation location{key,1,1};
                    for(const auto* import:imports)if(import&&!import->resolvedFile.empty()&&normalizePath(import->resolvedFile)==child){location=import->location;break;}
                    for(const auto* usingDecl:usings)if(usingDecl){const auto resolved=resolvePath(usingDecl->name,file,roots,true);if(resolved&&normalizePath(resolved->file)==child){location=usingDecl->location;break;}}
                    result.diagnostics.push_back({"E3010","Circular module dependency detected: "+chain.str()+".",location});
                }
                else visit(child);
            }
        }
        visitStack.pop_back();visitState[key]=2;sorted.push_back(file);
    };
    auto rootsSorted=order;std::sort(rootsSorted.begin(),rootsSorted.end());
    for(const auto& file:rootsSorted)visit(file);

    auto program=std::make_unique<Program>(SourceLocation{result.configuration.entry.string(),1,1});
    std::unordered_set<std::string> moduleNames;
    for(const auto& file:sorted)
    {
        const auto key=normalizePath(file);auto found=cache_.find(key);if(found==cache_.end()||!found->second.program)continue;
        const std::string module=moduleName(file,result.projectRoot);if(!moduleNames.insert(module).second)continue;
        auto metadata=std::make_unique<ModuleDeclaration>(SourceLocation{key,1,1});metadata->name=module;metadata->filePath=key;metadata->nameSpace=declaredNamespace(*found->second.program);
        for(const auto& dependency:found->second.dependencyFiles)
            metadata->dependencies.push_back(moduleName(dependency,result.projectRoot));
        std::sort(metadata->dependencies.begin(),metadata->dependencies.end());metadata->dependencies.erase(std::unique(metadata->dependencies.begin(),metadata->dependencies.end()),metadata->dependencies.end());
        program->modules.push_back(std::move(metadata));
        for(auto& declaration:found->second.program->declarations)program->declarations.push_back(std::move(declaration));
    }
    result.modulesResolved=program->modules.size();result.program=std::move(program);
}

ModuleLoadResult ImportResolver::load(const std::filesystem::path& input,const bool includeAllProjectSources)
{
    cache_.clear();ModuleLoadResult result;std::filesystem::path inputPath=input;
    std::error_code ec;
    if(std::filesystem::is_directory(inputPath,ec))
    {
        result.projectRoot=std::filesystem::path(normalizePath(inputPath));
        const auto projectFile=result.projectRoot/"project.wbsproj";
        if(std::filesystem::exists(projectFile))
        {if(!readConfiguration(projectFile,result.configuration,result.diagnostics))return result;}
        else
        {
            result.configuration.fromProjectFile=false;result.configuration.name=result.projectRoot.filename().string();
            result.configuration.entry="Main.wbs";result.configuration.sourceDirectories={"."};result.configuration.output="Build/"+result.configuration.name+".wbc";
        }
    }
    else if(inputPath.extension()==".wbsproj")
    {
        const auto projectFile=std::filesystem::path(normalizePath(inputPath));result.projectRoot=projectFile.parent_path();
        if(!readConfiguration(projectFile,result.configuration,result.diagnostics))return result;
    }
    else
    {
        inputPath=std::filesystem::path(normalizePath(inputPath));result.projectRoot=inputPath.parent_path();
        result.configuration.name=inputPath.stem().string();result.configuration.entry=inputPath.filename();
        result.configuration.sourceDirectories={"."};result.configuration.output=inputPath.filename().replace_extension(".wbc");
    }
    std::vector<std::filesystem::path> roots;
    for(const auto& directory:result.configuration.sourceDirectories)
    {
        const auto path=std::filesystem::path(normalizePath(result.projectRoot/directory));
        if(!std::filesystem::is_directory(path))result.diagnostics.push_back({"E3007","Configured source directory does not exist: '"+directory.generic_string()+"'.",{(result.projectRoot/"project.wbsproj").string(),1,1}});
        else roots.push_back(path);
    }
    if(roots.empty())roots.push_back(result.projectRoot);
    const auto entryPath=std::filesystem::path(normalizePath(result.projectRoot/result.configuration.entry));
    if(!std::filesystem::is_regular_file(entryPath))
    {result.diagnostics.push_back({"E3009","Project entry source file does not exist: '"+result.configuration.entry.generic_string()+"'.",{result.projectRoot.string(),1,1}});return result;}
    std::vector<std::filesystem::path> initialFiles{entryPath};
    for(const auto& dependency:result.configuration.dependencies)
    {
        const auto resolved=resolvePath(dependency,entryPath,roots,false);
        if(!resolved)
        {result.diagnostics.push_back({"E3001","Configured dependency '"+dependency+"' was not found in the project's source directories.",{(result.projectRoot/"project.wbsproj").string(),1,1}});continue;}
        initialFiles.push_back(resolved->file);
    }
    if(includeAllProjectSources||inputPath.extension()==".wbsproj"||std::filesystem::is_directory(input))
    {
        initialFiles.clear();
        for(const auto& root:roots)
        {
            std::vector<std::filesystem::path> discovered;
            for(std::filesystem::recursive_directory_iterator it(root,ec),end;it!=end&&!ec;it.increment(ec))
                if(it->is_regular_file()&&it->path().extension()==".wbs")discovered.push_back(std::filesystem::path(normalizePath(it->path())));
            std::sort(discovered.begin(),discovered.end());initialFiles.insert(initialFiles.end(),discovered.begin(),discovered.end());
        }
        if(std::find_if(initialFiles.begin(),initialFiles.end(),[&](const auto& f){return normalizePath(f)==entryPath.generic_string();})==initialFiles.end())initialFiles.push_back(entryPath);
        std::sort(initialFiles.begin(),initialFiles.end());
    }
    if(!result.diagnostics.empty())return result;
    resolveImports(result,roots,initialFiles);
    if(result.program&&!result.configuration.dependencies.empty())
    {
        const auto entryKey=normalizePath(entryPath);
        for(const auto& module:result.program->modules)if(normalizePath(module->filePath)==entryKey)
        {
            for(const auto& dependency:result.configuration.dependencies)
                if(const auto resolved=resolvePath(dependency,entryPath,roots,false))
                {
                    const auto name=moduleName(resolved->file,result.projectRoot);
                    if(std::find(module->dependencies.begin(),module->dependencies.end(),name)==module->dependencies.end())
                        module->dependencies.push_back(name);
                }
            std::sort(module->dependencies.begin(),module->dependencies.end());
            break;
        }
    }
    return result;
}
} // namespace wobble
