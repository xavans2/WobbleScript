#include "SemanticAnalyzer.hpp"
#include "../../Runtime/Input/KeyCodes.hpp"
#include "../../Library/StandardLibrary.hpp"

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <utility>

namespace wobble
{
namespace
{
constexpr const char* UnknownType = "<unknown>";

std::vector<std::string> splitQualifiedName(const std::string& name)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start < name.size())
    {
        const std::size_t separator = name.find('.', start);
        const std::size_t end = separator == std::string::npos ? name.size() : separator;
        if (end > start)
        {
            parts.emplace_back(name.substr(start, end - start));
        }
        if (separator == std::string::npos)
        {
            break;
        }
        start = separator + 1;
    }
    return parts;
}

bool isFunctionKind(const SymbolKind kind) noexcept
{
    return kind == SymbolKind::Function || kind == SymbolKind::Method;
}

bool isVariableLike(const SymbolKind kind) noexcept
{
    return kind == SymbolKind::Variable || kind == SymbolKind::Constant ||
           kind == SymbolKind::Parameter || kind == SymbolKind::Field;
}

std::string typeDescription(const std::string& type)
{
    return type.empty() ? "<unknown>" : type;
}
bool compatiblePointerCreation(const std::string& target,const Expression* expression)
{
    if(!TypeSystem::isPointer(target))return false;
    const auto* creation=dynamic_cast<const NewExpression*>(expression);
    return creation&&!creation->pointerAllocation&&creation->typeName==TypeSystem::pointerElementType(target);
}
} // namespace

SemanticResult SemanticAnalyzer::analyze(const Program& program)
{
    reset();
    globalScope_ = std::make_unique<Scope>(ScopeKind::Global, "global");
    currentScope_ = globalScope_.get();
    mmImported_=containsMmImport(program.declarations);
    inputManagerImported_=containsInputManagerImport(program.declarations);
    std::unordered_set<std::string> imported;
    const auto validateImports=[&](const auto& self,const std::vector<std::unique_ptr<Declaration>>& declarations)->void
    {
        for(const auto& declaration:declarations)if(declaration)
        {
            if(const auto* usingDecl=dynamic_cast<const UsingDeclaration*>(declaration.get()))
            {
                if(usingDecl->name=="Mm"||usingDecl->name=="InputManager"||usingDecl->name=="Input"||usingDecl->name=="Wm"||usingDecl->name=="UI"||usingDecl->name=="Math"||usingDecl->name=="String")
                    imported.insert(usingDecl->name);
            }
            if(const auto* import=dynamic_cast<const ImportDeclaration*>(declaration.get()))
            {const auto parts=splitQualifiedName(import->path);if(!parts.empty()&&(parts.front()=="Mm"||parts.front()=="InputManager"||parts.front()=="Input"||parts.front()=="Wm"||parts.front()=="UI"||parts.front()=="Math"||parts.front()=="String"))imported.insert(parts.front());}
            if(const auto* space=dynamic_cast<const NamespaceDeclaration*>(declaration.get()))self(self,space->declarations);
        }
    };
    validateImports(validateImports,program.declarations);
    inputManagerImported_=inputManagerImported_||imported.contains("Input");
    wmImported_=imported.contains("Wm");
    registerBuiltins();
    registerMathBuiltins();
    if(imported.contains("String"))
    {Scope* stringScope=globalScope_->createChild(ScopeKind::Namespace,"String");Symbol ns;ns.name="String";ns.kind=SymbolKind::Namespace;ns.dataType="String";ns.location={"<builtin>",1,1};ns.associatedScope=stringScope;static_cast<void>(globalScope_->define(std::move(ns)));}
    if(mmImported_)registerMmBuiltins();
    if(inputManagerImported_)registerInputBuiltins();
    if(imported.contains("Wm")||imported.contains("UI"))registerWmBuiltins();
    registerDeclarations(program.declarations, *globalScope_);
    processImports(program.declarations);
    analyzeDeclarations(program.declarations, *globalScope_);
    currentScope_ = nullptr;
    return SemanticResult{std::move(errors_),std::move(warnings_)};
}

void SemanticAnalyzer::registerWmBuiltins()
{
    const auto makeNamespace=[&](Scope& parent,const std::string& name)
    {Scope* scope=parent.createChild(ScopeKind::Namespace,name);Symbol ns;ns.name=name;ns.kind=SymbolKind::Namespace;ns.dataType=name;ns.location={"<builtin>",1,1};ns.associatedScope=scope;static_cast<void>(parent.define(std::move(ns)));return scope;};
    Scope* wm=makeNamespace(*globalScope_,"Wm");
    Scope* ui=makeNamespace(*globalScope_,"UI");
    for(const auto& entry:StandardLibrary::functions())if(entry.module=="Wm")
    {
        Scope* destination=entry.nameSpace=="Wm"?wm:ui;
        Symbol symbol;symbol.name=std::string(entry.name);symbol.kind=SymbolKind::Function;symbol.returnType=std::string(entry.returnType);symbol.location={"<builtin>",1,1};
        for(std::size_t i=0;i<entry.parameterTypes.size();++i)symbol.parameters.push_back({"arg"+std::to_string(i),std::string(entry.parameterTypes[i]),{"<builtin>",1,1}});
        static_cast<void>(destination->define(std::move(symbol)));
    }
}

void SemanticAnalyzer::reset()
{
    globalScope_.reset();
    currentScope_ = nullptr;
    currentClassScope_ = nullptr;
    currentFunction_ = nullptr;
    mmImported_ = false;
    inputManagerImported_ = false;
    wmImported_ = false;
    currentSourceFile_.clear();
    loopDepth_ = 0;
    errors_.clear();
    warnings_.clear();
    reportedErrors_.clear();
    namespaceScopes_.clear();
    classScopes_.clear();
    functionSymbols_.clear();
    variableSymbols_.clear();
}

bool SemanticAnalyzer::containsMmImport(const std::vector<std::unique_ptr<Declaration>>& declarations)const
{
    for(const auto& declaration:declarations)if(declaration)
    {
        if(const auto* usingDecl=dynamic_cast<const UsingDeclaration*>(declaration.get());usingDecl&&usingDecl->name=="Mm")return true;
        if(const auto* import=dynamic_cast<const ImportDeclaration*>(declaration.get());import&&import->path=="Mm")return true;
        if(const auto* space=dynamic_cast<const NamespaceDeclaration*>(declaration.get());space&&containsMmImport(space->declarations))return true;
    }
    return false;
}

bool SemanticAnalyzer::containsInputManagerImport(const std::vector<std::unique_ptr<Declaration>>& declarations)const
{
    for(const auto& declaration:declarations)if(declaration)
    {
        if(const auto* usingDecl=dynamic_cast<const UsingDeclaration*>(declaration.get());usingDecl&&usingDecl->name=="InputManager")return true;
        if(const auto* import=dynamic_cast<const ImportDeclaration*>(declaration.get());import&&import->path=="InputManager")return true;
        if(const auto* space=dynamic_cast<const NamespaceDeclaration*>(declaration.get());space&&containsInputManagerImport(space->declarations))return true;
    }
    return false;
}

void SemanticAnalyzer::registerBuiltins()
{
    Scope* coreScope=globalScope_->createChild(ScopeKind::Namespace,"Core");
    Symbol coreNamespace;coreNamespace.name="Core";coreNamespace.kind=SymbolKind::Namespace;
    coreNamespace.dataType="Core";coreNamespace.location={"<builtin>",1,1};coreNamespace.associatedScope=coreScope;
    static_cast<void>(globalScope_->define(std::move(coreNamespace)));
    for(const auto& entry:StandardLibrary::functions())
    {
        if(entry.module!="Core")continue;
        Symbol symbol;
        symbol.name = std::string(entry.name);
        symbol.kind = SymbolKind::Function;
        symbol.returnType = std::string(entry.returnType);
        symbol.location = SourceLocation{"<builtin>", 1, 1};
        for(std::size_t i=0;i<entry.parameterTypes.size();++i)
            symbol.parameters.push_back({"arg"+std::to_string(i),std::string(entry.parameterTypes[i]),{"<builtin>",1,1}});
        symbol.variadic = entry.variadic;
        static_cast<void>(coreScope->define(symbol));
        static_cast<void>(globalScope_->define(std::move(symbol)));
    }
}

void SemanticAnalyzer::registerMathBuiltins()
{
    Scope* scope=globalScope_->createChild(ScopeKind::Namespace,"Math");
    Symbol ns;ns.name="Math";ns.kind=SymbolKind::Namespace;ns.dataType="Math";ns.location={"<builtin>",1,1};ns.associatedScope=scope;
    static_cast<void>(globalScope_->define(std::move(ns)));
    for(const auto& entry:StandardLibrary::functions())if(entry.module=="Math")
    {
        Symbol symbol;symbol.name=std::string(entry.name);symbol.kind=SymbolKind::Function;symbol.returnType=std::string(entry.returnType);symbol.location={"<builtin>",1,1};
        for(std::size_t i=0;i<entry.parameterTypes.size();++i)symbol.parameters.push_back({"arg"+std::to_string(i),std::string(entry.parameterTypes[i]),{"<builtin>",1,1}});
        static_cast<void>(scope->define(std::move(symbol)));
    }
}

void SemanticAnalyzer::registerInputBuiltins()
{
    const auto makeNamespace=[&](const std::string& name)
    {
        Scope* scope=globalScope_->createChild(ScopeKind::Namespace,name);
        Symbol ns;ns.name=name;ns.kind=SymbolKind::Namespace;ns.dataType=name;ns.location={"<builtin>",1,1};ns.associatedScope=scope;
        static_cast<void>(globalScope_->define(std::move(ns)));return scope;
    };
    Scope* manager=makeNamespace("InputManager");
    Scope* input=makeNamespace("Input");
    Scope* codes=makeNamespace("KeyCode");
    for(const auto& entry:StandardLibrary::functions())if(entry.module=="InputManager")
    {
        Scope* destination=entry.nameSpace=="InputManager"?manager:input;
        Symbol symbol;symbol.name=std::string(entry.name);symbol.kind=SymbolKind::Function;symbol.returnType=std::string(entry.returnType);symbol.location={"<builtin>",1,1};
        for(std::size_t i=0;i<entry.parameterTypes.size();++i)symbol.parameters.push_back({"arg"+std::to_string(i),std::string(entry.parameterTypes[i]),{"<builtin>",1,1}});
        static_cast<void>(destination->define(symbol));
        if(entry.nameSpace=="InputManager"&&(entry.name=="key"||entry.name=="WaitForInput"))static_cast<void>(globalScope_->define(std::move(symbol)));
    }
    for(const auto& [name,value]:KeyCode::Constants)
    {
        if(name.empty())continue;
        Symbol symbol;symbol.name=std::string(name);symbol.kind=SymbolKind::Constant;symbol.dataType="int";symbol.isConstant=true;
        symbol.location={"<builtin>",1,1};symbol.returnType=std::to_string(value);static_cast<void>(codes->define(std::move(symbol)));
    }
}

void SemanticAnalyzer::registerMmBuiltins()
{
    Scope* scope=globalScope_->createChild(ScopeKind::Namespace,"Mm");
    Symbol ns;ns.name="Mm";ns.kind=SymbolKind::Namespace;ns.dataType="Mm";ns.location={"<builtin>",1,1};ns.associatedScope=scope;
    static_cast<void>(globalScope_->define(std::move(ns)));
    for(const auto& entry:StandardLibrary::functions())if(entry.module=="Mm")
    {Symbol symbol;symbol.name=std::string(entry.name);symbol.kind=SymbolKind::Function;symbol.returnType=std::string(entry.returnType);symbol.location={"<builtin>",1,1};static_cast<void>(scope->define(std::move(symbol)));}
}

void SemanticAnalyzer::registerDeclarations(
    const std::vector<std::unique_ptr<Declaration>>& declarations, Scope& scope)
{
    for (const auto& declaration : declarations)
    {
        if (declaration)
        {
            registerDeclaration(*declaration, scope);
        }
    }
}

void SemanticAnalyzer::registerDeclaration(const Declaration& declaration, Scope& scope)
{
    if (const auto* nameSpace = dynamic_cast<const NamespaceDeclaration*>(&declaration))
    {
        registerNamespace(*nameSpace, scope);
    }
    else if (const auto* classDeclaration = dynamic_cast<const ClassDeclaration*>(&declaration))
    {
        registerClass(*classDeclaration, scope);
    }
    else if (const auto* function = dynamic_cast<const FunctionDeclaration*>(&declaration))
    {
        registerFunction(*function, scope, scope.kind() == ScopeKind::Class);
    }
    else if (const auto* variable = dynamic_cast<const VariableDeclaration*>(&declaration))
    {
        registerVariable(*variable, scope, scope.kind() == ScopeKind::Class);
    }
}

Scope* SemanticAnalyzer::getNamespaceScope(const std::string& dottedName, Scope& parentScope,
                                          const SourceLocation& location)
{
    Scope* scope = &parentScope;
    for (const std::string& part : splitQualifiedName(dottedName))
    {
        Symbol* existing = scope->lookupLocal(part);
        if (existing != nullptr)
        {
            if (existing->kind != SymbolKind::Namespace || existing->associatedScope == nullptr)
            {
                report("SEM3001", "Duplicate declaration '" + part + "'.", location);
                return nullptr;
            }
            scope = existing->associatedScope;
            continue;
        }

        Scope* child = scope->createChild(ScopeKind::Namespace, part);
        Symbol symbol;
        symbol.name = part;
        symbol.kind = SymbolKind::Namespace;
        symbol.dataType = part;
        symbol.location = location;
        symbol.associatedScope = child;
        static_cast<void>(scope->define(std::move(symbol)));
        scope = child;
    }
    return scope;
}

void SemanticAnalyzer::registerNamespace(const NamespaceDeclaration& declaration,
                                         Scope& parentScope)
{
    Scope* namespaceScope = getNamespaceScope(declaration.name, parentScope, declaration.location);
    if (namespaceScope == nullptr)
    {
        return;
    }
    namespaceScopes_[&declaration] = namespaceScope;
    registerDeclarations(declaration.declarations, *namespaceScope);
}

void SemanticAnalyzer::registerClass(const ClassDeclaration& declaration, Scope& parentScope)
{
    Symbol symbol;
    symbol.name = declaration.name;
    symbol.kind = SymbolKind::Class;
    symbol.dataType = declaration.name;
    symbol.location = declaration.location;
    symbol.access = declaration.access;
    Symbol* classSymbol = parentScope.define(std::move(symbol));
    if (classSymbol == nullptr)
    {
        report("SEM3001", "Duplicate class '" + declaration.name + "'.", declaration.location);
        return;
    }

    Scope* classScope = parentScope.createChild(ScopeKind::Class, declaration.name);
    classSymbol->associatedScope = classScope;
    classScopes_[&declaration] = classScope;
    for (const auto& field : declaration.fields)
    {
        if (field)
        {
            registerVariable(*field, *classScope, true);
        }
    }
    for (const auto& method : declaration.methods)
    {
        if (method)
        {
            registerFunction(*method, *classScope, true);
        }
    }
}

void SemanticAnalyzer::registerVariable(const VariableDeclaration& declaration,
                                       Scope& scope, const bool isField)
{
    Symbol symbol;
    symbol.name = declaration.name;
    symbol.kind = isField ? SymbolKind::Field :
                  declaration.isConstant ? SymbolKind::Constant : SymbolKind::Variable;
    symbol.dataType = declaration.type;
    symbol.location = declaration.location;
    symbol.access = declaration.access;
    symbol.isConstant = declaration.isConstant;
    Symbol* registered = scope.define(std::move(symbol));
    if (registered == nullptr)
    {
        report("SEM3001", "Duplicate declaration '" + declaration.name + "'.",
               declaration.location);
        return;
    }
    variableSymbols_[&declaration] = registered;
}

void SemanticAnalyzer::registerFunction(const FunctionDeclaration& declaration,
                                       Scope& scope, const bool isMethod)
{
    Symbol symbol;
    symbol.name = declaration.name;
    symbol.kind = isMethod ? SymbolKind::Method : SymbolKind::Function;
    symbol.returnType = declaration.returnType;
    symbol.location = declaration.location;
    symbol.access = declaration.access;
    for (const Parameter& parameter : declaration.parameters)
    {
        symbol.parameters.push_back(
            SymbolParameter{parameter.name, parameter.type, parameter.location});
    }
    Symbol* registered = scope.define(std::move(symbol));
    if (registered == nullptr)
    {
        report("SEM3001", "Duplicate function '" + declaration.name + "'.",
               declaration.location);
        return;
    }
    functionSymbols_[&declaration] = registered;
}

void SemanticAnalyzer::analyzeDeclarations(
    const std::vector<std::unique_ptr<Declaration>>& declarations, Scope& scope)
{
    Scope* previousScope = currentScope_;
    currentScope_ = &scope;
    for (const auto& declaration : declarations)
    {
        if (declaration)
        {
            analyzeDeclaration(*declaration);
        }
    }
    currentScope_ = previousScope;
}

void SemanticAnalyzer::analyzeDeclaration(const Declaration& declaration)
{
    if (const auto* usingDecl=dynamic_cast<const UsingDeclaration*>(&declaration))
    {
        analyzeUsing(*usingDecl);
    }
    else if (const auto* nameSpace = dynamic_cast<const NamespaceDeclaration*>(&declaration))
    {
        analyzeNamespace(*nameSpace);
    }
    else if (const auto* classDeclaration = dynamic_cast<const ClassDeclaration*>(&declaration))
    {
        analyzeClass(*classDeclaration);
    }
    else if (const auto* function = dynamic_cast<const FunctionDeclaration*>(&declaration))
    {
        analyzeFunction(*function);
    }
    else if (const auto* variable = dynamic_cast<const VariableDeclaration*>(&declaration))
    {
        analyzeVariable(*variable);
    }
}

void SemanticAnalyzer::analyzeUsing(const UsingDeclaration& declaration)
{
    const auto first=splitQualifiedName(declaration.name).front();
    if(first=="Core"||first=="Mm"||first=="Wm"||first=="UI"||first=="InputManager"||first=="Input"||first=="Math"||first=="String")return;
    Scope* importedScope=findNamespace(declaration.name);
    if(!importedScope)
    {report("SEM7001","Namespace import target '"+declaration.name+"' was not found.",declaration.location);return;}
    for(const Symbol& target:importedScope->localSymbols())
    {
        if(target.kind==SymbolKind::Namespace||target.access==AccessModifier::Private)continue;
        Symbol alias=target;
        if(currentScope_->lookupLocal(alias.name))
        {report("E3004","Namespace import collides with existing symbol '"+alias.name+"'.",declaration.location);continue;}
        static_cast<void>(currentScope_->define(std::move(alias)));
    }
}

Scope* SemanticAnalyzer::findNamespace(const std::string& qualifiedName) const
{
    if(!globalScope_)return nullptr;
    Scope* scope=globalScope_.get();
    for(const auto& part:splitQualifiedName(qualifiedName))
    {
        Symbol* symbol=scope->lookupLocal(part);
        if(!symbol||symbol->kind!=SymbolKind::Namespace||!symbol->associatedScope)return nullptr;
        scope=symbol->associatedScope;
    }
    return scope;
}

void SemanticAnalyzer::processImports(const std::vector<std::unique_ptr<Declaration>>& declarations)
{
    std::unordered_set<std::string> seenImports,seenAliases;
    const auto walk=[&](const auto& self,const std::vector<std::unique_ptr<Declaration>>& items)->void
    {
        for(const auto& item:items)if(item)
        {
            if(const auto* usingDecl=dynamic_cast<const UsingDeclaration*>(item.get()))
            {
                const std::string key=usingDecl->location.filename+"|using|"+usingDecl->name;
                if(!seenImports.insert(key).second)report("E3004","Duplicate using directive '"+usingDecl->name+"'.",usingDecl->location);
                else analyzeUsing(*usingDecl);
            }
            else if(const auto* import=dynamic_cast<const ImportDeclaration*>(item.get()))
            {
                const std::string key=import->location.filename+"|import|"+import->path+"|"+(import->alias?import->alias->name:"");
                if(!seenImports.insert(key).second){report("E3004","Duplicate import '"+import->path+"'.",import->location);continue;}
                std::string aliasName=import->alias?import->alias->name:"";
                const auto importParts=splitQualifiedName(import->path);
                const bool builtinTarget=import->targetKind==ImportTargetKind::Builtin||
                    (!importParts.empty()&&(importParts.front()=="Core"||importParts.front()=="Math"||importParts.front()=="Mm"||
                    importParts.front()=="Wm"||importParts.front()=="UI"||importParts.front()=="InputManager"||
                    importParts.front()=="Input"||importParts.front()=="String"));
                if(builtinTarget)
                {
                    if(aliasName.empty())continue;
                    const auto& parts=importParts;
                    if(parts.size()==1)
                    {
                        Scope* target=findNamespace(import->path);
                        if(!target){report("E3002","Built-in namespace '"+import->path+"' is not registered.",import->location);continue;}
                        Symbol binding;binding.name=aliasName;binding.kind=SymbolKind::Namespace;binding.dataType=aliasName;binding.location=import->location;binding.associatedScope=target;
                        if(!seenAliases.insert(aliasName).second||globalScope_->lookupLocal(aliasName))report("E3005","Import alias '"+aliasName+"' conflicts with an existing name.",import->location);
                        else static_cast<void>(globalScope_->define(std::move(binding)));
                    }
                    else
                    {
                        std::string owner;for(std::size_t i=0;i+1<parts.size();++i){if(!owner.empty())owner+='.';owner+=parts[i];}
                        Scope* targetScope=findNamespace(owner);Symbol* target=targetScope?targetScope->lookupLocal(parts.back()):nullptr;
                        if(!target){report("E3002","Built-in symbol '"+import->path+"' was not found.",import->location);continue;}
                        Symbol binding=*target;binding.name=aliasName;
                        if(!seenAliases.insert(aliasName).second||globalScope_->lookupLocal(aliasName))report("E3005","Import alias '"+aliasName+"' conflicts with an existing name.",import->location);
                        else static_cast<void>(globalScope_->define(std::move(binding)));
                    }
                    continue;
                }
                const bool namespaceTarget=import->targetKind==ImportTargetKind::Module||import->targetKind==ImportTargetKind::Namespace;
                if(namespaceTarget)
                {
                    if(aliasName.empty())continue;
                    const std::string targetName=import->resolvedNamespace.empty()?import->resolvedModule:import->resolvedNamespace;
                    Scope* target=findNamespace(targetName);
                    if(!target){report("E3002","Imported namespace '"+targetName+"' was not found.",import->location);continue;}
                    Symbol binding;binding.name=aliasName;binding.kind=SymbolKind::Namespace;binding.dataType=aliasName;binding.location=import->location;binding.associatedScope=target;
                    if(!seenAliases.insert(aliasName).second||globalScope_->lookupLocal(aliasName))report("E3005","Import alias '"+aliasName+"' conflicts with an existing name.",import->location);
                    else static_cast<void>(globalScope_->define(std::move(binding)));
                    continue;
                }
                if(import->targetKind==ImportTargetKind::Symbol)
                {
                    const auto parts=splitQualifiedName(import->resolvedSymbol);if(parts.empty())continue;
                    const std::string parentName=parts.size()==1?import->resolvedNamespace:import->resolvedNamespace+"."+[&](){std::string p;for(std::size_t i=0;i+1<parts.size();++i){if(!p.empty())p+='.';p+=parts[i];}return p;}();
                    Scope* parent=findNamespace(parentName);
                    if(!parent){report("E3002","Imported namespace '"+parentName+"' was not found.",import->location);continue;}
                    Symbol* target=parent->lookupLocal(parts.back());
                    if(!target){report("E3002","Imported symbol '"+import->resolvedSymbol+"' was not found in '"+parentName+"'.",import->location);continue;}
                    if(target->access==AccessModifier::Private&&target->location.filename!=import->location.filename)
                    {report("E3003","Private symbol '"+parts.back()+"' cannot be imported from another module.",import->location);continue;}
                    aliasName=import->alias?import->alias->name:parts.back();
                    Symbol binding=*target;binding.name=aliasName;binding.location=target->location;
                    if(!seenAliases.insert(aliasName).second||globalScope_->lookupLocal(aliasName))report("E3005","Import alias '"+aliasName+"' conflicts with an existing name.",import->location);
                    else static_cast<void>(globalScope_->define(std::move(binding)));
                }
            }
            else if(const auto* ns=dynamic_cast<const NamespaceDeclaration*>(item.get()))self(self,ns->declarations);
        }
    };
    walk(walk,declarations);
}

void SemanticAnalyzer::reportIfInaccessible(const Symbol* symbol,const SourceLocation& useLocation)
{
    if(!symbol||symbol->access!=AccessModifier::Private||symbol->location.filename.empty()||
       symbol->location.filename=="<builtin>"||currentSourceFile_.empty())return;
    const auto definition=std::filesystem::path(symbol->location.filename).lexically_normal();
    const auto use=std::filesystem::path(currentSourceFile_).lexically_normal();
    if(definition!=use)report("E3003","Private symbol '"+symbol->name+"' is not accessible from another module.",useLocation);
}

void SemanticAnalyzer::analyzeNamespace(const NamespaceDeclaration& declaration)
{
    const auto found = namespaceScopes_.find(&declaration);
    if (found != namespaceScopes_.end() && found->second != nullptr)
    {
        analyzeDeclarations(declaration.declarations, *found->second);
    }
}

void SemanticAnalyzer::analyzeClass(const ClassDeclaration& declaration)
{
    const auto found = classScopes_.find(&declaration);
    if (found == classScopes_.end() || found->second == nullptr)
    {
        return;
    }

    Scope* previousScope = currentScope_;
    Scope* previousClass = currentClassScope_;
    const std::string previousFile=currentSourceFile_;currentSourceFile_=declaration.location.filename;
    currentScope_ = found->second;
    currentClassScope_ = found->second;
    for (const auto& field : declaration.fields)
    {
        if (field)
        {
            analyzeVariable(*field);
        }
    }
    for (const auto& method : declaration.methods)
    {
        if (method)
        {
            analyzeFunction(*method);
        }
    }
    currentScope_ = previousScope;
    currentClassScope_ = previousClass;
    currentSourceFile_=previousFile;
}

void SemanticAnalyzer::analyzeFunction(const FunctionDeclaration& declaration)
{
    static_cast<void>(isValidType(declaration.returnType, true, declaration.location));
    Symbol fallback;
    fallback.name = declaration.name;
    fallback.kind = currentScope_ != nullptr && currentScope_->kind() == ScopeKind::Class
        ? SymbolKind::Method : SymbolKind::Function;
    fallback.returnType = declaration.returnType;
    fallback.location = declaration.location;
    for (const Parameter& parameter : declaration.parameters)
    {
        fallback.parameters.push_back(
            SymbolParameter{parameter.name, parameter.type, parameter.location});
    }

    Symbol* functionSymbol = nullptr;
    const auto registered = functionSymbols_.find(&declaration);
    if (registered != functionSymbols_.end())
    {
        functionSymbol = registered->second;
    }
    if (functionSymbol == nullptr)
    {
        functionSymbol = &fallback;
    }

    Scope* previousScope = currentScope_;
    Symbol* previousFunction = currentFunction_;
    const std::string previousFile=currentSourceFile_;currentSourceFile_=declaration.location.filename;
    std::size_t previousLoopDepth = loopDepth_;
    Scope* functionScope = currentScope_->createChild(ScopeKind::Function, declaration.name);
    currentScope_ = functionScope;
    currentFunction_ = functionSymbol;
    loopDepth_ = 0;

    for (const Parameter& parameter : declaration.parameters)
    {
        static_cast<void>(isValidType(parameter.type, false, parameter.location));
        Symbol parameterSymbol;
        parameterSymbol.name = parameter.name;
        parameterSymbol.kind = SymbolKind::Parameter;
        parameterSymbol.dataType = parameter.type;
        parameterSymbol.location = parameter.location;
        static_cast<void>(defineLocalValue(std::move(parameterSymbol)));
    }

    bool definitelyReturns = false;
    if (declaration.body)
    {
        definitelyReturns = analyzeBlock(*declaration.body, *functionScope);
    }
    if (declaration.returnType != "void" && !definitelyReturns)
    {
        report("SEM4003", "Function '" + declaration.name +
               "' may finish without returning a value.", declaration.location);
    }

    currentScope_ = previousScope;
    currentFunction_ = previousFunction;
    loopDepth_ = previousLoopDepth;
    currentSourceFile_=previousFile;
}

void SemanticAnalyzer::analyzeVariable(const VariableDeclaration& declaration)
{
    const std::string previousFile=currentSourceFile_;currentSourceFile_=declaration.location.filename;
    const bool validType = isValidType(declaration.type, false, declaration.location);
    Symbol* symbol = nullptr;
    const auto registered = variableSymbols_.find(&declaration);
    if (registered != variableSymbols_.end())
    {
        symbol = registered->second;
    }
    else if (currentScope_ != nullptr && currentScope_->kind() != ScopeKind::Global &&
             currentScope_->kind() != ScopeKind::Namespace &&
             currentScope_->kind() != ScopeKind::Class)
    {
        Symbol local;
        local.name = declaration.name;
        local.kind = declaration.isConstant ? SymbolKind::Constant : SymbolKind::Variable;
        local.dataType = declaration.type;
        local.location = declaration.location;
        local.isConstant = declaration.isConstant;
        symbol = defineLocalValue(std::move(local));
    }

    if (declaration.isConstant && !declaration.initializer)
    {
        report("SEM2003", "Constant '" + declaration.name + "' must be initialized.",
               declaration.location);
    }
    if (declaration.initializer && validType)
    {
        checkInitializer(declaration, declaration.type);
    }
    else if (declaration.initializer)
    {
        if (const auto* array =
                dynamic_cast<const ArrayInitializerExpression*>(declaration.initializer.get()))
        {
            for (const auto& element : array->elements)
            {
                if (element) static_cast<void>(analyzeExpression(*element));
            }
        }
        else
        {
            static_cast<void>(analyzeExpression(*declaration.initializer));
        }
    }
    static_cast<void>(symbol);
    currentSourceFile_=previousFile;
}

void SemanticAnalyzer::checkInitializer(const VariableDeclaration& declaration,
                                        const std::string& type)
{
    if (const auto* arrayInitializer =
            dynamic_cast<const ArrayInitializerExpression*>(declaration.initializer.get()))
    {
        if (!TypeSystem::isArray(type))
        {
            report("SEM2001", "Cannot initialize '" + type + "' with an array initializer.",
                   arrayInitializer->location);
        }
        const std::string itemType = TypeSystem::elementType(type);
        for (const auto& element : arrayInitializer->elements)
        {
            if (!element)
            {
                continue;
            }
            const ExpressionInfo value = analyzeExpression(*element);
            if (TypeSystem::isArray(type) && value.type != UnknownType &&
                !TypeSystem::canAssign(itemType, value.type))
            {
                report("SEM2001", "Cannot initialize element of type '" + itemType +
                       "' with '" + value.type + "'.", element->location);
            }
        }
        return;
    }

    const ExpressionInfo value = analyzeExpression(*declaration.initializer);
    if (value.symbol != nullptr && isCallable(value.symbol))
    {
        report("SEM2002", "A function cannot be used as a value.", declaration.initializer->location);
        return;
    }
    bool assignable=TypeSystem::canAssign(type,value.type);
    if(!assignable&&TypeSystem::isPointer(type))
        if(const auto* creation=dynamic_cast<const NewExpression*>(declaration.initializer.get()))
            assignable=creation->typeName==TypeSystem::pointerElementType(type)&&!creation->pointerAllocation;
    if (value.type != UnknownType && !assignable)
    {
        report("SEM2001", "Cannot assign " + value.type + " to " + type + ".",
               declaration.initializer->location);
    }
}

bool SemanticAnalyzer::analyzeBlock(const BlockStatement& block, Scope& parentScope)
{
    Scope* previousScope = currentScope_;
    currentScope_ = parentScope.createChild(ScopeKind::Block, "block");
    bool definitelyReturns = false;
    for (const auto& statement : block.statements)
    {
        if (!statement)
        {
            continue;
        }
        if(definitelyReturns)
            reportWarning("SEM9001","Unreachable statement: the previous statement always returns.",statement->location);
        const bool statementReturns = analyzeStatement(*statement);
        if (!definitelyReturns && statementReturns)
        {
            definitelyReturns = true;
        }
    }
    currentScope_ = previousScope;
    return definitelyReturns;
}

bool SemanticAnalyzer::analyzeStatement(const Statement& statement)
{
    if(const auto* quit=dynamic_cast<const WmOnQuitStatement*>(&statement))
    {
        if(!wmImported_)report("SEM7001","Wm.OnQuit requires 'using Wm;'.",quit->location);
        Scope* namespaceScope=currentScope_;
        while(namespaceScope&&namespaceScope->kind()!=ScopeKind::Namespace&&namespaceScope->kind()!=ScopeKind::Global)
            namespaceScope=namespaceScope->parent();
        if(!namespaceScope)namespaceScope=globalScope_.get();
        Scope* previousScope=currentScope_;Symbol* previousFunction=currentFunction_;
        Scope* previousClass=currentClassScope_;const std::size_t previousLoopDepth=loopDepth_;
        Symbol callback;callback.name="Wm.OnQuit callback";callback.kind=SymbolKind::Function;callback.returnType="void";
        currentScope_=namespaceScope;currentFunction_=&callback;currentClassScope_=nullptr;loopDepth_=0;
        if(quit->body)static_cast<void>(analyzeBlock(*quit->body,*namespaceScope));
        currentScope_=previousScope;currentFunction_=previousFunction;currentClassScope_=previousClass;loopDepth_=previousLoopDepth;
        return false;
    }
    if (const auto* block = dynamic_cast<const BlockStatement*>(&statement))
    {
        return analyzeBlock(*block, *currentScope_);
    }
    if (const auto* variable = dynamic_cast<const VariableDeclaration*>(&statement))
    {
        analyzeVariable(*variable);
        return false;
    }
    if(const auto* deletion=dynamic_cast<const DeleteStatement*>(&statement))
    {
        if(deletion->target)
        {
            const auto value=analyzeExpression(*deletion->target);
            if(!TypeSystem::isPointer(value.type))report("SEM7003","delete requires a pointer value.",deletion->location);
            if(value.symbol&&value.symbol->isConstant)report("SEM2003","Cannot delete a constant pointer.",deletion->location);
        }
        return false;
    }
    if (const auto* expression = dynamic_cast<const ExpressionStatement*>(&statement))
    {
        if (expression->expression)
        {
            static_cast<void>(analyzeExpression(*expression->expression));
        }
        return false;
    }
    if (const auto* conditional = dynamic_cast<const IfStatement*>(&statement))
    {
        if (conditional->condition)
        {
            checkCondition(*conditional->condition, "if");
        }
        const auto analyzeScopedBody = [this](const Statement* body) -> bool
        {
            if (body == nullptr)
            {
                return false;
            }
            if (const auto* block = dynamic_cast<const BlockStatement*>(body))
            {
                return analyzeBlock(*block, *currentScope_);
            }
            Scope* previous = currentScope_;
            currentScope_ = currentScope_->createChild(ScopeKind::Block, "branch");
            const bool returns = analyzeStatement(*body);
            currentScope_ = previous;
            return returns;
        };
        const bool thenReturns = analyzeScopedBody(conditional->thenBranch.get());
        const bool elseReturns = analyzeScopedBody(conditional->elseBranch.get());
        return conditional->elseBranch != nullptr && thenReturns && elseReturns;
    }
    if (const auto* loop = dynamic_cast<const WhileStatement*>(&statement))
    {
        if (loop->condition)
        {
            checkCondition(*loop->condition, "while");
        }
        ++loopDepth_;
        if (loop->body)
        {
            if (const auto* block = dynamic_cast<const BlockStatement*>(loop->body.get()))
                static_cast<void>(analyzeBlock(*block, *currentScope_));
            else
            {
                Scope* previous = currentScope_;
                currentScope_ = currentScope_->createChild(ScopeKind::Block, "while");
                static_cast<void>(analyzeStatement(*loop->body));
                currentScope_ = previous;
            }
        }
        --loopDepth_;
        return false;
    }
    if (const auto* loop = dynamic_cast<const ForStatement*>(&statement))
    {
        Scope* previous = currentScope_;
        currentScope_ = currentScope_->createChild(ScopeKind::Block, "for");
        if (loop->initializer)
        {
            static_cast<void>(analyzeStatement(*loop->initializer));
        }
        if (loop->condition)
        {
            checkCondition(*loop->condition, "for");
        }
        if (loop->increment)
        {
            static_cast<void>(analyzeExpression(*loop->increment));
        }
        ++loopDepth_;
        if (loop->body)
        {
            if (const auto* block = dynamic_cast<const BlockStatement*>(loop->body.get()))
                static_cast<void>(analyzeBlock(*block, *currentScope_));
            else
            {
                Scope* loopBody = currentScope_->createChild(ScopeKind::Block, "for-body");
                Scope* bodyParent = currentScope_;
                currentScope_ = loopBody;
                static_cast<void>(analyzeStatement(*loop->body));
                currentScope_ = bodyParent;
            }
        }
        --loopDepth_;
        currentScope_ = previous;
        return false;
    }
    if (const auto* returnStatement = dynamic_cast<const ReturnStatement*>(&statement))
    {
        if (currentFunction_ == nullptr)
        {
            report("SEM4001", "Return statement is only valid inside a function.",
                   returnStatement->location);
            if (returnStatement->value)
                static_cast<void>(analyzeExpression(*returnStatement->value));
            return true;
        }

        const bool isVoid = currentFunction_->returnType == "void";
        if (returnStatement->value)
        {
            const ExpressionInfo value = analyzeExpression(*returnStatement->value);
            if (isVoid)
            {
                report("SEM4001", "Void function '" + currentFunction_->name +
                       "' cannot return a value.", returnStatement->location);
            }
            else if (value.type != UnknownType &&
                     !TypeSystem::canAssign(currentFunction_->returnType, value.type)&&
                     !compatiblePointerCreation(currentFunction_->returnType,returnStatement->value.get()))
            {
                report("SEM2001", "Cannot return " + value.type + " from a function returning " +
                       currentFunction_->returnType + ".", returnStatement->location);
            }
        }
        else if (!isVoid)
        {
            report("SEM4001", "Function '" + currentFunction_->name +
                   "' must return a value of type '" + currentFunction_->returnType + "'.",
                   returnStatement->location);
        }
        return true;
    }
    if (dynamic_cast<const BreakStatement*>(&statement) != nullptr)
    {
        if (loopDepth_ == 0)
        {
            report("SEM5001", "'break' is only valid inside a loop.", statement.location);
        }
        return false;
    }
    if (dynamic_cast<const ContinueStatement*>(&statement) != nullptr)
    {
        if (loopDepth_ == 0)
        {
            report("SEM5001", "'continue' is only valid inside a loop.", statement.location);
        }
        return false;
    }
    return false;
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeExpression(const Expression& expression)
{
    if (const auto* literal = dynamic_cast<const LiteralExpression*>(&expression))
    {
        switch (literal->literalType)
        {
        case TokenType::Integer: return {"int", nullptr, nullptr, false};
        case TokenType::FloatLiteral: return {"float", nullptr, nullptr, false};
        case TokenType::StringLiteral: return {"string", nullptr, nullptr, false};
        case TokenType::CharLiteral: return {"char", nullptr, nullptr, false};
        case TokenType::True:
        case TokenType::False: return {"bool", nullptr, nullptr, false};
        default: return {};
        }
    }
    if (const auto* identifier = dynamic_cast<const IdentifierExpression*>(&expression))
        return analyzeIdentifier(*identifier);
    if (const auto* assignment = dynamic_cast<const AssignmentExpression*>(&expression))
        return analyzeAssignment(*assignment);
    if (const auto* binary = dynamic_cast<const BinaryExpression*>(&expression))
        return analyzeBinary(*binary);
    if (const auto* unary = dynamic_cast<const UnaryExpression*>(&expression))
        return analyzeUnary(*unary);
    if (const auto* member = dynamic_cast<const MemberAccessExpression*>(&expression))
        return analyzeMemberAccess(*member);
    if (const auto* arrayAccess = dynamic_cast<const ArrayAccessExpression*>(&expression))
        return analyzeArrayAccess(*arrayAccess);
    if (const auto* call = dynamic_cast<const FunctionCallExpression*>(&expression))
        return analyzeCall(*call);
    if (const auto* creation = dynamic_cast<const NewExpression*>(&expression))
        return analyzeNew(*creation);
    if (const auto* initializer = dynamic_cast<const ArrayInitializerExpression*>(&expression))
        return analyzeArrayInitializer(*initializer);
    return {};
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeIdentifier(
    const IdentifierExpression& expression)
{
    Symbol* symbol = currentScope_ == nullptr ? nullptr : currentScope_->lookup(expression.name);
    if (symbol == nullptr)
    {
        report("SEM1001", "Undefined variable '" + expression.name + "'.", expression.location);
        return {};
    }
    reportIfInaccessible(symbol,expression.location);
    if (symbol->kind == SymbolKind::Namespace)
    {
        return ExpressionInfo{"<namespace>", symbol, symbol->associatedScope, false};
    }
    if (symbol->kind == SymbolKind::Class)
    {
        return ExpressionInfo{symbol->name, symbol, symbol->associatedScope, false};
    }
    return expressionInfo(symbol);
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeMemberAccess(
    const MemberAccessExpression& expression)
{
    if (!expression.object)
    {
        return {};
    }
    const ExpressionInfo object = analyzeExpression(*expression.object);
    if (object.type == UnknownType && object.symbol == nullptr && object.namespaceScope == nullptr)
    {
        return {};
    }

    if(object.namespaceScope&&object.namespaceScope->name()=="Wm"&&
       (expression.member=="isOpen"||expression.member=="isAvailable"))
        return ExpressionInfo{"bool",nullptr,nullptr,false};

    if(object.type=="InputKeyState"&&(expression.member=="isPressed"||
       expression.member=="wasPressedThisFrame"||expression.member=="isReleased"))
        return ExpressionInfo{"bool",nullptr,nullptr,false};
    if(object.type=="InputStick"&&expression.member=="Read")
        return ExpressionInfo{"InputStickRead",nullptr,nullptr,false};
    if(object.type=="InputStickRead"&&(expression.member=="X"||expression.member=="Y"))
        return ExpressionInfo{"float",nullptr,nullptr,false};
    if((object.type=="Vector2"&&(expression.member=="X"||expression.member=="Y"))||
       (object.type=="Vector3"&&(expression.member=="X"||expression.member=="Y"||expression.member=="Z"))||
       ((object.type=="Vector4"||object.type=="Color")&&(expression.member=="X"||expression.member=="Y"||expression.member=="Z"||expression.member=="W"||expression.member=="R"||expression.member=="G"||expression.member=="B"||expression.member=="A")))
        return ExpressionInfo{"double",nullptr,nullptr,false};

    if (expression.member == "Length" && object.type.size() >= 2 &&
        object.type.compare(object.type.size() - 2, 2, "[]") == 0)
    {
        return ExpressionInfo{"int", nullptr, nullptr, false};
    }

    std::string objectType=object.type;
    if(expression.throughPointer)
    {
        if(!TypeSystem::isPointer(object.type))
        {report("SEM7004","'->' requires a pointer to an object.",expression.location);return {};}
        objectType=TypeSystem::pointerElementType(object.type);
    }
    else if(TypeSystem::isPointer(object.type))
    {report("SEM7004","Use '->' to access members through a pointer.",expression.location);return {};}

    Scope* memberScope = nullptr;
    if (object.namespaceScope != nullptr)
    {
        memberScope = object.namespaceScope;
    }
    else if (object.symbol != nullptr && object.symbol->kind == SymbolKind::Class)
    {
        memberScope = object.symbol->associatedScope;
    }
    else
    {
        Symbol* classSymbol = lookupClassSymbol(objectType);
        if (classSymbol != nullptr)
        {
            memberScope = classSymbol->associatedScope;
        }
    }

    if (memberScope == nullptr)
    {
        report("SEM6001", "Type '" + typeDescription(object.type) +
               "' has no accessible members.", expression.location);
        return {};
    }

    Symbol* member = memberScope->lookupLocal(expression.member);
    if (member == nullptr)
    {
        const std::string owner = memberScope->kind() == ScopeKind::Namespace
            ? "Namespace '" + memberScope->name() + "'" : "Type '" + memberScope->name() + "'";
        report("SEM6001", owner + " has no member '" + expression.member + "'.",
               expression.location);
        return {};
    }

    if ((member->kind == SymbolKind::Field || member->kind == SymbolKind::Method) &&
        member->access == AccessModifier::Private && currentClassScope_ != memberScope)
    {
        report("SEM6002", "Member '" + expression.member + "' is private.",
               expression.location);
    }
    else reportIfInaccessible(member,expression.location);
    return expressionInfo(member);
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeArrayAccess(
    const ArrayAccessExpression& expression)
{
    ExpressionInfo array;
    if (expression.array)
    {
        array = analyzeExpression(*expression.array);
    }
    ExpressionInfo index;
    if (expression.index)
    {
        index = analyzeExpression(*expression.index);
    }
    if (index.type != UnknownType && index.type != "int")
    {
        report("SEM2002", "Array index must have type 'int', not '" + index.type + "'.",
               expression.index ? expression.index->location : expression.location);
    }
    if (array.type == UnknownType)
    {
        return {};
    }
    if (!TypeSystem::isArray(array.type)&&!TypeSystem::isPointer(array.type))
    {
        report("SEM6001", "Cannot index a value of type '" + array.type + "'.",
               expression.location);
        return {};
    }
    return ExpressionInfo{TypeSystem::isArray(array.type)?TypeSystem::elementType(array.type):TypeSystem::pointerElementType(array.type), array.symbol, nullptr, true};
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeCall(
    const FunctionCallExpression& expression)
{
    if(!expression.genericArgument.empty())
    {
        const auto* mode=dynamic_cast<const MemberAccessExpression*>(expression.callee.get());
        if(!mode||mode->member!="Mode"||mode->throughPointer)
        {report("SEM1002","Window mode syntax is only valid after Wm.Open(...).",expression.location);return {};}
        if(expression.genericArgument!="Fullscreen"&&expression.genericArgument!="Borderless"&&expression.genericArgument!="Windowed")
            report("SEM7003","Unknown window mode '"+expression.genericArgument+"'.",expression.location);
        const auto window=mode->object?analyzeExpression(*mode->object):ExpressionInfo{};
        if(window.type!="WmWindow"&&window.type!=UnknownType)report("SEM7003","Mode can only be set on a Wm window.",expression.location);
        return {"WmWindow",nullptr,nullptr,false};
    }
    if(const auto* member=dynamic_cast<const MemberAccessExpression*>(expression.callee.get());member&&member->member=="OnScroll")
    {
        const auto* ui=dynamic_cast<const IdentifierExpression*>(member->object.get());
        if(ui&&ui->name=="UI")
        {
            if(expression.arguments.size()!=1)report("SEM1004","UI.OnScroll expects one callback function.",expression.location);
            else if(const auto* handler=dynamic_cast<const IdentifierExpression*>(expression.arguments[0].get()))
            {Symbol* function=currentScope_?currentScope_->lookup(handler->name):nullptr;if(!isCallable(function))report("SEM1002","UI.OnScroll requires a function name.",handler->location);else if(function->returnType!="void"||function->parameters.size()!=3||function->parameters[0].type!="int"||function->parameters[1].type!="int"||function->parameters[2].type!="float")report("SEM7003","OnScroll callback signature must be func void Name(int mouseX, int mouseY, float scrollSpeed).",handler->location);}
            else report("SEM1002","UI.OnScroll requires a function name.",expression.arguments[0]?expression.arguments[0]->location:expression.location);
            return {"void",nullptr,nullptr,false};
        }
    }
    Symbol* function = nullptr;
    if (const auto* identifier = dynamic_cast<const IdentifierExpression*>(expression.callee.get()))
    {
        function = currentScope_ == nullptr ? nullptr : currentScope_->lookup(identifier->name);
        if (function == nullptr)
        {
            report("SEM1002", "Undefined function '" + identifier->name + "'.",
                   identifier->location);
        }
        else if (!isCallable(function))
        {
            report("SEM1002", "'" + identifier->name + "' is not a function.",
                   identifier->location);
            function = nullptr;
        }
    }
    else if (const auto* member = dynamic_cast<const MemberAccessExpression*>(expression.callee.get()))
    {
        function = analyzeMemberAccess(*member).symbol;
        if (function != nullptr && !isCallable(function))
        {
            report("SEM1002", "Member '" + member->member + "' is not a function.",
                   member->location);
            function = nullptr;
        }
    }
    else if (expression.callee)
    {
        const ExpressionInfo callee = analyzeExpression(*expression.callee);
        function = callee.symbol;
        if (function != nullptr && !isCallable(function))
        {
            report("SEM1002", "Expression is not callable.", expression.callee->location);
            function = nullptr;
        }
    }

    if (function == nullptr)
    {
        for (const auto& argument : expression.arguments)
        {
            if (argument) static_cast<void>(analyzeExpression(*argument));
        }
        return {};
    }
    checkCallArguments(*function, expression.arguments, expression.location);
    return ExpressionInfo{function->returnType, nullptr, nullptr, false};
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeNew(const NewExpression& expression)
{
    if(expression.arraySize)
    {
        const auto size=analyzeExpression(*expression.arraySize);
        if(size.type!="int"&&size.type!=UnknownType)report("SEM7005","Pointer array size must be int.",expression.arraySize->location);
    }
    if(expression.pointerAllocation)
    {
        std::string element=expression.typeName;
        while(TypeSystem::isPointer(element))element=TypeSystem::pointerElementType(element);
        if(!TypeSystem::isBuiltin(element,false)&&lookupClassSymbol(element)==nullptr)
        {report("SEM1003","Undefined pointer allocation type '"+element+"'.",expression.location);return {};}
        for(const auto& argument:expression.arguments)if(argument)static_cast<void>(analyzeExpression(*argument));
        return ExpressionInfo{element+"*",nullptr,nullptr,false};
    }
    Symbol* classSymbol = lookupClassSymbol(expression.typeName);
    for (const auto& argument : expression.arguments)
    {
        if (argument) static_cast<void>(analyzeExpression(*argument));
    }
    if (classSymbol == nullptr)
    {
        report("SEM1003", "Undefined class '" + expression.typeName + "'.", expression.location);
        return {};
    }
    // Constructors are not represented separately in the v0.1 AST; arguments are
    // parsed and analyzed, but cannot yet be checked against constructor signatures.
    return ExpressionInfo{expression.typeName, classSymbol, nullptr, false};
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeArrayInitializer(
    const ArrayInitializerExpression& expression)
{
    report("SEM2002", "Array initializer is only valid in an array declaration.",
           expression.location);
    for (const auto& element : expression.elements)
    {
        if (element) static_cast<void>(analyzeExpression(*element));
    }
    return {};
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeAssignment(
    const AssignmentExpression& expression)
{
    ExpressionInfo target;
    if (expression.target)
    {
        target = analyzeExpression(*expression.target);
    }
    ExpressionInfo value;
    if (expression.value)
    {
        value = analyzeExpression(*expression.value);
    }
    if (!target.isLValue && target.type != UnknownType)
    {
        report("SEM2003", "Assignment target is not writable.", expression.location);
    }
    if (target.symbol != nullptr && target.symbol->isConstant)
    {
        report("SEM2003", "Cannot assign to constant '" + target.symbol->name + "'.",
               expression.location);
    }
    if (target.type == UnknownType || value.type == UnknownType)
    {
        return target;
    }

    if (expression.op == "=")
    {
        if(target.type=="var") return target;
        if (!TypeSystem::canAssign(target.type, value.type)&&!compatiblePointerCreation(target.type,expression.value.get()))
        {
            report("SEM2001", "Cannot assign " + value.type + " to " + target.type + ".",
                   expression.location);
        }
        return target;
    }
    if(target.type=="var")return target;

    std::string operationType;
    if (expression.op == "+=" && target.type == "string" && value.type == "string")
    {
        operationType = "string";
    }
    else
    {
        operationType = TypeSystem::numericPromotion(target.type, value.type);
        if (expression.op == "%=" && (target.type != "int" || value.type != "int"))
        {
            operationType.clear();
        }
    }
    if (operationType.empty() || !TypeSystem::canAssign(target.type, operationType))
    {
        report("SEM2002", "Operator '" + expression.op + "' cannot be applied to '" +
               target.type + "' and '" + value.type + "'.", expression.location);
    }
    return target;
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeBinary(
    const BinaryExpression& expression)
{
    const ExpressionInfo left = expression.left ? analyzeExpression(*expression.left) : ExpressionInfo{};
    const ExpressionInfo right = expression.right ? analyzeExpression(*expression.right) : ExpressionInfo{};
    if (left.type == UnknownType || right.type == UnknownType)
    {
        return {};
    }
    if(left.type=="var"||right.type=="var")
    {
        if(expression.op=="=="||expression.op=="!="||expression.op=="<"||expression.op==">"||
           expression.op=="<="||expression.op==">="||expression.op=="&&"||expression.op=="||")
            return {"bool",nullptr,nullptr,false};
        return {"var",nullptr,nullptr,false};
    }
    if(left.type==right.type&&(left.type=="Vector2"||left.type=="Vector3"||left.type=="Vector4")&&
       (expression.op=="+"||expression.op=="-")) return {left.type,nullptr,nullptr,false};

    if (expression.op == "&&" || expression.op == "||")
    {
        if (left.type != "bool" || right.type != "bool")
        {
            report("SEM2002", "Logical operator '" + expression.op +
                   "' requires bool operands.", expression.location);
            return {};
        }
        return {"bool", nullptr, nullptr, false};
    }
    if (expression.op == "==" || expression.op == "!=")
    {
        const bool compatible = TypeSystem::numericPromotion(left.type, right.type) != "" ||
                                (left.type == right.type && left.type != "void");
        if (!compatible)
        {
            report("SEM2002", "Equality operator '" + expression.op +
                   "' cannot compare '" + left.type + "' with '" + right.type + "'.",
                   expression.location);
            return {};
        }
        return {"bool", nullptr, nullptr, false};
    }
    if (expression.op == ">" || expression.op == "<" ||
        expression.op == ">=" || expression.op == "<=")
    {
        if (TypeSystem::numericPromotion(left.type, right.type).empty())
        {
            report("SEM2002", "Comparison operator '" + expression.op +
                   "' requires numeric operands.", expression.location);
            return {};
        }
        return {"bool", nullptr, nullptr, false};
    }
    if (expression.op == "+" && left.type == "string" && right.type == "string")
    {
        return {"string", nullptr, nullptr, false};
    }

    std::string resultType = TypeSystem::numericPromotion(left.type, right.type);
    if (expression.op == "%" && (left.type != "int" || right.type != "int"))
    {
        resultType.clear();
    }
    if (resultType.empty())
    {
        report("SEM2002", "Operator '" + expression.op + "' cannot be applied to '" +
               left.type + "' and '" + right.type + "'.", expression.location);
        return {};
    }
    return {resultType, nullptr, nullptr, false};
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::analyzeUnary(
    const UnaryExpression& expression)
{
    if (!expression.operand)
    {
        return {};
    }
    ExpressionInfo operand = analyzeExpression(*expression.operand);
    if (operand.type == UnknownType)
    {
        return {};
    }
    if (expression.op == "!")
    {
        if (operand.type != "bool")
        {
            report("SEM2002", "Unary '!' requires a bool operand.", expression.location);
            return {};
        }
        return {"bool", nullptr, nullptr, false};
    }
    if(expression.op=="*")
    {
        if(!TypeSystem::isPointer(operand.type))
        {report("SEM7006","Cannot dereference non-pointer type '"+operand.type+"'.",expression.location);return {};}
        return ExpressionInfo{TypeSystem::pointerElementType(operand.type),operand.symbol,nullptr,true};
    }
    if (expression.op == "++" || expression.op == "--")
    {
        if (!operand.isLValue)
        {
            report("SEM2003", "Increment/decrement requires a writable value.",
                   expression.location);
        }
        if (operand.symbol != nullptr && operand.symbol->isConstant)
        {
            report("SEM2003", "Cannot modify constant '" + operand.symbol->name + "'.",
                   expression.location);
        }
        if (!TypeSystem::isNumeric(operand.type))
        {
            report("SEM2002", "Operator '" + expression.op +
                   "' requires a numeric operand.", expression.location);
            return {};
        }
        return {operand.type, nullptr, nullptr, false};
    }
    if (expression.op == "+" || expression.op == "-")
    {
        if (!TypeSystem::isNumeric(operand.type))
        {
            report("SEM2002", "Unary '" + expression.op +
                   "' requires a numeric operand.", expression.location);
            return {};
        }
        return {operand.type, nullptr, nullptr, false};
    }
    return {};
}

Symbol* SemanticAnalyzer::defineLocalValue(Symbol symbol)
{
    if (currentScope_ == nullptr)
    {
        return nullptr;
    }
    const std::string name = symbol.name;
    if (currentScope_->lookupLocal(name) != nullptr)
    {
        report("SEM3001", "Duplicate declaration '" + name + "'.", symbol.location);
        return nullptr;
    }
    for (Scope* parent = currentScope_->parent(); parent != nullptr; parent = parent->parent())
    {
        const Symbol* outer = parent->lookupLocal(name);
        if (outer != nullptr && isVariableLike(outer->kind))
        {
            report("SEM3002", "Variable '" + name + "' shadows a declaration in an outer scope.",
                   symbol.location);
            return nullptr;
        }
    }
    return currentScope_->define(std::move(symbol));
}

Symbol* SemanticAnalyzer::lookupClassSymbol(const std::string& type) const
{
    if (currentScope_ == nullptr)
    {
        return nullptr;
    }
    std::string base=TypeSystem::isArray(type)?TypeSystem::elementType(type):type;
    while(TypeSystem::isPointer(base))base=TypeSystem::pointerElementType(base);
    const auto parts=splitQualifiedName(base);
    Symbol* symbol=currentScope_->lookup(parts.front());
    for(std::size_t i=1;i<parts.size();++i)
    {
        if(!symbol||symbol->kind!=SymbolKind::Namespace||!symbol->associatedScope)return nullptr;
        symbol=symbol->associatedScope->lookupLocal(parts[i]);
    }
    return symbol != nullptr && symbol->kind == SymbolKind::Class ? symbol : nullptr;
}

bool SemanticAnalyzer::isValidType(const std::string& type, const bool allowVoid,
                                   const SourceLocation& location)
{
    if (type == "void" && allowVoid)
    {
        return true;
    }
    std::string base=type;while(TypeSystem::isPointer(base))base=TypeSystem::pointerElementType(base);
    if (base == "void" || TypeSystem::elementType(type) == "void")
    {
        report("SEM2003", "'void' is not a valid value type.", location);
        return false;
    }
    if (TypeSystem::isBuiltin(type, false))
    {
        return true;
    }
    if (Symbol* classSymbol=lookupClassSymbol(type))
    {
        reportIfInaccessible(classSymbol,location);
        return true;
    }
    report("SEM1003", "Undefined type '" + type + "'.", location);
    return false;
}

bool SemanticAnalyzer::isCallable(const Symbol* symbol) const noexcept
{
    return symbol != nullptr && isFunctionKind(symbol->kind);
}

bool SemanticAnalyzer::isValueSymbol(const Symbol* symbol) const noexcept
{
    return symbol != nullptr && isVariableLike(symbol->kind);
}

SemanticAnalyzer::ExpressionInfo SemanticAnalyzer::expressionInfo(Symbol* symbol) const
{
    if (symbol == nullptr)
    {
        return {};
    }
    if (symbol->kind == SymbolKind::Namespace)
    {
        return {"<namespace>", symbol, symbol->associatedScope, false};
    }
    if (symbol->kind == SymbolKind::Class)
    {
        return {symbol->name, symbol, symbol->associatedScope, false};
    }
    if (isFunctionKind(symbol->kind))
    {
        return {symbol->returnType, symbol, nullptr, false};
    }
    return {symbol->dataType, symbol, nullptr, isVariableLike(symbol->kind)};
}

void SemanticAnalyzer::checkCallArguments(
    const Symbol& function, const std::vector<std::unique_ptr<Expression>>& arguments,
    const SourceLocation& location)
{
    if (!function.variadic && arguments.size() != function.parameters.size())
    {
        report("SEM1004", "Function '" + function.name + "' expects " +
               std::to_string(function.parameters.size()) + " argument(s), but received " +
               std::to_string(arguments.size()) + ".", location);
    }
    const std::size_t checkCount = std::min(arguments.size(), function.parameters.size());
    for (std::size_t index = 0; index < arguments.size(); ++index)
    {
        if (!arguments[index])
        {
            continue;
        }
        const ExpressionInfo argument = analyzeExpression(*arguments[index]);
        if (index < checkCount && argument.type != UnknownType &&
            !TypeSystem::canAssign(function.parameters[index].type, argument.type)&&
            !compatiblePointerCreation(function.parameters[index].type,arguments[index].get()))
        {
            report("SEM2001", "Argument " + std::to_string(index + 1) + " of '" +
                   function.name + "' expects " + function.parameters[index].type +
                   " but received " + argument.type + ".", arguments[index]->location);
        }
        else if (function.variadic && argument.type == "void")
        {
            report("SEM2001", "A void expression cannot be passed to '" + function.name + "'.",
                   arguments[index]->location);
        }
    }
}

void SemanticAnalyzer::checkCondition(const Expression& expression, const std::string& context)
{
    const ExpressionInfo condition = analyzeExpression(expression);
    if (condition.type != UnknownType && condition.type != "bool")
    {
        report("SEM2002", "Condition for '" + context + "' must have type 'bool', not '" +
               condition.type + "'.", expression.location);
    }
}

void SemanticAnalyzer::report(const std::string& code, const std::string& description,
                             const SourceLocation& location)
{
    std::ostringstream key;
    key << code << '\n' << location.filename << '\n' << location.line << '\n'
        << location.column << '\n' << description;
    if (reportedErrors_.insert(key.str()).second)
    {
        errors_.emplace_back(code, description, location);
    }
}

void SemanticAnalyzer::reportWarning(const std::string& code,const std::string& description,
                                     const SourceLocation& location)
{
    const auto found=std::find_if(warnings_.begin(),warnings_.end(),[&](const Diagnostic& warning)
    {return warning.code==code&&warning.location.filename==location.filename&&warning.location.line==location.line&&warning.location.column==location.column&&warning.description==description;});
    if(found==warnings_.end())warnings_.push_back({code,description,location});
}
} // namespace wobble
