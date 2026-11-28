#include "BytecodeGenerator.hpp"
#include "../../Runtime/Input/KeyCodes.hpp"
#include "../../Library/StandardLibrary.hpp"

#include <charconv>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <sstream>

namespace wobble
{
BytecodeError::BytecodeError(std::string message, SourceLocation source)
    : std::runtime_error(source.filename.empty() ? message : message + "\nFile: " + source.filename +
          "\nLine: " + std::to_string(source.line) + "\nColumn: " + std::to_string(source.column)),
      location(std::move(source)),description(std::move(message)) {}

namespace
{
std::string typeName(const TokenType type)
{
    switch (type)
    {
    case TokenType::Integer: return "int";
    case TokenType::FloatLiteral: return "float";
    case TokenType::StringLiteral: return "string";
    case TokenType::CharLiteral: return "char";
    case TokenType::True: case TokenType::False: return "bool";
    default: return "<unknown>";
    }
}
std::string qname(const std::string& ns, const std::string& name)
{ return ns.empty() ? name : ns + "." + name; }
std::vector<std::string> splitQualified(const std::string& name)
{std::vector<std::string> parts;std::size_t start=0;while(start<name.size()){const auto end=name.find('.',start);parts.push_back(name.substr(start,end==std::string::npos?end:end-start));if(end==std::string::npos)break;start=end+1;}return parts;}
std::string internedString(const Bytecode& code, const std::uint32_t id)
{ return id < code.stringTable.size() ? code.stringTable[id] : std::string{}; }
std::optional<std::int32_t> keyCodeValue(const std::string& name)
{for(const auto& [key,value]:KeyCode::Constants)if(key==name)return value;return std::nullopt;}
}

std::uint32_t BytecodeGenerator::intern(const std::string& value)
{
    const auto found = strings_.find(value);
    if (found != strings_.end()) return found->second;
    if (code_.stringTable.size() >= UINT32_MAX) throw BytecodeError("String table is full.");
    const auto id = static_cast<std::uint32_t>(code_.stringTable.size());
    strings_.emplace(value, id); code_.stringTable.push_back(value); return id;
}
std::uint32_t BytecodeGenerator::constant(const ConstantKind kind, ConstantValue value)
{
    code_.constants.push_back({kind, std::move(value)});
    return static_cast<std::uint32_t>(code_.constants.size() - 1);
}
std::size_t BytecodeGenerator::emit(const Opcode op, const SourceLocation& loc,
                                    std::vector<std::int64_t> args)
{
    if (code_.instructions.size() >= UINT32_MAX) throw BytecodeError("Instruction stream is too large.", loc);
    code_.instructions.push_back({op, std::move(args), static_cast<std::uint32_t>(loc.line),
        static_cast<std::uint32_t>(loc.column), intern(loc.filename.empty() ? sourceFile_ : loc.filename)});
    return code_.instructions.size() - 1;
}
void BytecodeGenerator::patch(const std::size_t at, const std::size_t target)
{
    if (at >= code_.instructions.size() || target > code_.instructions.size())
        throw BytecodeError("Invalid control-flow patch target.");
    code_.instructions.at(at).operands.at(0) = static_cast<std::int64_t>(target);
}
std::string BytecodeGenerator::qualify(const std::string& ns, const std::string& name) const
{ return qname(ns, name); }

void BytecodeGenerator::collect(const std::vector<std::unique_ptr<Declaration>>& declarations,
                                const std::string& ns)
{
    for (const auto& decl : declarations)
    {
        if (const auto* space = dynamic_cast<const NamespaceDeclaration*>(decl.get()))
            collect(space->declarations, qualify(ns, space->name));
        else if (const auto* cls = dynamic_cast<const ClassDeclaration*>(decl.get()))
        {
            const std::string full = qualify(ns, cls->name);
            const auto id = static_cast<std::uint32_t>(classes_.size());
            classIds_[full] = id; classIds_[cls->name] = id;
            classes_.push_back({cls, id, ns, NoFunction});
            ClassMetadata meta; meta.id=id; meta.name=intern(cls->name); meta.qualifiedName=intern(full);
            for (std::size_t i=0;i<cls->fields.size();++i)
            {
                const auto& field=*cls->fields[i];
                meta.fields.push_back({intern(field.name),intern(field.type),static_cast<std::uint32_t>(i)});
                fields_[std::to_string(id)+":"+field.name]=static_cast<std::uint32_t>(i);
            }
            code_.classes.push_back(std::move(meta));
            for (const auto& method : cls->methods)
            {
                if(method->parameters.size()>UINT16_MAX)throw BytecodeError("Function has too many parameters.",method->location);
                const std::string methodName=full+"."+method->name;
                const auto fid=static_cast<std::uint32_t>(code_.functions.size());
                functionIds_[methodName]=fid;
                FunctionMetadata fn; fn.id=fid; fn.name=intern(method->name); fn.qualifiedName=intern(methodName);
                fn.nameSpace=intern(ns); fn.className=intern(full); fn.returnType=intern(method->returnType);
                fn.parameterCount=static_cast<std::uint16_t>(method->parameters.size()); fn.hasReceiver=true;
                for(const auto& p:method->parameters){fn.parameterNames.push_back(intern(p.name));fn.parameterTypes.push_back(intern(p.type));}
                code_.functions.push_back(std::move(fn)); functions_.push_back({method.get(),fid,ns,id,false});
            }
            const auto initId=static_cast<std::uint32_t>(code_.functions.size());
            FunctionMetadata init; init.id=initId; init.name=intern("__init"); init.qualifiedName=intern(full+".__init");
            init.nameSpace=intern(ns); init.className=intern(full); init.returnType=intern("void"); init.hasReceiver=true;
            classes_[id].initializer=initId;
            code_.functions.push_back(std::move(init)); functions_.push_back({nullptr,initId,ns,id,true});
        }
        else if (const auto* fnAst=dynamic_cast<const FunctionDeclaration*>(decl.get()))
        {
            if(fnAst->parameters.size()>UINT16_MAX)throw BytecodeError("Function has too many parameters.",fnAst->location);
            const std::string full=qualify(ns,fnAst->name); const auto fid=static_cast<std::uint32_t>(code_.functions.size());
            functionIds_[full]=fid; functionIds_.try_emplace(fnAst->name,fid);
            FunctionMetadata fn; fn.id=fid; fn.name=intern(fnAst->name); fn.qualifiedName=intern(full);
            fn.nameSpace=intern(ns); fn.className=intern(""); fn.returnType=intern(fnAst->returnType);
            fn.parameterCount=static_cast<std::uint16_t>(fnAst->parameters.size());
            for(const auto& p:fnAst->parameters){fn.parameterNames.push_back(intern(p.name));fn.parameterTypes.push_back(intern(p.type));}
            code_.functions.push_back(std::move(fn)); functions_.push_back({fnAst,fid,ns,NoFunction,false});
        }
        else if (const auto* var=dynamic_cast<const VariableDeclaration*>(decl.get()))
        {
            const std::string full=qualify(ns,var->name); const auto slot=static_cast<std::uint32_t>(code_.globals.size());
            globals_[full]={slot,var->type,true,false,NoFunction}; globals_.try_emplace(var->name,Slot{slot,var->type,true,false,NoFunction});
            code_.globals.push_back({intern(var->name),intern(full),intern(var->type),slot});
            if (includeDebugInfo_)
            {
                const auto file = var->location.filename.empty() ? sourceFile_ : var->location.filename;
                code_.globalSourceFiles.push_back(intern(file));
                code_.globalSourceLines.push_back(static_cast<std::uint32_t>(var->location.line));
                code_.globalSourceColumns.push_back(static_cast<std::uint32_t>(var->location.column));
            }
        }
    }
}

void BytecodeGenerator::emitDeclarations(const std::vector<std::unique_ptr<Declaration>>& declarations,
                                         const std::string& ns)
{
    const auto old=currentNamespace_; currentNamespace_=ns;
    for(const auto& decl:declarations)
    {
        if(const auto* space=dynamic_cast<const NamespaceDeclaration*>(decl.get()))
            emitDeclarations(space->declarations,qualify(ns,space->name));
        else if(const auto* var=dynamic_cast<const VariableDeclaration*>(decl.get()))
        {
            const Slot slot=globals_.at(qualify(ns,var->name));
            if(var->initializer){const auto from=emitExpression(*var->initializer);convert(from,var->type,var->initializer->location);}else emitDefault(var->type,var->location);
            emit(Opcode::StoreGlobal,var->location,{slot.index});
        }
    }
    currentNamespace_=old;
}

Bytecode BytecodeGenerator::generate(const Program& program, const SemanticResult& semantic,
                                     std::string sourceFile, const bool includeDebugInfo)
{
    if(!semantic.successful()) throw BytecodeError("Bytecode generation requires successful semantic analysis.");
    code_=Bytecode{}; sourceFile_=std::move(sourceFile); includeDebugInfo_=includeDebugInfo;
    code_.debugInfoEnabled=includeDebugInfo_; strings_.clear(); functionIds_.clear();namespaceAliases_.clear();
    functions_.clear(); quitHandlerIds_.clear(); classIds_.clear(); classes_.clear(); globals_.clear(); fields_.clear();
    code_.stringTable.clear();
    const auto hasMm=[&](const auto& self,const std::vector<std::unique_ptr<Declaration>>& declarations)->bool
    {for(const auto& declaration:declarations)if(declaration){if(const auto* import=dynamic_cast<const UsingDeclaration*>(declaration.get());import&&import->name=="Mm")return true;if(const auto* import=dynamic_cast<const ImportDeclaration*>(declaration.get());import&&import->path=="Mm")return true;if(const auto* ns=dynamic_cast<const NamespaceDeclaration*>(declaration.get());ns&&self(self,ns->declarations))return true;}return false;};
    code_.mmEnabled=hasMm(hasMm,program.declarations);
    const auto hasInput=[&](const auto& self,const std::vector<std::unique_ptr<Declaration>>& declarations)->bool
    {for(const auto& declaration:declarations)if(declaration){if(const auto* import=dynamic_cast<const UsingDeclaration*>(declaration.get());import&&(import->name=="InputManager"||import->name=="Input"))return true;if(const auto* import=dynamic_cast<const ImportDeclaration*>(declaration.get());import&&(import->path=="InputManager"||import->path=="Input"))return true;if(const auto* ns=dynamic_cast<const NamespaceDeclaration*>(declaration.get());ns&&self(self,ns->declarations))return true;}return false;};
    inputManagerEnabled_=hasInput(hasInput,program.declarations);
    const auto hasWm=[&](const auto& self,const std::vector<std::unique_ptr<Declaration>>& declarations)->bool
    {for(const auto& declaration:declarations)if(declaration){if(const auto* import=dynamic_cast<const UsingDeclaration*>(declaration.get());import&&(import->name=="Wm"||import->name=="UI"))return true;if(const auto* import=dynamic_cast<const ImportDeclaration*>(declaration.get());import&&(import->path=="Wm"||import->path=="UI"))return true;if(const auto* ns=dynamic_cast<const NamespaceDeclaration*>(declaration.get());ns&&self(self,ns->declarations))return true;}return false;};
    wmEnabled_=hasWm(hasWm,program.declarations);
    const auto addNative=[this](const StandardLibraryFunction& entry)
    {
        const std::string name(entry.name),nameSpace(entry.nameSpace);
        const std::string qualified=nameSpace.empty()?name:nameSpace+"."+name;
        const auto id=static_cast<std::uint32_t>(code_.functions.size());functionIds_[qualified]=id;
        if(entry.module=="Core")functionIds_["Core."+name]=id;
        FunctionMetadata f;f.id=id;f.name=intern(name);f.qualifiedName=intern(qualified);f.nameSpace=intern(nameSpace);f.className=intern("");f.returnType=intern(std::string(entry.returnType));f.isNative=true;f.variadic=entry.variadic;
        f.parameterCount=static_cast<std::uint16_t>(entry.parameterTypes.size());
        for(std::size_t i=0;i<entry.parameterTypes.size();++i){f.parameterNames.push_back(intern("arg"+std::to_string(i)));f.parameterTypes.push_back(intern(std::string(entry.parameterTypes[i])));}
        code_.functions.push_back(std::move(f));
    };
    for(const auto& entry:StandardLibrary::functions())
    {
        const bool enabled=entry.module=="Core"||entry.module=="Math"||
            (entry.module=="InputManager"&&inputManagerEnabled_)||
            (entry.module=="Mm"&&code_.mmEnabled)||(entry.module=="Wm"&&wmEnabled_);
        if(enabled)addNative(entry);
    }
    if(inputManagerEnabled_){functionIds_["key"]=functionIds_.at("InputManager.key");functionIds_["WaitForInput"]=functionIds_.at("InputManager.WaitForInput");}
    collect(program.declarations,"");
    const auto bindSymbolAlias=[&](const std::string& target,const std::string& alias)
    {
        if(const auto fn=functionIds_.find(target);fn!=functionIds_.end())functionIds_[alias]=fn->second;
        if(const auto cls=classIds_.find(target);cls!=classIds_.end())classIds_[alias]=cls->second;
        if(const auto global=globals_.find(target);global!=globals_.end())globals_[alias]=global->second;
    };
    const auto processImports=[&](const auto& self,const std::vector<std::unique_ptr<Declaration>>& declarations)->void
    {
        for(const auto& declaration:declarations)if(declaration)
        {
            if(const auto* import=dynamic_cast<const ImportDeclaration*>(declaration.get());import&&import->alias)
            {
                const std::string alias=import->alias->name;
                if(import->targetKind==ImportTargetKind::Module||import->targetKind==ImportTargetKind::Namespace)
                    namespaceAliases_[alias]=import->resolvedNamespace.empty()?import->resolvedModule:import->resolvedNamespace;
                else if(import->targetKind==ImportTargetKind::Builtin)
                {
                    const auto parts=splitQualified(import->path);
                    if(parts.size()==1)namespaceAliases_[alias]=import->path;
                    else {const auto last=parts.back();std::string owner;for(std::size_t i=0;i+1<parts.size();++i){if(!owner.empty())owner+='.';owner+=parts[i];}bindSymbolAlias(owner+"."+last,alias);}
                }
                else if(import->targetKind==ImportTargetKind::Symbol)
                    bindSymbolAlias(import->resolvedNamespace+"."+import->resolvedSymbol,alias);
            }
            else if(const auto* usingDecl=dynamic_cast<const UsingDeclaration*>(declaration.get()))
            {
                if(usingDecl->name=="Mm"||usingDecl->name=="Wm"||usingDecl->name=="UI"||usingDecl->name=="InputManager"||usingDecl->name=="Input"||usingDecl->name=="Math"||usingDecl->name=="String")continue;
                const std::string prefix=usingDecl->name+".";
                for(const auto& work:functions_)if(work.ast&&work.classId==NoFunction&&work.ns==usingDecl->name)
                    functionIds_[work.ast->name]=work.id;
                for(const auto& work:classes_)if(work.ns==usingDecl->name)classIds_[work.ast->name]=work.id;
                for(const auto& global:code_.globals)
                {
                    const auto qualified=internedString(code_,global.qualifiedName);
                    if(qualified.starts_with(prefix))globals_[qualified.substr(prefix.size())]=Slot{global.slot,internedString(code_,global.type),true,false,NoFunction};
                }
            }
            else if(const auto* ns=dynamic_cast<const NamespaceDeclaration*>(declaration.get()))self(self,ns->declarations);
        }
    };
    processImports(processImports,program.declarations);
    std::function<void(const Statement&,const std::string&)> collectQuitHandlers;
    collectQuitHandlers=[&](const Statement& statement,const std::string& ns)
    {
        if(const auto* quit=dynamic_cast<const WmOnQuitStatement*>(&statement))
        {
            const auto id=static_cast<std::uint32_t>(code_.functions.size());
            const std::string name="__WmOnQuit_"+std::to_string(quitHandlerIds_.size());
            const std::string full=qualify(ns,name);
            FunctionMetadata fn;fn.id=id;fn.name=intern(name);fn.qualifiedName=intern(full);
            fn.nameSpace=intern(ns);fn.className=intern("");fn.returnType=intern("void");
            code_.functions.push_back(std::move(fn));functions_.push_back({nullptr,id,ns,NoFunction,false,quit->body.get()});
            quitHandlerIds_[quit]=id;
            if(quit->body)collectQuitHandlers(*quit->body,ns);
            return;
        }
        if(const auto* block=dynamic_cast<const BlockStatement*>(&statement))
        {
            for(const auto& child:block->statements)if(child)collectQuitHandlers(*child,ns);
        }
        else if(const auto* branch=dynamic_cast<const IfStatement*>(&statement))
        {if(branch->thenBranch)collectQuitHandlers(*branch->thenBranch,ns);if(branch->elseBranch)collectQuitHandlers(*branch->elseBranch,ns);}
        else if(const auto* loop=dynamic_cast<const WhileStatement*>(&statement)){if(loop->body)collectQuitHandlers(*loop->body,ns);}
        else if(const auto* loop=dynamic_cast<const ForStatement*>(&statement)){if(loop->initializer)collectQuitHandlers(*loop->initializer,ns);if(loop->body)collectQuitHandlers(*loop->body,ns);}
    };
    const auto collectQuitFromDeclarations=[&](const auto& self,const std::vector<std::unique_ptr<Declaration>>& declarations,const std::string& ns)->void
    {
        for(const auto& declaration:declarations)if(declaration)
        {
            if(const auto* space=dynamic_cast<const NamespaceDeclaration*>(declaration.get()))self(self,space->declarations,qualify(ns,space->name));
            else if(const auto* fn=dynamic_cast<const FunctionDeclaration*>(declaration.get());fn&&fn->body)collectQuitHandlers(*fn->body,ns);
            else if(const auto* cls=dynamic_cast<const ClassDeclaration*>(declaration.get()))for(const auto& method:cls->methods)if(method&&method->body)collectQuitHandlers(*method->body,ns);
        }
    };
    collectQuitFromDeclarations(collectQuitFromDeclarations,program.declarations,"");
    // Global initialization and entry point are emitted as a synthetic function.
    const auto entryId=static_cast<std::uint32_t>(code_.functions.size());
    FunctionMetadata entry; entry.id=entryId; entry.name=intern("__entry"); entry.qualifiedName=intern("__entry");
    entry.nameSpace=intern(""); entry.className=intern(""); entry.returnType=intern("void");
    code_.functions.push_back(entry); code_.entryFunctionId=entryId;
    FunctionMetadata& e=code_.functions.back(); e.startInstruction=static_cast<std::uint32_t>(code_.instructions.size());
    currentFunction_=entryId; currentClass_=NoFunction; scopes_.clear(); debugScopes_.clear(); nextDebugScopeId_=0;
    pushScope(); nextLocal_=0;
    if(includeDebugInfo_)
    {
        code_.functionSourceFiles.resize(code_.functions.size(),NoDebugString);
        code_.functionSourceLines.resize(code_.functions.size(),0);
        code_.functionSourceColumns.resize(code_.functions.size(),0);
        code_.functionVariables.resize(code_.functions.size());
        if(!program.modules.empty())
        {
            for(const auto& module:program.modules)
                if(module)code_.debugModules.push_back({intern(module->name),intern(module->nameSpace),intern(module->filePath)});
        }
        else if(!sourceFile_.empty())code_.debugModules.push_back({intern("main"),intern(""),intern(sourceFile_)});
        const auto entryFile=intern(sourceFile_);
        code_.functionSourceFiles[entryId]=entryFile;
        code_.functionSourceLines[entryId]=1; code_.functionSourceColumns[entryId]=1;
    }
    emitDeclarations(program.declarations,"");
    // Call Main.Program.Main when present; class main receives a freshly allocated receiver.
    auto mainIt=functionIds_.find("Main.Program.Main");
    if(mainIt==functionIds_.end()) mainIt=functionIds_.find("Main");
    if(mainIt!=functionIds_.end())
    {
        const auto& target=function(mainIt->second);
        if(target.parameterCount!=0)throw BytecodeError("Entry point Main must not declare parameters.");
        if(target.hasReceiver)
        {
            const auto classIt=classIds_.find("Main.Program");
            if(classIt==classIds_.end()) throw BytecodeError("Entry method's class was not found.");
            emit(Opcode::NewObject,{}, {classIt->second,code_.mmEnabled?1:0});
            const auto init=classes_.at(classIt->second).initializer;
            emit(Opcode::Dup,{});emit(Opcode::Call,{}, {init,1});
            emit(Opcode::Call,{}, {target.id,1});
        }
        else emit(Opcode::Call,{}, {target.id,0});
        if(internedString(code_,target.returnType)!="void") emit(Opcode::Pop,{});
    }
    emit(Opcode::Return,{}, {0});
    e.instructionCount=static_cast<std::uint32_t>(code_.instructions.size()-e.startInstruction);
    e.localCount=0;
    for(const FunctionWork& work:functions_) emitFunction(work);
    // Keep function metadata ordered by id: the synthetic entry was allocated before emission.
    return code_;
}

const FunctionMetadata& BytecodeGenerator::function(const std::uint32_t id) const
{ if(id>=code_.functions.size()) throw BytecodeError("Invalid function reference."); return code_.functions[id]; }

void BytecodeGenerator::emitFunction(const FunctionWork& work)
{
    currentFunction_=work.id; currentClass_=work.classId; currentNamespace_=work.ns;
    nextLocal_=0; scopes_.clear(); debugScopes_.clear(); nextDebugScopeId_=0; pushScope(); loops_.clear();
    auto& meta=code_.functions.at(work.id); meta.startInstruction=static_cast<std::uint32_t>(code_.instructions.size());
    const SourceLocation location=work.ast?work.ast->location:(work.callbackBody?work.callbackBody->location:
        (work.classId!=NoFunction?classes_[work.classId].ast->location:SourceLocation{sourceFile_,1,1}));
    if(includeDebugInfo_)
    {
        code_.functionSourceFiles.at(work.id)=intern(location.filename.empty()?sourceFile_:location.filename);
        code_.functionSourceLines.at(work.id)=static_cast<std::uint32_t>(location.line);
        code_.functionSourceColumns.at(work.id)=static_cast<std::uint32_t>(location.column);
    }
    if(work.classId!=NoFunction)
    {
        const auto slot=nextLocal_++;scopes_.back()["this"]={slot,classes_[work.classId].ast->name,false,false,NoFunction};
        recordDebugVariable("this",classes_[work.classId].ast->name,slot,location,false,true);
    }
    if(work.initializer)
    {
        const auto& cls=*classes_[work.classId].ast;
        for(std::size_t i=0;i<cls.fields.size();++i)
        {
            emit(Opcode::LoadLocal,cls.fields[i]->location,{0});
            if(cls.fields[i]->initializer){const auto from=emitExpression(*cls.fields[i]->initializer);convert(from,cls.fields[i]->type,cls.fields[i]->location);}
            else emitDefault(cls.fields[i]->type,cls.fields[i]->location);
            emit(Opcode::SetField,cls.fields[i]->location,{work.classId,static_cast<std::int64_t>(i)});
            emit(Opcode::Pop,cls.fields[i]->location);
        }
    }
    else
    {
        if(work.ast)
        {
            for(const auto& p:work.ast->parameters)
            {
                const auto slot=temp(p.location);scopes_.back()[p.name]={slot,p.type,false,false,NoFunction};
                recordDebugVariable(p.name,p.type,slot,p.location,true);
            }
            if(work.ast->body) emitStatement(*work.ast->body);
        }
        else if(work.callbackBody)emitStatement(*work.callbackBody);
    }
    if(work.initializer || work.callbackBody || (work.ast&&work.ast->returnType=="void")) emit(Opcode::Return,location,{0});
    meta.instructionCount=static_cast<std::uint32_t>(code_.instructions.size()-meta.startInstruction);
    if(nextLocal_>UINT16_MAX)throw BytecodeError("Function has too many local slots.",location);
    meta.localCount=static_cast<std::uint16_t>(nextLocal_);
    while(!debugScopes_.empty())popScope();
}

void BytecodeGenerator::pushScope()
{
    scopes_.emplace_back();
    if(includeDebugInfo_)debugScopes_.emplace_back();
    ++nextDebugScopeId_;
}

void BytecodeGenerator::popScope()
{
    if(scopes_.empty())return;
    if(includeDebugInfo_&&!debugScopes_.empty())
    {
        auto& variables=code_.functionVariables.at(currentFunction_);
        for(const auto index:debugScopes_.back())
            if(index<variables.size())variables[index].scopeEndInstruction=static_cast<std::uint32_t>(code_.instructions.size());
        debugScopes_.pop_back();
    }
    scopes_.pop_back();
}

void BytecodeGenerator::recordDebugVariable(const std::string& name,const std::string& type,
    const std::uint32_t slot,const SourceLocation& location,const bool isParameter,const bool isReceiver)
{
    if(!includeDebugInfo_||currentFunction_==NoFunction||debugScopes_.empty())return;
    auto& variables=code_.functionVariables.at(currentFunction_);
    const auto file=location.filename.empty()?sourceFile_:location.filename;
    variables.push_back({intern(name),intern(type),slot,static_cast<std::uint32_t>(code_.instructions.size()),
        UINT32_MAX,intern(file),static_cast<std::uint32_t>(location.line),static_cast<std::uint32_t>(location.column),
        nextDebugScopeId_,isParameter,isReceiver});
    debugScopes_.back().push_back(variables.size()-1);
}

BytecodeGenerator::Slot BytecodeGenerator::resolve(const std::string& name,const SourceLocation& loc) const
{
    for(auto it=scopes_.rbegin();it!=scopes_.rend();++it){auto f=it->find(name);if(f!=it->end())return f->second;}
    if(currentClass_!=NoFunction)
    {
        auto f=fields_.find(std::to_string(currentClass_)+":"+name);
        if(f!=fields_.end())return {f->second,classes_.at(currentClass_).ast->fields.at(f->second)->type,false,true,currentClass_};
    }
    auto g=globals_.find(qualify(currentNamespace_,name)); if(g!=globals_.end())return g->second;
    g=globals_.find(name); if(g!=globals_.end())return g->second;
    throw BytecodeError("Invalid variable reference '"+name+"'.",loc);
}
void BytecodeGenerator::convert(const std::string& from,const std::string& to,const SourceLocation& loc)
{
    if(from==to||from=="<unknown>"||to=="<unknown>")return;
    if(from=="var"||to=="var"||from=="any"||to=="any")return;
    if(TypeSystem::isNumeric(from)&&to=="float"){emit(Opcode::ConvertFloat,loc);return;}
    if(TypeSystem::isNumeric(from)&&to=="double"){emit(Opcode::ConvertDouble,loc);return;}
    if(from==to)return;
    if(TypeSystem::isNumeric(from)&&TypeSystem::isNumeric(to))
    {
        const auto width=[](const std::string& t){return t=="int8"?8:t=="int16"?16:t=="int32"?32:64;};
        if(width(from)<=width(to))return;
        auto it=functionIds_.find(to);if(it==functionIds_.end())throw BytecodeError("Missing integer conversion.",loc);emit(Opcode::Call,loc,{it->second,1});return;
    }
    if(from=="<field>"||from=="<call>")return;
    throw BytecodeError("Invalid type conversion from '"+from+"' to '"+to+"'.",loc);
}

void BytecodeGenerator::emitDefault(const std::string& type,const SourceLocation& loc)
{
    if(type=="int"){auto c=constant(ConstantKind::Integer,std::int64_t{0});emit(Opcode::PushInt,loc,{c});}
    else if(type=="float"){auto c=constant(ConstantKind::Float,0.0f);emit(Opcode::PushFloat,loc,{c});}
    else if(type=="double"){auto c=constant(ConstantKind::Double,0.0);emit(Opcode::PushDouble,loc,{c});}
    else if(type=="bool"){auto c=constant(ConstantKind::Boolean,false);emit(Opcode::PushBool,loc,{c});}
    else {auto c=constant(ConstantKind::Null,std::monostate{});emit(Opcode::PushNull,loc,{c});}
}
std::string BytecodeGenerator::emitPointerAllocation(const NewExpression& creation)
{
    std::string elementType=creation.typeName;while(!elementType.empty()&&elementType.back()=='*')elementType.pop_back();
    if(const auto* cls=resolveClass(elementType);cls&&!creation.arraySize)
    {
        emit(Opcode::NewObject,creation.location,{cls->id,0});emit(Opcode::Dup,creation.location);
        emit(Opcode::Call,creation.location,{classes_[cls->id].initializer,1});
        emit(Opcode::NewPointer,creation.location,{intern(elementType),1});return elementType+"*";
    }
    if(creation.arraySize)emitExpression(*creation.arraySize);
    else emit(Opcode::PushInt,creation.location,{constant(ConstantKind::Integer,std::int64_t{1})});
    emit(Opcode::NewPointer,creation.location,{intern(elementType),0});return elementType+"*";
}
std::string BytecodeGenerator::emitExpressionAs(const Expression& expression,const std::string& expectedType)
{
    if(!expectedType.empty()&&expectedType.back()=='*')
    {
        if(const auto* creation=dynamic_cast<const NewExpression*>(&expression))
        {
            std::string elementType=expectedType.substr(0,expectedType.size()-1);
            if(creation->typeName==elementType)return emitPointerAllocation(*creation);
        }
    }
    const auto actual=emitExpression(expression);convert(actual,expectedType,expression.location);return expectedType;
}
void BytecodeGenerator::emitVariable(const VariableDeclaration& v)
{
    Slot slot;
    if(scopes_.size()==1 && currentFunction_==NoFunction) slot=globals_.at(qualify(currentNamespace_,v.name));
    else
    {
        slot={temp(v.location),v.type,false,false,NoFunction};scopes_.back()[v.name]=slot;
        recordDebugVariable(v.name,v.type,slot.index,v.location);
    }
    if(v.initializer)
    {
        if(const auto* init=dynamic_cast<const ArrayInitializerExpression*>(v.initializer.get()))
        {
            const std::string elementType=v.type.size()>2?v.type.substr(0,v.type.size()-2):"<unknown>";
            for(const auto& item:init->elements){const auto from=emitExpression(*item);convert(from,elementType,item->location);}
            emit(Opcode::NewArray,v.location,{static_cast<std::int64_t>(init->elements.size())});
        }
        else emitExpressionAs(*v.initializer,v.type);
    }
    else emitDefault(v.type,v.location);
    emit(slot.global?Opcode::StoreGlobal:Opcode::StoreLocal,v.location,{slot.index});
}

void BytecodeGenerator::emitStatement(const Statement& s)
{
    if(const auto* quit=dynamic_cast<const WmOnQuitStatement*>(&s))
    {
        const auto id=quitHandlerIds_.find(quit);if(id==quitHandlerIds_.end())throw BytecodeError("Missing Wm.OnQuit callback function.",s.location);
        emit(Opcode::PushInt,s.location,{constant(ConstantKind::Integer,static_cast<std::int64_t>(id->second))});
        emit(Opcode::Call,s.location,{functionIds_.at("Wm.OnQuit"),1});return;
    }
    if(const auto* block=dynamic_cast<const BlockStatement*>(&s))
    {pushScope();for(const auto& child:block->statements)emitStatement(*child);popScope();return;}
    if(const auto* v=dynamic_cast<const VariableDeclaration*>(&s)){emitVariable(*v);return;}
    if(const auto* es=dynamic_cast<const ExpressionStatement*>(&s)){if(es->expression){const auto t=emitExpression(*es->expression);if(t!="void")emit(Opcode::Pop,s.location);}return;}
    if(const auto* branch=dynamic_cast<const IfStatement*>(&s))
    {
        emitExpression(*branch->condition);const auto jf=emit(Opcode::JumpIfFalse,s.location,{-1});
        emitStatement(*branch->thenBranch);
        if(branch->elseBranch){const auto j=emit(Opcode::Jump,s.location,{-1});patch(jf,code_.instructions.size());emitStatement(*branch->elseBranch);patch(j,code_.instructions.size());}
        else patch(jf,code_.instructions.size());return;
    }
    if(const auto* loop=dynamic_cast<const WhileStatement*>(&s))
    {
        const auto start=code_.instructions.size();emitExpression(*loop->condition);const auto exit=emit(Opcode::JumpIfFalse,s.location,{-1});
        loops_.push_back({start,{},{}});emitStatement(*loop->body);for(auto j:loops_.back().continues)patch(j,start);
        emit(Opcode::Jump,s.location,{static_cast<std::int64_t>(start)});const auto end=code_.instructions.size();patch(exit,end);
        for(auto j:loops_.back().breaks)patch(j,end);loops_.pop_back();return;
    }
    if(const auto* loop=dynamic_cast<const ForStatement*>(&s))
    {
        pushScope();if(loop->initializer)emitStatement(*loop->initializer);const auto condition=code_.instructions.size();
        std::size_t exit=SIZE_MAX;if(loop->condition){emitExpression(*loop->condition);exit=emit(Opcode::JumpIfFalse,s.location,{-1});}
        loops_.push_back({0,{},{}});emitStatement(*loop->body);const auto inc=code_.instructions.size();
        for(auto j:loops_.back().continues)patch(j,inc);if(loop->increment){auto t=emitExpression(*loop->increment);if(t!="void")emit(Opcode::Pop,s.location);}
        emit(Opcode::Jump,s.location,{static_cast<std::int64_t>(condition)});const auto end=code_.instructions.size();if(exit!=SIZE_MAX)patch(exit,end);
        for(auto j:loops_.back().breaks)patch(j,end);loops_.pop_back();popScope();return;
    }
    if(dynamic_cast<const BreakStatement*>(&s)){if(loops_.empty())throw BytecodeError("break outside loop",s.location);loops_.back().breaks.push_back(emit(Opcode::Jump,s.location,{-1}));return;}
    if(dynamic_cast<const ContinueStatement*>(&s)){if(loops_.empty())throw BytecodeError("continue outside loop",s.location);loops_.back().continues.push_back(emit(Opcode::Jump,s.location,{-1}));return;}
    if(const auto* deletion=dynamic_cast<const DeleteStatement*>(&s)){if(!deletion->target)throw BytecodeError("delete has no target.",s.location);emitExpression(*deletion->target);emit(Opcode::Free,s.location);return;}
    if(const auto* ret=dynamic_cast<const ReturnStatement*>(&s)){if(ret->value){const auto from=emitExpression(*ret->value);convert(from,internedString(code_,function(currentFunction_).returnType),s.location);emit(Opcode::Return,s.location,{1});}else emit(Opcode::Return,s.location,{0});return;}
    if(dynamic_cast<const Declaration*>(&s)) throw BytecodeError("Unsupported declaration in statement position.",s.location);
    throw BytecodeError("Unsupported AST statement.",s.location);
}

std::string BytecodeGenerator::typeOf(const Expression& e) const
{
    if(const auto* l=dynamic_cast<const LiteralExpression*>(&e))return typeName(l->literalType);
    if(const auto* id=dynamic_cast<const IdentifierExpression*>(&e)){try{return resolve(id->name,e.location).type;}catch(...){return "<unknown>";}}
    if(const auto* n=dynamic_cast<const NewExpression*>(&e))return n->pointerAllocation?n->typeName+"*":n->typeName;
    if(const auto* a=dynamic_cast<const ArrayAccessExpression*>(&e)){auto t=typeOf(*a->array);if(t.size()>2&&t.substr(t.size()-2)=="[]")t.resize(t.size()-2);else if(!t.empty()&&t.back()=='*')t.pop_back();return t;}
    if(const auto* u=dynamic_cast<const UnaryExpression*>(&e)){auto t=typeOf(*u->operand);if(u->op=="*"&&!t.empty()&&t.back()=='*')t.pop_back();return t;}
    if(const auto* b=dynamic_cast<const BinaryExpression*>(&e)){if(b->op=="=="||b->op=="!="||b->op=="<"||b->op==">"||b->op=="<="||b->op==">="||b->op=="&&"||b->op=="||")return "bool";const auto l=typeOf(*b->left),r=typeOf(*b->right);if(l=="var"||r=="var")return "var";if(l=="Vector2"||l=="Vector3"||l=="Vector4")return l;if(l=="double"||r=="double")return "double";if(l=="float"||r=="float")return "float";return TypeSystem::numericPromotion(l,r).empty()?l:TypeSystem::numericPromotion(l,r);}
    if(const auto* m=dynamic_cast<const MemberAccessExpression*>(&e))
    {
        if(const auto* id=dynamic_cast<const IdentifierExpression*>(m->object.get());id&&id->name=="Wm"&&(m->member=="isOpen"||m->member=="isAvailable"))return "bool";
        if(m->member=="Length")return "int";
        if(inputManagerEnabled_)
        {
            if(const auto* id=dynamic_cast<const IdentifierExpression*>(m->object.get());id&&id->name=="KeyCode"&&keyCodeValue(m->member))return "int";
            if(const auto* call=dynamic_cast<const FunctionCallExpression*>(m->object.get()))
                if(const auto* callee=dynamic_cast<const IdentifierExpression*>(call->callee.get());callee&&callee->name=="key")return "bool";
            if(m->member=="Read"&&typeOf(*m->object)=="InputStick")return "InputStickRead";
            if((m->member=="X"||m->member=="Y")&&typeOf(*m->object)=="InputStickRead")return "float";
        }
        auto type=typeOf(*m->object);if(m->throughPointer&&!type.empty()&&type.back()=='*')type.pop_back();
        if(type=="Vector2"||type=="Vector3"||type=="Vector4"||type=="Color")return "double";
        const auto* cls=resolveClass(type);if(cls)for(const auto& f:cls->ast->fields)if(f->name==m->member)return f->type;
    }
    if(const auto* a=dynamic_cast<const AssignmentExpression*>(&e))return typeOf(*a->target);
    if(const auto* call=dynamic_cast<const FunctionCallExpression*>(&e))
    {
        if(const auto* id=dynamic_cast<const IdentifierExpression*>(call->callee.get()))
        {
            if(id->name=="Vector2"||id->name=="Vector3"||id->name=="Vector4"||id->name=="Color"||id->name=="bin"||id->name=="int8"||id->name=="int16"||id->name=="int32"||id->name=="int64")return id->name;
        }
        if(inputManagerEnabled_)
        {
            if(const auto* id=dynamic_cast<const IdentifierExpression*>(call->callee.get());id&&id->name=="key")return "InputKeyState";
            if(const auto* member=dynamic_cast<const MemberAccessExpression*>(call->callee.get()))
                if(const auto* base=dynamic_cast<const IdentifierExpression*>(member->object.get());base&&base->name=="Input"&&member->member=="Stick")return "InputStick";
        }
        return "<call>";
    }
    return "<unknown>";
}

std::string BytecodeGenerator::emitExpression(const Expression& e)
{
    if(const auto* l=dynamic_cast<const LiteralExpression*>(&e))
    {
        if(l->literalType==TokenType::Integer){std::int64_t x=0;auto [p,ec]=std::from_chars(l->value.data(),l->value.data()+l->value.size(),x);if(ec!=std::errc{}||p!=l->value.data()+l->value.size())throw BytecodeError("Invalid integer literal.",e.location);emit(Opcode::PushInt,e.location,{constant(ConstantKind::Integer,x)});return "int";}
        if(l->literalType==TokenType::FloatLiteral){char* end=nullptr;const float x=std::strtof(l->value.c_str(),&end);if(end!=l->value.c_str()+l->value.size())throw BytecodeError("Invalid float literal.",e.location);emit(Opcode::PushFloat,e.location,{constant(ConstantKind::Float,x)});return "float";}
        if(l->literalType==TokenType::StringLiteral){emit(Opcode::PushString,e.location,{constant(ConstantKind::String,intern(l->value))});return "string";}
        if(l->literalType==TokenType::CharLiteral){emit(Opcode::PushChar,e.location,{constant(ConstantKind::Character,intern(l->value))});return "char";}
        if(l->literalType==TokenType::True||l->literalType==TokenType::False){emit(Opcode::PushBool,e.location,{constant(ConstantKind::Boolean,l->literalType==TokenType::True)});return "bool";}
    }
    if(const auto* id=dynamic_cast<const IdentifierExpression*>(&e)){const Slot s=resolve(id->name,e.location);if(s.field){emit(Opcode::LoadLocal,e.location,{0});emit(Opcode::GetField,e.location,{s.classId,s.index});}else emit(s.global?Opcode::LoadGlobal:Opcode::LoadLocal,e.location,{s.index});return s.type;}
    if(const auto* call=dynamic_cast<const FunctionCallExpression*>(&e)){emitCall(*call);if(!call->genericArgument.empty())return "WmWindow";const auto* f=resolveFunction(*call->callee);if(f)return internedString(code_,function(f->id).returnType);std::string key;if(const auto* id=dynamic_cast<const IdentifierExpression*>(call->callee.get()))key=id->name;else if(const auto* member=dynamic_cast<const MemberAccessExpression*>(call->callee.get()))if(const auto* base=dynamic_cast<const IdentifierExpression*>(member->object.get()))key=base->name+"."+member->member;const auto it=functionIds_.find(key);return it==functionIds_.end()?"<call>":internedString(code_,function(it->second).returnType);}
    if(const auto* a=dynamic_cast<const AssignmentExpression*>(&e))
    {
        const auto combine=[&](){return a->op=="+="?Opcode::Add:a->op=="-="?Opcode::Sub:a->op=="*="?Opcode::Mul:a->op=="/="?Opcode::Div:Opcode::Mod;};
        if(const auto* id=dynamic_cast<const IdentifierExpression*>(a->target.get()))
        {
            Slot s=resolve(id->name,e.location);
            if(a->op!="="){if(s.field){emit(Opcode::LoadLocal,e.location,{0});emit(Opcode::Dup,e.location);emit(Opcode::GetField,e.location,{s.classId,s.index});}else emit(s.global?Opcode::LoadGlobal:Opcode::LoadLocal,e.location,{s.index});const auto from=emitExpression(*a->value);convert(from,s.type,e.location);emit(combine(),e.location);}
            else {if(s.field)emit(Opcode::LoadLocal,e.location,{0});emitExpressionAs(*a->value,s.type);}
            if(s.field)emit(Opcode::SetField,e.location,{s.classId,s.index});else {emit(Opcode::Dup,e.location);emit(s.global?Opcode::StoreGlobal:Opcode::StoreLocal,e.location,{s.index});}return s.type;
        }
        if(const auto* member=dynamic_cast<const MemberAccessExpression*>(a->target.get()))
        {
            std::string owner=typeOf(*member->object);if(member->throughPointer&&!owner.empty()&&owner.back()=='*')owner.pop_back();const auto* cls=resolveClass(owner);if(!cls)throw BytecodeError("Unknown field owner type '"+owner+"'.",e.location);
            const auto fi=fields_.find(std::to_string(cls->id)+":"+member->member);if(fi==fields_.end())throw BytecodeError("Unknown field '"+member->member+"'.",e.location);
            const auto receiver=temp(e.location);emitExpression(*member->object);emit(Opcode::StoreLocal,e.location,{receiver});
            const auto fieldType=cls->ast->fields.at(fi->second)->type;
            if(a->op!="="){emit(Opcode::LoadLocal,e.location,{receiver});if(member->throughPointer)emit(Opcode::Dereference,e.location);emit(Opcode::GetField,e.location,{cls->id,fi->second});const auto from=emitExpression(*a->value);convert(from,fieldType,e.location);emit(combine(),e.location);}else emitExpressionAs(*a->value,fieldType);
            const auto value=temp(e.location);emit(Opcode::StoreLocal,e.location,{value});emit(Opcode::LoadLocal,e.location,{receiver});if(member->throughPointer)emit(Opcode::Dereference,e.location);emit(Opcode::LoadLocal,e.location,{value});emit(Opcode::SetField,e.location,{cls->id,fi->second});return "<field>";
        }
        if(const auto* array=dynamic_cast<const ArrayAccessExpression*>(a->target.get()))
        {
            const auto ref=temp(e.location),idx=temp(e.location);emitExpression(*array->array);emit(Opcode::StoreLocal,e.location,{ref});emitExpression(*array->index);emit(Opcode::StoreLocal,e.location,{idx});
            const auto elementType=typeOf(*array);
            if(a->op!="="){emit(Opcode::LoadLocal,e.location,{ref});emit(Opcode::LoadLocal,e.location,{idx});emit(Opcode::ArrayGet,e.location);const auto from=emitExpression(*a->value);convert(from,elementType,e.location);emit(combine(),e.location);}else emitExpressionAs(*a->value,elementType);
            const auto value=temp(e.location);emit(Opcode::StoreLocal,e.location,{value});emit(Opcode::LoadLocal,e.location,{ref});emit(Opcode::LoadLocal,e.location,{idx});emit(Opcode::LoadLocal,e.location,{value});emit(Opcode::ArraySet,e.location);return typeOf(*array);
        }
        if(const auto* unary=dynamic_cast<const UnaryExpression*>(a->target.get());unary&&unary->op=="*")
        {
            const auto type=typeOf(*unary->operand);if(type.empty()||type.back()!='*')throw BytecodeError("Dereference assignment target is not a pointer.",e.location);
            emitExpression(*unary->operand);emitExpressionAs(*a->value,type.substr(0,type.size()-1));emit(Opcode::StorePointer,e.location);return type.substr(0,type.size()-1);
        }
        throw BytecodeError("Assignment target form is not supported.",e.location);
    }
    if(const auto* b=dynamic_cast<const BinaryExpression*>(&e))
    {
        if(b->op=="&&"||b->op=="||"){
            emitExpression(*b->left);emit(Opcode::Dup,e.location);const auto jump=emit(b->op=="&&"?Opcode::JumpIfFalse:Opcode::JumpIfTrue,e.location,{-1});emit(Opcode::Pop,e.location);emitExpression(*b->right);patch(jump,code_.instructions.size());return "bool";
        }
        const std::string lt=typeOf(*b->left),rt=typeOf(*b->right);
        const bool numeric=TypeSystem::isNumeric(lt)&&TypeSystem::isNumeric(rt);
        const std::string promoted=numeric?TypeSystem::numericPromotion(lt,rt):"";
        const std::string left=emitExpression(*b->left);if(numeric)convert(left,promoted,b->left->location);
        const std::string right=emitExpression(*b->right);if(numeric)convert(right,promoted,b->right->location);
        static const std::unordered_map<std::string,Opcode> ops={{"+",Opcode::Add},{"-",Opcode::Sub},{"*",Opcode::Mul},{"/",Opcode::Div},{"%",Opcode::Mod},{"==",Opcode::Equal},{"!=",Opcode::NotEqual},{"<",Opcode::Less},{"<=",Opcode::LessEqual},{">",Opcode::Greater},{">=",Opcode::GreaterEqual}};
        auto it=ops.find(b->op);if(it==ops.end())throw BytecodeError("Unsupported binary operator '"+b->op+"'.",e.location);emit(it->second,e.location);return typeOf(e);
    }
    if(const auto* u=dynamic_cast<const UnaryExpression*>(&e))
    {
        if(u->op=="*"){emitExpression(*u->operand);emit(Opcode::Dereference,e.location);return typeOf(e);}
        if(u->op=="++"||u->op=="--"){
            const auto op=u->op=="++"?Opcode::Add:Opcode::Sub;
            const auto one=[&](){emit(Opcode::PushInt,e.location,{constant(ConstantKind::Integer,1)});};
            if(const auto* id=dynamic_cast<const IdentifierExpression*>(u->operand.get()))
            {
                Slot s=resolve(id->name,e.location);
                if(!s.field)
                {
                    emit(s.global?Opcode::LoadGlobal:Opcode::LoadLocal,e.location,{s.index});
                    if(u->isPostfix)emit(Opcode::Dup,e.location);one();emit(op,e.location);
                    if(!u->isPostfix)emit(Opcode::Dup,e.location);emit(s.global?Opcode::StoreGlobal:Opcode::StoreLocal,e.location,{s.index});return s.type;
                }
                const auto oldValue=temp(e.location),newValue=temp(e.location);
                emit(Opcode::LoadLocal,e.location,{0});emit(Opcode::GetField,e.location,{s.classId,s.index});
                if(u->isPostfix){emit(Opcode::StoreLocal,e.location,{oldValue});emit(Opcode::LoadLocal,e.location,{oldValue});}
                one();emit(op,e.location);emit(Opcode::StoreLocal,e.location,{newValue});
                emit(Opcode::LoadLocal,e.location,{0});emit(Opcode::LoadLocal,e.location,{newValue});emit(Opcode::SetField,e.location,{s.classId,s.index});
                if(u->isPostfix){emit(Opcode::Pop,e.location);emit(Opcode::LoadLocal,e.location,{oldValue});}return s.type;
            }
            if(const auto* member=dynamic_cast<const MemberAccessExpression*>(u->operand.get()))
            {
                const auto owner=typeOf(*member->object);const auto* cls=resolveClass(owner);if(!cls)throw BytecodeError("Unknown field owner type '"+owner+"'.",e.location);
                const auto found=fields_.find(std::to_string(cls->id)+":"+member->member);if(found==fields_.end())throw BytecodeError("Unknown field '"+member->member+"'.",e.location);
                const auto receiver=temp(e.location),oldValue=temp(e.location),newValue=temp(e.location);
                emitExpression(*member->object);emit(Opcode::StoreLocal,e.location,{receiver});emit(Opcode::LoadLocal,e.location,{receiver});emit(Opcode::GetField,e.location,{cls->id,found->second});
                if(u->isPostfix){emit(Opcode::StoreLocal,e.location,{oldValue});emit(Opcode::LoadLocal,e.location,{oldValue});}
                one();emit(op,e.location);emit(Opcode::StoreLocal,e.location,{newValue});
                emit(Opcode::LoadLocal,e.location,{receiver});emit(Opcode::LoadLocal,e.location,{newValue});emit(Opcode::SetField,e.location,{cls->id,found->second});
                if(u->isPostfix){emit(Opcode::Pop,e.location);emit(Opcode::LoadLocal,e.location,{oldValue});}return cls->ast->fields.at(found->second)->type;
            }
            if(const auto* array=dynamic_cast<const ArrayAccessExpression*>(u->operand.get()))
            {
                const auto reference=temp(e.location),index=temp(e.location),oldValue=temp(e.location),newValue=temp(e.location);
                emitExpression(*array->array);emit(Opcode::StoreLocal,e.location,{reference});emitExpression(*array->index);emit(Opcode::StoreLocal,e.location,{index});
                emit(Opcode::LoadLocal,e.location,{reference});emit(Opcode::LoadLocal,e.location,{index});emit(Opcode::ArrayGet,e.location);
                if(u->isPostfix){emit(Opcode::StoreLocal,e.location,{oldValue});emit(Opcode::LoadLocal,e.location,{oldValue});}
                one();emit(op,e.location);emit(Opcode::StoreLocal,e.location,{newValue});
                emit(Opcode::LoadLocal,e.location,{reference});emit(Opcode::LoadLocal,e.location,{index});emit(Opcode::LoadLocal,e.location,{newValue});emit(Opcode::ArraySet,e.location);
                if(u->isPostfix){emit(Opcode::Pop,e.location);emit(Opcode::LoadLocal,e.location,{oldValue});}return typeOf(*array);
            }
            throw BytecodeError("Increment target form is not supported.",e.location);
        }
        emitExpression(*u->operand);if(u->op=="-")emit(Opcode::Negate,e.location);else if(u->op=="!")emit(Opcode::Not,e.location);else if(u->op!="+")throw BytecodeError("Unsupported unary operator '"+u->op+"'.",e.location);return typeOf(*u->operand);
    }
    if(const auto* m=dynamic_cast<const MemberAccessExpression*>(&e))
    {
        if(const auto* id=dynamic_cast<const IdentifierExpression*>(m->object.get());id&&id->name=="Wm"&&(m->member=="isOpen"||m->member=="isAvailable"))
        {emit(Opcode::Call,e.location,{functionIds_.at("Wm."+m->member),0});return "bool";}
        if(m->member=="Length"){emitExpression(*m->object);emit(Opcode::ArrayLength,e.location);return "int";}
        const auto ownerType=typeOf(*m->object);
        if(ownerType=="Vector2"||ownerType=="Vector3"||ownerType=="Vector4"||ownerType=="Color")
        {
            static const std::unordered_map<std::string,std::int64_t> component={{"X",0},{"Y",1},{"Z",2},{"W",3},{"R",0},{"G",1},{"B",2},{"A",3}};
            const auto index=component.find(m->member);if(index==component.end())throw BytecodeError("Unknown vector component.",e.location);
            emitExpression(*m->object);emit(Opcode::VectorComponent,e.location,{index->second});return "double";
        }
        if(inputManagerEnabled_)
        {
            if(const auto* id=dynamic_cast<const IdentifierExpression*>(m->object.get());id&&id->name=="KeyCode")
            {
                const auto value=keyCodeValue(m->member);if(!value)throw BytecodeError("Unknown KeyCode member '"+m->member+"'.",e.location);
                emit(Opcode::PushInt,e.location,{constant(ConstantKind::Integer,static_cast<std::int64_t>(*value))});return "int";
            }
            if(const auto* call=dynamic_cast<const FunctionCallExpression*>(m->object.get()))
            {
                if(const auto* callee=dynamic_cast<const IdentifierExpression*>(call->callee.get());callee&&callee->name=="key")
                {
                    static const std::unordered_map<std::string,std::string> query={{"isPressed","InputManager.isPressed"},{"wasPressedThisFrame","InputManager.wasPressedThisFrame"},{"isReleased","InputManager.isReleased"}};
                    const auto helper=query.find(m->member);if(helper==query.end())throw BytecodeError("Unknown key state property '"+m->member+"'.",e.location);
                    emitExpression(*m->object);emit(Opcode::Call,e.location,{functionIds_.at(helper->second),1});return "bool";
                }
            }
            if((m->member=="X"||m->member=="Y")&&typeOf(*m->object)=="InputStickRead")
            {
                const auto* read=dynamic_cast<const MemberAccessExpression*>(m->object.get());
                if(!read||!read->object)throw BytecodeError("Invalid Input stick read expression.",e.location);
                emitExpression(*read->object);emit(Opcode::Call,e.location,{functionIds_.at(m->member=="X"?"Input.ReadX":"Input.ReadY"),1});return "float";
            }
            if(m->member=="Read"&&typeOf(*m->object)=="InputStick")return emitExpression(*m->object);
        }
        if(const auto* id=dynamic_cast<const IdentifierExpression*>(m->object.get())){
            const auto classIt=classIds_.find(id->name);if(classIt!=classIds_.end())throw BytecodeError("Static member value access is unsupported.",e.location);
        }
        emitExpression(*m->object);std::string cls=typeOf(*m->object);if(m->throughPointer){emit(Opcode::Dereference,e.location);if(!cls.empty()&&cls.back()=='*')cls.pop_back();}const auto* cw=resolveClass(cls);if(!cw)throw BytecodeError("Unknown field owner type '"+cls+"'.",e.location);
        auto fi=fields_.find(std::to_string(cw->id)+":"+m->member);if(fi==fields_.end())throw BytecodeError("Unknown field '"+m->member+"'.",e.location);
        emit(Opcode::GetField,e.location,{cw->id,fi->second});return cw->ast->fields.at(fi->second)->type;
    }
    if(const auto* a=dynamic_cast<const ArrayAccessExpression*>(&e)){emitExpression(*a->array);emitExpression(*a->index);emit(Opcode::ArrayGet,e.location);return typeOf(e);}
    if(const auto* n=dynamic_cast<const NewExpression*>(&e))
    {
        if(n->pointerAllocation)return emitPointerAllocation(*n);
        if(!n->arguments.empty())throw BytecodeError("Constructors are not represented in the current AST.",e.location);
        const auto* cls=resolveClass(n->typeName);if(!cls)throw BytecodeError("Unknown class '"+n->typeName+"'.",e.location);
        emit(Opcode::NewObject,e.location,{cls->id,code_.mmEnabled?1:0});emit(Opcode::Dup,e.location);
        emit(Opcode::Call,e.location,{classes_[cls->id].initializer,1});return n->typeName;
    }
    if(const auto* arr=dynamic_cast<const ArrayInitializerExpression*>(&e)){for(const auto& item:arr->elements)emitExpression(*item);emit(Opcode::NewArray,e.location,{static_cast<std::int64_t>(arr->elements.size())});return "any[]";}
    throw BytecodeError("Unsupported AST expression.",e.location);
}

void BytecodeGenerator::emitCall(const FunctionCallExpression& call)
{
    if(!call.genericArgument.empty())
    {
        const auto* mode=dynamic_cast<const MemberAccessExpression*>(call.callee.get());if(!mode||!mode->object)throw BytecodeError("Invalid window mode call.",call.location);
        emitExpression(*mode->object);const std::int64_t modeId=call.genericArgument=="Fullscreen"?0:call.genericArgument=="Borderless"?1:2;
        emit(Opcode::PushInt,call.location,{constant(ConstantKind::Integer,modeId)});
        const auto method=functionIds_.find("Wm.SetMode");if(method==functionIds_.end())throw BytecodeError("Wm is not enabled.",call.location);
        emit(Opcode::Call,call.location,{method->second,2});return;
    }
    if(wmEnabled_)
    {
        if(const auto* member=dynamic_cast<const MemberAccessExpression*>(call.callee.get());member&&member->member=="OnScroll")
        {
            const auto* base=dynamic_cast<const IdentifierExpression*>(member->object.get());
            if(base&&base->name=="UI")
            {
                if(call.arguments.size()!=1)throw BytecodeError("UI.OnScroll expects a callback.",call.location);
                const auto* handler=dynamic_cast<const IdentifierExpression*>(call.arguments[0].get());if(!handler)throw BytecodeError("UI.OnScroll callback must be a function name.",call.location);
                const auto callback=functionIds_.find(qualify(currentNamespace_,handler->name));const auto plain=functionIds_.find(handler->name);
                const auto target=callback!=functionIds_.end()?callback:plain;if(target==functionIds_.end())throw BytecodeError("Unknown UI.OnScroll callback.",call.location);
                emit(Opcode::PushInt,call.location,{constant(ConstantKind::Integer,static_cast<std::int64_t>(target->second))});
                emit(Opcode::Call,call.location,{functionIds_.at("UI.OnScroll"),1});return;
            }
        }
    }
    const FunctionWork* work=resolveFunction(*call.callee);std::uint32_t fid=UINT32_MAX;bool receiver=false;
    if(work){fid=work->id;receiver=work->classId!=NoFunction;}
    else if(const auto* id=dynamic_cast<const IdentifierExpression*>(call.callee.get())){auto it=functionIds_.find(id->name);if(it==functionIds_.end())throw BytecodeError("Invalid function reference '"+id->name+"'.",call.location);fid=it->second;}
    else if(const auto* member=dynamic_cast<const MemberAccessExpression*>(call.callee.get()))
    {
        if(const auto* base=dynamic_cast<const IdentifierExpression*>(member->object.get()))
        {
            std::string key=base->name+"."+member->member;
            for(const auto& [alias,target]:namespaceAliases_)
                if(key==alias||key.starts_with(alias+".")){key=target+key.substr(alias.size());break;}
            const auto it=functionIds_.find(key);if(it!=functionIds_.end())fid=it->second;
            else throw BytecodeError("Invalid function reference.",call.location);
        }
        else throw BytecodeError("Invalid function reference.",call.location);
    }
    else throw BytecodeError("Invalid function reference.",call.location);
    if(receiver){const auto* member=dynamic_cast<const MemberAccessExpression*>(call.callee.get());emitExpression(*member->object);if(member->throughPointer)emit(Opcode::Dereference,call.location);}
    const auto& target=function(fid);
    const std::string nativeName=internedString(code_,target.name);
    const bool stringifyArguments=target.isNative&&(nativeName=="print"||nativeName=="warn"||nativeName=="err");
    const auto toStringId=functionIds_.at("toString");
    for(std::size_t i=0;i<call.arguments.size();++i)
    {
        const auto from=emitExpression(*call.arguments[i]);
        if(stringifyArguments)emit(Opcode::Call,call.arguments[i]->location,{toStringId,1});
        else if(i<target.parameterTypes.size()){const auto to=internedString(code_,target.parameterTypes[i]);if(to!="any")convert(from,to,call.arguments[i]->location);}
    }
    emit(Opcode::Call,call.location,{fid,static_cast<std::int64_t>(call.arguments.size()+(receiver?1:0))});
}
const BytecodeGenerator::FunctionWork* BytecodeGenerator::resolveFunction(const Expression& callee) const
{
    std::string key;
    if(const auto* id=dynamic_cast<const IdentifierExpression*>(&callee))
    {
        if(const auto direct=functionIds_.find(id->name);direct!=functionIds_.end())
            for(const auto& work:functions_)if(work.id==direct->second)return &work;
        key=qualify(currentNamespace_,id->name);
    }
    else if(const auto* m=dynamic_cast<const MemberAccessExpression*>(&callee))
    {
        if(const auto* base=dynamic_cast<const IdentifierExpression*>(m->object.get()))
        {
            const auto localClass=resolveClass(typeOf(*m->object));
            if(localClass){for(const auto& f:functions_)if(f.classId==localClass->id&&internedString(code_,function(f.id).name)==m->member)return &f;}
            key=base->name+"."+m->member;
            for(const auto& [alias,target]:namespaceAliases_)
                if(key==alias||key.starts_with(alias+".")){key=target+key.substr(alias.size());break;}
        }
        else {const auto cls=resolveClass(typeOf(*m->object));if(cls){for(const auto& f:functions_)if(f.classId==cls->id&&internedString(code_,function(f.id).name)==m->member)return &f;}key=typeOf(*m->object)+"."+m->member;}
    }
    else return nullptr;
    for(const auto& f:functions_){if(function(f.id).qualifiedName<code_.stringTable.size()){const auto& full=code_.stringTable[function(f.id).qualifiedName];if(full==key||(full.size()>key.size()&&full.compare(full.size()-key.size(),key.size(),key)==0&&full[full.size()-key.size()-1]=='.'))return &f;}}
    return nullptr;
}
const BytecodeGenerator::ClassWork* BytecodeGenerator::resolveClass(const std::string& type) const
{
    std::string base=type;while(!base.empty()&&base.back()=='*')base.pop_back();
    for(const auto& [alias,target]:namespaceAliases_)
        if(base==alias||base.starts_with(alias+".")){base=target+base.substr(alias.size());break;}
    auto it=classIds_.find(qualify(currentNamespace_,base));if(it==classIds_.end())it=classIds_.find(base);
    return it==classIds_.end()?nullptr:&classes_.at(it->second);
}
std::uint32_t BytecodeGenerator::temp(const SourceLocation& loc)
{ if(nextLocal_>=UINT16_MAX)throw BytecodeError("Too many local slots.",loc);return nextLocal_++; }
} // namespace wobble
