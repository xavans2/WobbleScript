#include "DocumentationGenerator.hpp"

#include "../../Library/StandardLibrary.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace wobble::docs
{
namespace
{
std::string trim(std::string value)
{
    const auto first=value.find_first_not_of(" \t\r\n*");
    if(first==std::string::npos)return {};
    const auto last=value.find_last_not_of(" \t\r\n");
    return value.substr(first,last-first+1);
}

std::string slug(std::string value)
{
    std::string result;
    for(const unsigned char ch:value)
        if(std::isalnum(ch))result+=static_cast<char>(std::tolower(ch));
        else if((ch==' '||ch=='.'||ch=='_'||ch=='-')&&!result.empty()&&result.back()!='-')result+='-';
    while(!result.empty()&&result.back()=='-')result.pop_back();
    return result.empty()?"api":result;
}

std::string markdownEscapeCell(std::string value)
{
    std::size_t position=0;
    while((position=value.find('|',position))!=std::string::npos){value.replace(position,1,"\\|");position+=2;}
    return value;
}

std::string htmlEscape(const std::string& value)
{
    std::string result;result.reserve(value.size());
    for(const char ch:value)
        switch(ch){case '&':result+="&amp;";break;case '<':result+="&lt;";break;case '>':result+="&gt;";break;case '"':result+="&quot;";break;case '\'':result+="&#39;";break;default:result+=ch;}
    return result;
}

std::string anchor(const std::string& qualifiedName){return slug(qualifiedName);}

std::string declarationAnchor(const DocumentationDeclaration& item)
{
    return item.kind=="Function"||item.kind=="Method"?slug(item.qualifiedName+"-"+item.signature):anchor(item.qualifiedName);
}

bool excluded(const std::filesystem::path& file,const DocumentationOptions& options)
{
    if(file.empty())return false;
    const auto generic=file.generic_string();
    for(const auto& pattern:options.excludePatterns)
    {
        std::string expression="(^|.*/)";
        for(const char ch:pattern)
        {
            if(ch=='*')expression+=".*";
            else if(ch=='?')expression+='.';
            else {if(std::string(".\\+()[]{}^$|").find(ch)!=std::string::npos)expression+='\\';expression+=ch;}
        }
        if(std::regex_search(generic,std::regex(expression)))return true;
    }
    return false;
}

bool includedSource(const std::filesystem::path& file,const DocumentationOptions& options)
{
    if(file.empty()||options.sourceDirectories.empty())return true;
    for(const auto& directory:options.sourceDirectories)
    {
        std::error_code error;const auto relative=std::filesystem::relative(file,directory,error);
        if(!error&&relative==".")return true;
        if(!error&&!relative.empty()&&*relative.begin()!="..")return true;
    }
    return false;
}

void filterNamespaces(std::vector<DocumentationDeclaration>& declarations,const std::vector<std::string>& selected)
{
    for(auto& item:declarations)filterNamespaces(item.children,selected);
    std::erase_if(declarations,[&](const auto& item){
        return !std::any_of(selected.begin(),selected.end(),[&](const auto& name){
            return item.qualifiedName==name||item.qualifiedName.starts_with(name+".")||name.starts_with(item.qualifiedName+".");
        });
    });
}

struct ParsedComment
{
    std::string description,returns,remarks,warning,deprecation,author,version,exception;
    std::vector<std::pair<std::string,std::string>> parameters;
    std::vector<std::string> examples,references,invalidTags;
};

ParsedComment parseComment(const std::string& text)
{
    ParsedComment result;std::istringstream input(text);std::string line;std::string* active=nullptr;
    while(std::getline(input,line))
    {
        line=trim(line);
        if(line.empty()){if(active)*active+='\n';continue;}
        if(line.front()=='@')
        {
            active=nullptr;
            const auto separator=line.find_first_of(" \t");
            const std::string tag=line.substr(1,separator==std::string::npos?line.size()-1:separator-1);
            const std::string value=separator==std::string::npos?std::string{}:trim(line.substr(separator+1));
            if(tag=="param")
            {
                const auto split=value.find_first_of(" \t");
                if(split==std::string::npos)result.parameters.emplace_back(value,std::string{});
                else result.parameters.emplace_back(value.substr(0,split),trim(value.substr(split+1)));
            }
            else if(tag=="return"||tag=="returns"){result.returns=value;active=&result.returns;}
            else if(tag=="remarks"){result.remarks=value;active=&result.remarks;}
            else if(tag=="warning"){result.warning=value;active=&result.warning;}
            else if(tag=="throws"||tag=="exception"){result.exception=value;active=&result.exception;}
            else if(tag=="deprecated"){result.deprecation=value;active=&result.deprecation;}
            else if(tag=="author"){result.author=value;active=&result.author;}
            else if(tag=="version"){result.version=value;active=&result.version;}
            else if(tag=="example"){result.examples.emplace_back(value);active=&result.examples.back();}
            else if(tag=="see"){result.references.push_back(value);}
            else result.invalidTags.push_back(tag);
            continue;
        }
        if(active){if(!active->empty())*active+='\n';*active+=line;}
        else {if(!result.description.empty())result.description+='\n';result.description+=line;}
    }
    return result;
}

std::string accessName(AccessModifier access)
{
    switch(access){case AccessModifier::Public:return "public";case AccessModifier::Private:return "private";default:return "default";}
}

DocumentationDeclaration makeDeclaration(std::string kind,std::string name,std::string qname,
    std::string signature,std::string type,std::string access,const std::string& raw,
    SourceLocation location,bool builtin=false)
{
    DocumentationDeclaration item;item.kind=std::move(kind);item.name=std::move(name);
    item.qualifiedName=std::move(qname);item.signature=std::move(signature);item.returnType=std::move(type);
    item.access=std::move(access);item.location=std::move(location);item.builtin=builtin;
    if(!raw.empty())
    {
        const auto parsed=parseComment(raw);item.description=parsed.description;item.returns=parsed.returns;
        item.remarks=parsed.remarks;item.warning=parsed.warning;item.deprecation=parsed.deprecation;
        item.author=parsed.author;item.version=parsed.version;item.exception=parsed.exception;
        for(const auto& [name,description]:parsed.parameters)item.parameters.push_back({name,{},description});
        item.examples=parsed.examples;item.references=parsed.references;item.invalidTags=parsed.invalidTags;
        item.documented=true;
    }
    return item;
}

void collectDeclarations(const std::vector<std::unique_ptr<Declaration>>& declarations,
    const std::string& prefix,const DocumentationOptions& options,
    std::vector<DocumentationDeclaration>& output)
{
    for(const auto& entry:declarations)
    {
        if(!entry)continue;
        if(excluded(entry->location.filename,options)||!includedSource(entry->location.filename,options))continue;
        if(const auto* ns=dynamic_cast<const NamespaceDeclaration*>(entry.get()))
        {
            const std::string name=prefix.empty()?ns->name:prefix+"."+ns->name;
            if(auto item=makeDeclaration("Namespace",ns->name,name,"namespace "+name,"namespace","public",ns->documentation,ns->location);!(!options.includePrivate&&item.access=="private"))
            {collectDeclarations(ns->declarations,name,options,item.children);output.push_back(std::move(item));}
        }
        else if(const auto* cls=dynamic_cast<const ClassDeclaration*>(entry.get()))
        {
            const std::string qname=prefix.empty()?cls->name:prefix+"."+cls->name;
            auto item=makeDeclaration("Class",cls->name,qname,"class "+qname,"class",accessName(cls->access),cls->documentation,cls->location);
            if(!options.includePrivate&&item.access=="private")continue;
            for(const auto& field:cls->fields)
            {
                auto member=makeDeclaration(field->isConstant?"Constant":"Field",field->name,qname+"."+field->name,
                    std::string(field->isConstant?"const ":"")+field->type+" "+field->name,field->type,
                    accessName(field->access),field->documentation,field->location);
                if(options.includePrivate||member.access!="private")item.children.push_back(std::move(member));
            }
            for(const auto& method:cls->methods)
            {
                std::ostringstream signature;signature<<method->returnType<<' '<<qname<<'.'<<method->name<<'(';
                for(std::size_t i=0;i<method->parameters.size();++i){if(i)signature<<", ";signature<<method->parameters[i].type<<' '<<method->parameters[i].name;}
                signature<<')';
                auto member=makeDeclaration("Method",method->name,qname+"."+method->name,signature.str(),method->returnType,
                    accessName(method->access),method->documentation,method->location);
                for(const auto& p:method->parameters)
                    if(auto found=std::find_if(member.parameters.begin(),member.parameters.end(),[&](const auto& x){return x.name==p.name;});found!=member.parameters.end())found->type=p.type;
                    else member.parameters.push_back({p.name,p.type,{}});
                if(options.includePrivate||member.access!="private")item.children.push_back(std::move(member));
            }
            output.push_back(std::move(item));
        }
        else if(const auto* fn=dynamic_cast<const FunctionDeclaration*>(entry.get()))
        {
            std::ostringstream signature;signature<<fn->returnType<<' '<<(prefix.empty()?fn->name:prefix+"."+fn->name)<<'(';
            for(std::size_t i=0;i<fn->parameters.size();++i){if(i)signature<<", ";signature<<fn->parameters[i].type<<' '<<fn->parameters[i].name;}
            signature<<')';const std::string qname=prefix.empty()?fn->name:prefix+"."+fn->name;
            auto item=makeDeclaration("Function",fn->name,qname,signature.str(),fn->returnType,accessName(fn->access),fn->documentation,fn->location);
            for(const auto& parameter:fn->parameters)
                if(auto found=std::find_if(item.parameters.begin(),item.parameters.end(),[&](const auto& x){return x.name==parameter.name;});found!=item.parameters.end())found->type=parameter.type;
                else item.parameters.push_back({parameter.name,parameter.type,{}});
            if(options.includePrivate||item.access!="private")output.push_back(std::move(item));
        }
        else if(const auto* variable=dynamic_cast<const VariableDeclaration*>(entry.get()))
        {
            const std::string qname=prefix.empty()?variable->name:prefix+"."+variable->name;
            auto item=makeDeclaration(variable->isConstant?"Constant":"Variable",variable->name,qname,
                std::string(variable->isConstant?"const ":"")+variable->type+" "+qname,variable->type,
                accessName(variable->access),variable->documentation,variable->location);
            if(options.includePrivate||item.access!="private")output.push_back(std::move(item));
        }
        else if(const auto* import=dynamic_cast<const ImportDeclaration*>(entry.get()))
        {
            auto item=makeDeclaration("Import",import->path,import->path,"import "+import->path,"module","public",import->documentation,import->location);
            if(import->targetKind!=ImportTargetKind::Unresolved&&!import->resolvedModule.empty())item.description+="\nResolved module: `"+import->resolvedModule+"`.";
            output.push_back(std::move(item));
        }
        else if(const auto* usingDecl=dynamic_cast<const UsingDeclaration*>(entry.get()))
            output.push_back(makeDeclaration("Using",usingDecl->name,usingDecl->name,"using "+usingDecl->name,"namespace","public",usingDecl->documentation,usingDecl->location));
    }
}

void appendBuiltinDocs(std::vector<DocumentationDeclaration>& output)
{
    std::unordered_map<std::string,std::size_t> namespaces;
    for(const auto& function:StandardLibrary::functions())
    {
        const std::string ns=function.nameSpace.empty()?"Core":std::string(function.nameSpace);
        auto found=namespaces.find(ns);
        if(found==namespaces.end())
        {
            const auto existing=std::find_if(output.begin(),output.end(),[&](const auto& item){return item.kind=="Namespace"&&item.qualifiedName==ns;});
            if(existing!=output.end())found=namespaces.emplace(ns,static_cast<std::size_t>(std::distance(output.begin(),existing))).first;
            else
            {
                DocumentationDeclaration group;group.kind="Namespace";group.name=ns;group.qualifiedName=ns;
                group.signature="namespace "+ns;group.access="public";group.builtin=true;
                group.location={"<built-in>",1,1};output.push_back(std::move(group));
                found=namespaces.emplace(ns,output.size()-1).first;
            }
        }
        std::ostringstream signature;signature<<function.returnType<<' '<<ns<<'.'<<function.name<<'(';
        for(std::size_t i=0;i<function.parameterTypes.size();++i){if(i)signature<<", ";signature<<function.parameterTypes[i]<<" arg"<<(i+1);}
        if(function.variadic){if(!function.parameterTypes.empty())signature<<", ";signature<<"any... values";}
        signature<<')';
        auto item=makeDeclaration("Function",std::string(function.name),ns+"."+std::string(function.name),signature.str(),
            std::string(function.returnType),"public",{},SourceLocation{"<built-in>",1,1},true);
        for(std::size_t i=0;i<function.parameterTypes.size();++i)item.parameters.push_back({"arg"+std::to_string(i+1),std::string(function.parameterTypes[i]),{}});
        output[found->second].children.push_back(std::move(item));
    }
    for(const auto type:{"var","any","int","int8","int16","int32","int64","bin","float","double","bool","string","char","Vector2","Vector3","Vector4","Color","WmWindow","InputKeyState","InputStick","InputStickRead"})
    {
        auto item=makeDeclaration("Type",type,type,std::string("type ")+type,type,"public",{},SourceLocation{"<built-in>",1,1},true);
        output.push_back(std::move(item));
    }
}

void flatten(const std::vector<DocumentationDeclaration>& items,std::vector<const DocumentationDeclaration*>& output)
{for(const auto& item:items){output.push_back(&item);flatten(item.children,output);}}

struct DeclarationIndex
{
    std::unordered_map<std::string,const DocumentationDeclaration*> byName;
    explicit DeclarationIndex(const DocumentationModel& model)
    {
        std::vector<const DocumentationDeclaration*> all;flatten(model.declarations,all);
        for(const auto* item:all){byName.try_emplace(item->qualifiedName,item);byName.try_emplace(item->name,item);}
    }
    [[nodiscard]] const DocumentationDeclaration* find(const std::string& name) const
    {const auto found=byName.find(name);return found==byName.end()?nullptr:found->second;}
};

std::string markdownType(const std::string& type,const DeclarationIndex& index)
{
    if(const auto* target=index.find(type))return "["+type+"](#"+declarationAnchor(*target)+")";
    return "`"+type+"`";
}

void renderMarkdownItem(std::ostringstream& out,const DocumentationDeclaration& item,int depth,const DeclarationIndex& index)
{
    out<<"\n<a id=\""<<declarationAnchor(item)<<"\"></a>\n\n"<<std::string(static_cast<std::size_t>(std::min(depth,5)), '#')<<" "<<item.qualifiedName<<"\n\n";
    out<<(item.documented?"*Documentation comment present.*\n\n":"*Undocumented declaration.*\n\n");
    if(!item.deprecation.empty())out<<"> **Deprecated:** "<<item.deprecation<<"\n\n";
    if(!item.warning.empty())out<<"> **Warning:** "<<item.warning<<"\n\n";
    if(!item.exception.empty())out<<"**Throws:** "<<item.exception<<"\n\n";
    if(!item.description.empty())out<<item.description<<"\n\n";
    out<<"```wbs\n"<<item.signature<<"\n```\n\n";
    if(item.builtin)out<<"*Built-in API; signatures come from the standard-library catalog.*\n\n";
    if(!item.parameters.empty())
    {
        out<<"| Parameter | Type | Description |\n| --- | --- | --- |\n";
        for(const auto& parameter:item.parameters)
            out<<"| `"<<parameter.name<<"` | "<<markdownType(parameter.type,index)<<" | "<<markdownEscapeCell(parameter.description)<<" |\n";
        out<<'\n';
    }
    if(!item.returns.empty())out<<"**Returns:** "<<item.returns<<"\n\n";
    if(!item.returnType.empty()&&(item.kind=="Function"||item.kind=="Method"))out<<"**Return type:** "<<markdownType(item.returnType,index)<<"\n\n";
    if(!item.remarks.empty())out<<"**Remarks:**\n\n"<<item.remarks<<"\n\n";
    if(!item.author.empty())out<<"**Author:** "<<item.author<<"\n\n";
    if(!item.version.empty())out<<"**Since:** "<<item.version<<"\n\n";
    if(!item.references.empty()){out<<"**See also:** ";for(std::size_t i=0;i<item.references.size();++i){if(i)out<<", ";if(const auto* target=index.find(item.references[i]))out<<'['<<item.references[i]<<"](#"<<declarationAnchor(*target)<<")";else out<<item.references[i];}out<<"\n\n";}
    for(const auto& example:item.examples)out<<"**Example**\n\n```wbs\n"<<example<<"\n```\n\n";
    if(!item.location.filename.empty())out<<"Source: `"<<item.location.filename<<":"<<item.location.line<<"`.\n\n";
    for(const auto& child:item.children)renderMarkdownItem(out,child,depth+1,index);
}

std::string htmlMarkdown(const std::string& text)
{
    std::string result;std::istringstream input(text);std::string line;
    while(std::getline(input,line))
    {
        if(!result.empty())result+="<br>";
        result+=htmlEscape(line);
    }
    return result;
}

void renderHtmlItem(std::ostringstream& out,const DocumentationDeclaration& item,int depth,
                    const DeclarationIndex& index)
{
    std::string searchable=item.qualifiedName+" "+item.kind+" "+item.signature+" "+item.description;
    out<<"<article class=\"api-entry\" id=\""<<htmlEscape(declarationAnchor(item))<<"\" data-search=\""<<htmlEscape(searchable)<<"\"><h"<<std::min(depth+1,6)<<">"<<htmlEscape(item.qualifiedName)<<"</h"<<std::min(depth+1,6)<<">";
    out<<"<small>"<<(item.documented?"Documentation comment present":"Undocumented declaration")<<"</small>";
    if(!item.deprecation.empty())out<<"<p class=\"notice deprecated\"><strong>Deprecated:</strong> "<<htmlMarkdown(item.deprecation)<<"</p>";
    if(!item.warning.empty())out<<"<p class=\"notice warning\"><strong>Warning:</strong> "<<htmlMarkdown(item.warning)<<"</p>";
    if(!item.exception.empty())out<<"<p><strong>Throws:</strong> "<<htmlMarkdown(item.exception)<<"</p>";
    if(!item.description.empty())out<<"<p>"<<htmlMarkdown(item.description)<<"</p>";
    out<<"<pre><code class=\"language-wbs\">"<<htmlEscape(item.signature)<<"</code></pre>";
    if(item.builtin)out<<"<small>Built-in API from the standard-library catalog.</small>";
    if(!item.parameters.empty())
    {
        out<<"<table><thead><tr><th>Parameter</th><th>Type</th><th>Description</th></tr></thead><tbody>";
        for(const auto& parameter:item.parameters)
        {
            out<<"<tr><td><code>"<<htmlEscape(parameter.name)<<"</code></td><td>";
            if(const auto* target=index.find(parameter.type))out<<"<a href=\"#"<<htmlEscape(declarationAnchor(*target))<<"\"><code>"<<htmlEscape(parameter.type)<<"</code></a>";
            else out<<"<code>"<<htmlEscape(parameter.type)<<"</code>";
            out<<"</td><td>"<<htmlEscape(parameter.description)<<"</td></tr>";
        }
        out<<"</tbody></table>";
    }
    if(!item.returns.empty())out<<"<p><strong>Returns:</strong> "<<htmlMarkdown(item.returns)<<"</p>";
    if(!item.returnType.empty()&&(item.kind=="Function"||item.kind=="Method"))
    {
        out<<"<p><strong>Return type:</strong> ";
        if(const auto* target=index.find(item.returnType))out<<"<a href=\"#"<<htmlEscape(declarationAnchor(*target))<<"\"><code>"<<htmlEscape(item.returnType)<<"</code></a>";
        else out<<"<code>"<<htmlEscape(item.returnType)<<"</code>";
        out<<"</p>";
    }
    if(!item.remarks.empty())out<<"<p><strong>Remarks:</strong> "<<htmlMarkdown(item.remarks)<<"</p>";
    if(!item.author.empty())out<<"<p><strong>Author:</strong> "<<htmlEscape(item.author)<<"</p>";
    if(!item.version.empty())out<<"<p><strong>Since:</strong> "<<htmlEscape(item.version)<<"</p>";
    if(!item.references.empty())
    {
        out<<"<p><strong>See also:</strong> ";
        for(std::size_t i=0;i<item.references.size();++i)
        {
            if(i)out<<", ";
            if(const auto* target=index.find(item.references[i]))out<<"<a href=\"#"<<htmlEscape(declarationAnchor(*target))<<"\">"<<htmlEscape(item.references[i])<<"</a>";
            else out<<htmlEscape(item.references[i]);
        }
        out<<"</p>";
    }
    for(const auto& example:item.examples)out<<"<h"<<std::min(depth+2,6)<<">Example</h"<<std::min(depth+2,6)<<"><pre><code class=\"language-wbs\">"<<htmlEscape(example)<<"</code></pre>";
    for(const auto& child:item.children)renderHtmlItem(out,child,depth+1,index);
    out<<"</article>";
}
} // namespace

DocumentationModel DocumentationGenerator::analyze(const Program& program,const DocumentationOptions& options) const
{
    DocumentationModel model;model.projectName=options.projectName;model.description=options.description;model.version=options.version;
    collectDeclarations(program.declarations,{},options,model.declarations);
    if(!options.includedNamespaces.empty())filterNamespaces(model.declarations,options.includedNamespaces);
    for(const auto& module:program.modules)if(module&&!excluded(module->location.filename,options)&&includedSource(module->location.filename,options))
    {
        auto item=makeDeclaration("Module",module->name,module->name,"module "+module->name,"module","public",{},module->location);
        if(!module->dependencies.empty())item.description="Dependencies: ";
        for(std::size_t i=0;i<module->dependencies.size();++i){if(i)item.description+=", ";item.description+=module->dependencies[i];}
        model.declarations.push_back(std::move(item));
    }
    if(options.includeBuiltins)appendBuiltinDocs(model.declarations);
    model.diagnostics=validate(model,options.warnUndocumented);
    return model;
}

std::vector<DocumentationDiagnostic> DocumentationGenerator::validate(const DocumentationModel& model,const bool warnUndocumented) const
{
    std::vector<const DocumentationDeclaration*> all;flatten(model.declarations,all);
    std::unordered_set<std::string> names;
    for(const auto* item:all){names.insert(item->qualifiedName);names.insert(item->name);}
    for(const auto& function:StandardLibrary::functions())
    {
        names.insert(std::string(function.name));
        if(!function.nameSpace.empty())names.insert(std::string(function.nameSpace)+"."+std::string(function.name));
    }
    for(const auto type:{"var","any","int","int8","int16","int32","int64","bin","float","double","bool","string","char","Vector2","Vector3","Vector4","Color","WmWindow","InputKeyState","InputStick","InputStickRead"})names.insert(type);
    std::vector<DocumentationDiagnostic> diagnostics;
    for(const auto* item:all)
    {
        if(item->documented&&item->description.empty()&&item->kind!="Import"&&item->kind!="Using"&&item->kind!="Module")
            diagnostics.push_back({"DOC1005","Documentation comment for '"+item->qualifiedName+"' has no summary description.",item->location});
        for(const auto& tag:item->invalidTags)
            diagnostics.push_back({"DOC1006","Unsupported documentation tag '@"+tag+"' on '"+item->qualifiedName+"'.",item->location});
        if(warnUndocumented&&!item->builtin&&!item->documented&&(item->kind=="Function"||item->kind=="Method"||item->kind=="Class"||item->kind=="Namespace"||item->kind=="Variable"||item->kind=="Constant"))
            diagnostics.push_back({"DOC1001","Public "+item->kind+" '"+item->qualifiedName+"' has no documentation comment.",item->location});
        if(item->kind=="Function"||item->kind=="Method")
        {
            for(const auto& parameter:item->parameters)
            {
                if(parameter.type.empty())diagnostics.push_back({"DOC1004","@param refers to unknown parameter '"+parameter.name+"' in '"+item->qualifiedName+"'.",item->location});
                else if(parameter.description.empty()&&item->documented)
                    diagnostics.push_back({"DOC1002","Parameter '"+parameter.name+"' in '"+item->qualifiedName+"' has no @param description.",item->location});
            }
            if(item->returnType!="void"&&item->documented&&item->returns.empty())
                diagnostics.push_back({"DOC1003","Function '"+item->qualifiedName+"' has no @returns description.",item->location});
        }
        for(const auto& reference:item->references)
            if(!names.contains(reference))diagnostics.push_back({"DOC2001","Documentation reference '"+reference+"' was not found.",item->location});
    }
    return diagnostics;
}

std::string renderMarkdown(const DocumentationModel& model)
{
    std::ostringstream out;out<<"# "<<model.projectName<<" API reference\n\n";
    const DeclarationIndex index(model);
    if(!model.version.empty())out<<"**Version:** "<<model.version<<"\n\n";
    if(!model.description.empty())out<<model.description<<"\n\n";
    out<<"## Contents\n\n";
    std::vector<const DocumentationDeclaration*> all;flatten(model.declarations,all);
    for(const auto* item:all)out<<std::string(item->kind=="Namespace"||item->kind=="Class"?"- ":"  - ")<<"["<<item->qualifiedName<<"](#"<<declarationAnchor(*item)<<") — "<<item->kind<<"\n";
    for(const auto& item:model.declarations)renderMarkdownItem(out,item,2,index);
    return out.str();
}

std::string renderHtml(const DocumentationModel& model,const DocumentationOptions& options)
{
    std::ostringstream body;
    const DeclarationIndex index(model);
    for(const auto& item:model.declarations)renderHtmlItem(body,item,1,index);
    std::string html="<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>"+htmlEscape(model.projectName)+" API</title><style>";
    html+=R"CSS(:root{color-scheme:light dark;--bg:#fff;--fg:#202124;--panel:#f4f5f7;--accent:#2457a7}@media(prefers-color-scheme:dark){:root{--bg:#17191c;--fg:#e7e9ec;--panel:#24272b;--accent:#86b7ff}}*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.55 system-ui,sans-serif}header{position:sticky;top:0;background:var(--panel);padding:1rem 2rem;border-bottom:1px solid #8885;z-index:1}header input{width:min(40rem,100%);padding:.65rem;border-radius:.4rem;border:1px solid #888;background:var(--bg);color:var(--fg)}.layout{display:grid;grid-template-columns:minmax(14rem,22rem) minmax(0,1fr);max-width:1500px;margin:auto}nav{position:sticky;top:5rem;height:calc(100vh - 5rem);overflow:auto;padding:1rem}nav a{display:block;color:var(--accent);padding:.2rem;text-decoration:none}main{padding:1rem 2rem;min-width:0}.api-entry{border-bottom:1px solid #8885;padding:1rem 0;scroll-margin-top:6rem}.api-entry pre{overflow:auto;background:var(--panel);padding:1rem;border-radius:.4rem}.api-entry code{font-family:ui-monospace,monospace}.language-wbs .kw{color:#8757bd}.language-wbs .str{color:#287a3c}.language-wbs .comment{color:#68727d}.notice{padding:.7rem;border-left:4px solid #d88;background:var(--panel)}.notice.deprecated{border-color:#d99}.notice.warning{border-color:#e99}.api-entry table{border-collapse:collapse;width:100%}th,td{text-align:left;padding:.5rem;border-bottom:1px solid #8885}@media(max-width:760px){.layout{display:block}nav{position:static;height:auto;max-height:18rem;border-bottom:1px solid #8885}main{padding:1rem}})CSS";
    if(options.theme=="light")html+="body{color-scheme:light;--bg:#fff;--fg:#202124;--panel:#f4f5f7;--accent:#2457a7}";
    else if(options.theme=="dark")html+="body{color-scheme:dark;--bg:#17191c;--fg:#e7e9ec;--panel:#24272b;--accent:#86b7ff}";
    html+="</style></head><body><header><strong>"+htmlEscape(model.projectName)+"</strong> "+htmlEscape(model.version);
    if(!options.author.empty())html+=" <small>by "+htmlEscape(options.author)+"</small>";
    if(!options.homepage.empty())html+=" <a href=\""+htmlEscape(options.homepage)+"\">Project site</a>";
    html+="<br><input id=\"search\" type=\"search\" placeholder=\"Search functions, types, namespaces, and descriptions\" aria-label=\"Search API\"></header><div class=\"layout\"><nav id=\"navigation\">";
    std::vector<const DocumentationDeclaration*> all;flatten(model.declarations,all);
    if(!options.navigation.empty())
    {
        for(const auto& name:options.navigation)
            if(const auto* item=index.find(name))html+="<a href=\"#"+htmlEscape(declarationAnchor(*item))+"\">"+htmlEscape(item->qualifiedName)+" <small>"+htmlEscape(item->kind)+"</small></a>";
    }
    else for(const auto* item:all)html+="<a href=\"#"+htmlEscape(declarationAnchor(*item))+"\">"+htmlEscape(item->qualifiedName)+" <small>"+htmlEscape(item->kind)+"</small></a>";
    html+="</nav><main><h1>"+htmlEscape(model.projectName)+" API reference</h1>";
    if(!model.description.empty())html+="<p>"+htmlMarkdown(model.description)+"</p>";
    html+=body.str();
    html+=R"JS(</main></div><script>(()=>{const esc=s=>s.replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c])),rx=/(\/\/[^\n]*|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\b(?:namespace|class|public|private|const|func|if|else|while|for|return|using|import|new|delete|true|false)\b|\b(?:int8|int16|int32|int64|int|float|double|bool|string|char|void|var|bin)\b)/g;for(const code of document.querySelectorAll('code.language-wbs')){const text=code.textContent;let html='',last=0;for(const match of text.matchAll(rx)){html+=esc(text.slice(last,match.index));const token=match[0],cls=token.startsWith('//')?'comment':token.startsWith('"')||token.startsWith("'")?'str':'kw';html+='<span class="'+cls+'">'+esc(token)+'</span>';last=match.index+token.length}html+=esc(text.slice(last));code.innerHTML=html}const q=document.getElementById('search'),items=[...document.querySelectorAll('.api-entry')],links=[...document.querySelectorAll('#navigation a')];q.addEventListener('input',()=>{const term=q.value.trim().toLowerCase();for(const item of [...items].reverse()){const own=!term||item.dataset.search.toLowerCase().includes(term);const child=!!item.querySelector('.api-entry:not([hidden])');item.hidden=!(own||child);const link=links.find(a=>a.hash==='#'+item.id);if(link)link.hidden=!own}})})();</script></body></html>)JS";
    const auto templateFile=options.templatePath;
    if(!templateFile.empty())
    {
        std::ifstream input(templateFile,std::ios::binary);if(!input)throw std::runtime_error("Documentation template could not be read: "+templateFile.string());
        std::string source{std::istreambuf_iterator<char>(input),{}};
        if(source.find("{{content}}") == std::string::npos)
            throw std::runtime_error("HTML documentation template must contain the {{content}} placeholder.");
        auto replace=[&](const std::string& marker,const std::string& value){std::size_t pos=0;while((pos=source.find(marker,pos))!=std::string::npos){source.replace(pos,marker.size(),value);pos+=value.size();}};
        replace("{{title}}",htmlEscape(model.projectName)+" API");replace("{{description}}",htmlEscape(model.description));replace("{{content}}",body.str());html=std::move(source);
    }
    return html;
}

std::vector<std::filesystem::path> DocumentationGenerator::generate(const DocumentationModel& model,const DocumentationOptions& options) const
{
    std::vector<std::filesystem::path> outputs;std::error_code ec;std::filesystem::create_directories(options.outputDirectory,ec);
    if(ec)throw std::runtime_error("Could not create documentation output directory: "+ec.message());
    auto has=[&](const std::string& format){return std::find(options.formats.begin(),options.formats.end(),"all")!=options.formats.end()||std::find(options.formats.begin(),options.formats.end(),format)!=options.formats.end();};
    if(has("markdown"))
    {
        const auto file=options.outputDirectory/"api-reference.md";std::ofstream output(file,std::ios::binary);output<<renderMarkdown(model);
        if(!output)throw std::runtime_error("Could not write Markdown documentation: "+file.string());outputs.push_back(file);
        std::ofstream index(options.outputDirectory/"index.md",std::ios::binary);
        index<<"# "<<model.projectName<<"\n\n"<<model.description<<"\n\n[API reference](api-reference.md)\n";
        if(!options.navigation.empty())for(const auto& name:options.navigation)index<<"\n- ["<<name<<"](api-reference.md#"<<slug(name)<<")\n";
        else for(const auto& item:model.declarations)if(item.kind=="Namespace")index<<"\n- ["<<item.qualifiedName<<"](namespaces/"<<slug(item.qualifiedName)<<".md)\n";
        if(!index)throw std::runtime_error("Could not write documentation index.");outputs.push_back(options.outputDirectory/"index.md");
        std::filesystem::create_directories(options.outputDirectory/"namespaces",ec);
        for(const auto& item:model.declarations)if(item.kind=="Namespace")
        {
            DocumentationModel page=model;page.declarations={item};const auto pagePath=options.outputDirectory/"namespaces"/(slug(item.qualifiedName)+".md");
            std::ofstream pageFile(pagePath,std::ios::binary);pageFile<<renderMarkdown(page);if(!pageFile)throw std::runtime_error("Could not write namespace page: "+pagePath.string());outputs.push_back(pagePath);
        }
    }
    if(has("html"))
    {
        const auto file=options.outputDirectory/"index.html";std::ofstream output(file,std::ios::binary);output<<renderHtml(model,options);
        if(!output)throw std::runtime_error("Could not write HTML documentation: "+file.string());outputs.push_back(file);
    }
    return outputs;
}
} // namespace wobble::docs
