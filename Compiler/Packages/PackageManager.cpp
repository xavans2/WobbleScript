#include "PackageManager.hpp"

#include "SemVer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace wobble::packages
{
namespace fs = std::filesystem;
namespace
{
std::string readFile(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("could not read '" + path.string() + "'");
    return {std::istreambuf_iterator<char>(input), {}};
}

std::string jsonEscape(const std::string& value)
{
    std::string result;
    for (const unsigned char ch : value)
    {
        if (ch == '"' || ch == '\\') { result += '\\'; result += static_cast<char>(ch); }
        else if (ch == '\n') result += "\\n";
        else if (ch == '\r') result += "\\r";
        else if (ch == '\t') result += "\\t";
        else if (ch >= 0x20) result += static_cast<char>(ch);
    }
    return result;
}

std::optional<std::string> jsonString(const std::string& json, const std::string& key)
{
    const std::regex pattern("\\\"" + key + "\\\"\\s*:\\s*\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"");
    std::smatch match;
    if (!std::regex_search(json, match, pattern)) return std::nullopt;
    std::string value = match[1].str(), result;
    for (std::size_t i = 0; i < value.size(); ++i)
    {
        if (value[i] == '\\' && i + 1 < value.size())
        {
            const char next = value[++i];
            if (next == 'n') result += '\n'; else if (next == 'r') result += '\r';
            else if (next == 't') result += '\t'; else result += next;
        }
        else result += value[i];
    }
    return result;
}

std::string jsonObject(const std::string& json, const std::string& key)
{
    const std::regex pattern("\\\"" + key + "\\\"\\s*:\\s*\\{");
    std::smatch match;
    if (!std::regex_search(json, match, pattern)) return {};
    const auto start = static_cast<std::size_t>(match.position() + match.length() - 1);
    int depth = 0; bool quoted = false, escaped = false;
    for (std::size_t i = start; i < json.size(); ++i)
    {
        const char ch = json[i];
        if (quoted)
        {
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == '"') quoted = false;
        }
        else if (ch == '"') quoted = true;
        else if (ch == '{') ++depth;
        else if (ch == '}' && --depth == 0) return json.substr(start, i - start + 1);
    }
    return {};
}

std::map<std::string, std::string> stringMap(const std::string& object)
{
    std::map<std::string, std::string> result;
    const std::regex pair("\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"\\s*:\\s*\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"");
    for (std::sregex_iterator it(object.begin(), object.end(), pair), end; it != end; ++it)
        result.emplace((*it)[1].str(), (*it)[2].str());
    return result;
}

std::vector<std::string> stringArray(const std::string& json, const std::string& key)
{
    const std::regex pattern("\\\"" + key + "\\\"\\s*:\\s*\\[([^\\]]*)\\]");
    std::smatch match; if (!std::regex_search(json, match, pattern)) return {};
    const std::regex string("\\\"((?:\\\\.|[^\\\"\\\\])*)\\\"");
    std::vector<std::string> result;
    for (std::sregex_iterator it(match[1].first, match[1].second, string), end; it != end; ++it) result.push_back((*it)[1].str());
    return result;
}

struct Manifest
{
    std::string name, version, description, author, license, documentation, repository, entry, wobbleVersion;
    std::map<std::string, std::string> dependencies, optionalDependencies;
    std::vector<std::string> platforms, files, keywords;
};

Manifest readManifest(const fs::path& file)
{
    const std::string json = readFile(file);
    Manifest manifest;
    manifest.name = jsonString(json, "name").value_or("");
    manifest.version = jsonString(json, "version").value_or("");
    manifest.description = jsonString(json, "description").value_or("");
    manifest.author = jsonString(json, "author").value_or("");
    manifest.license = jsonString(json, "license").value_or("");
    manifest.documentation = jsonString(json, "documentation").value_or("");
    manifest.repository = jsonString(json, "repository").value_or("");
    manifest.entry = jsonString(json, "entry").value_or("src/" + manifest.name + ".wbs");
    manifest.wobbleVersion = jsonString(json, "wobbleVersion").value_or("");
    manifest.dependencies = stringMap(jsonObject(json, "dependencies"));
    manifest.optionalDependencies = stringMap(jsonObject(json, "optionalDependencies"));
    manifest.platforms = stringArray(json, "platforms");
    manifest.files = stringArray(json, "files");
    manifest.keywords = stringArray(json, "keywords");
    if (!std::regex_match(manifest.name, std::regex("[A-Za-z0-9][A-Za-z0-9._-]{0,99}")))
        throw std::runtime_error("manifest package name is missing or invalid");
    if (!SemanticVersion::parse(manifest.version)) throw std::runtime_error("manifest version must be semantic version X.Y.Z");
    if (manifest.entry.empty() || fs::path(manifest.entry).is_absolute() || manifest.entry.find("..") != std::string::npos)
        throw std::runtime_error("manifest entry must be a relative path inside the package");
    for (const auto& [name, constraint] : manifest.dependencies)
    {
        if (!std::regex_match(name, std::regex("[A-Za-z0-9][A-Za-z0-9._-]{0,99}")) || !VersionConstraint::parse(constraint))
            throw std::runtime_error("invalid dependency or version constraint in manifest: " + name + " " + constraint);
    }
    for(const auto& [name,constraint]:manifest.optionalDependencies)
        if(!std::regex_match(name,std::regex("[A-Za-z0-9][A-Za-z0-9._-]{0,99}"))||!VersionConstraint::parse(constraint))
            throw std::runtime_error("invalid optional dependency or constraint in manifest: "+name+" "+constraint);
    if(!manifest.wobbleVersion.empty()&&!VersionConstraint::parse(manifest.wobbleVersion))
        throw std::runtime_error("invalid wobbleVersion compatibility constraint");
    return manifest;
}

bool safeName(const std::string& name)
{ return std::regex_match(name, std::regex("[A-Za-z0-9][A-Za-z0-9._-]{0,99}")); }

fs::path projectRoot()
{
    fs::path current = fs::current_path();
    for (int depth = 0; depth < 32; ++depth)
    {
        std::error_code ec;
        if (fs::is_regular_file(current / "project.wbsproj", ec)) return current;
        const auto parent = current.parent_path();
        if (parent == current || parent.empty()) break;
        current = parent;
    }
    throw std::runtime_error("no project.wbsproj found in this directory or its parents");
}

fs::path registryRoot()
{
    const char* overridePath = std::getenv("WOBBLESCRIPT_REGISTRY");
    if (!overridePath || !*overridePath) overridePath = std::getenv("WOBBLE_REGISTRY_PATH");
    if (overridePath && *overridePath)
    {
        std::string value(overridePath);
        if(value.find("://")!=std::string::npos&& !value.starts_with("https://"))throw std::runtime_error("registry URLs must use HTTPS; for local development set WOBBLESCRIPT_REGISTRY to a filesystem path");
        if (value.starts_with("https://")) throw std::runtime_error("remote registry transport is not available yet; use WOBBLESCRIPT_REGISTRY=/path/to/local/registry");
        if (value.starts_with("file://")) value.erase(0, 7);
        return fs::absolute(value);
    }
    throw std::runtime_error("default registry https://packages.wobblabs.dev does not have a hosted service client yet; set WOBBLESCRIPT_REGISTRY to a local registry directory");
}

fs::path cacheRoot()
{
    if (const char* overridePath = std::getenv("WOBBLESCRIPT_CACHE")) return fs::absolute(overridePath);
    if (const char* home = std::getenv("HOME")) return fs::path(home) / ".cache" / "wobblescript" / "packages";
    if (const char* profile = std::getenv("LOCALAPPDATA")) return fs::path(profile) / "WobbleScript" / "cache" / "packages";
    return fs::temp_directory_path() / "wobblescript-cache";
}

bool excluded(const fs::path& relative)
{
    for (const auto& part : relative)
    {
        const auto name = part.string();
        if (name == ".git" || name == "node_modules" || name == "Build" || name == "build" || name == ".vs" ||
            name == ".vscode" || name == ".env" || name.starts_with(".env.") || name == ".ssh" || name == ".aws" ||
            name == ".config" || name == "credentials" || name == "secrets") return true;
    }
    const auto filename = relative.filename().string();
    return filename.ends_with(".wbc") || filename.ends_with(".lock") || filename.ends_with(".pem") ||
           filename.ends_with(".key") || filename==".npmrc" || filename==".netrc" || filename==".pypirc" ||
           filename=="id_rsa" || filename=="id_ed25519";
}

bool includedByManifest(const fs::path& relative,const Manifest& manifest)
{
    if(manifest.files.empty())return true;
    const auto path=relative.generic_string();
    for(const auto& pattern:manifest.files)
    {
        if(pattern==path||pattern=="*")return true;
        if(pattern.ends_with("/**")&&(path==pattern.substr(0,pattern.size()-3)||path.starts_with(pattern.substr(0,pattern.size()-2))))return true;
        if(pattern.find('*')==std::string::npos&&path==pattern)return true;
    }
    return relative.filename()==manifest.name+".wbspkg"||relative.filename()=="package.wbspkg"||relative.filename()=="manifest.wbspkg";
}

std::array<std::uint32_t, 64> constants = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};

std::uint32_t rotateRight(const std::uint32_t x, const unsigned n) { return (x >> n) | (x << (32 - n)); }

std::string sha256(std::string_view input)
{
    std::vector<std::uint8_t> data(input.begin(), input.end());
    const std::uint64_t bitLength = static_cast<std::uint64_t>(data.size()) * 8;
    data.push_back(0x80); while ((data.size() % 64) != 56) data.push_back(0);
    for (int shift = 56; shift >= 0; shift -= 8) data.push_back(static_cast<std::uint8_t>(bitLength >> shift));
    std::array<std::uint32_t, 8> hash = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    for (std::size_t block = 0; block < data.size(); block += 64)
    {
        std::array<std::uint32_t,64> words{};
        for (unsigned i=0;i<16;++i) words[i]=(std::uint32_t(data[block+i*4])<<24)|(std::uint32_t(data[block+i*4+1])<<16)|(std::uint32_t(data[block+i*4+2])<<8)|data[block+i*4+3];
        for (unsigned i=16;i<64;++i) { const auto s0=rotateRight(words[i-15],7)^rotateRight(words[i-15],18)^(words[i-15]>>3); const auto s1=rotateRight(words[i-2],17)^rotateRight(words[i-2],19)^(words[i-2]>>10); words[i]=words[i-16]+s0+words[i-7]+s1; }
        auto [a,b,c,d,e,f,g,h]=hash;
        for (unsigned i=0;i<64;++i) { const auto s1=rotateRight(e,6)^rotateRight(e,11)^rotateRight(e,25); const auto choice=(e&f)^(~e&g); const auto temp1=h+s1+choice+constants[i]+words[i]; const auto s0=rotateRight(a,2)^rotateRight(a,13)^rotateRight(a,22); const auto majority=(a&b)^(a&c)^(b&c); const auto temp2=s0+majority; h=g;g=f;f=e;e=d+temp1;d=c;c=b;b=a;a=temp1+temp2; }
        hash[0]+=a;hash[1]+=b;hash[2]+=c;hash[3]+=d;hash[4]+=e;hash[5]+=f;hash[6]+=g;hash[7]+=h;
    }
    std::ostringstream out; out<<std::hex<<std::setfill('0'); for(auto value:hash) out<<std::setw(8)<<value; return out.str();
}

std::string directoryChecksum(const fs::path& root,const Manifest* manifest=nullptr)
{
    std::string canonical;
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec))
    {
        if (ec) throw std::runtime_error("could not scan package files: " + ec.message());
        const auto status = it->symlink_status(ec);
        if (ec || fs::is_symlink(status)) throw std::runtime_error("package contains a symbolic link; refusing to package it");
        if (!fs::is_regular_file(status)) continue;
        const auto relative = it->path().lexically_relative(root);
        if (!excluded(relative)&&(!manifest||includedByManifest(relative,*manifest))) files.push_back(relative);
    }
    std::sort(files.begin(),files.end());
    for(const auto& relative:files){canonical+=relative.generic_string();canonical.push_back('\0');canonical+=sha256(readFile(root/relative));canonical.push_back('\n');}
    return sha256(canonical);
}

bool platformSupported(const Manifest& manifest)
{
    bool matches=manifest.platforms.empty()||std::find(manifest.platforms.begin(),manifest.platforms.end(),"any")!=manifest.platforms.end();
#if defined(_WIN32)
    constexpr const char* os="windows";
#elif defined(__APPLE__)
    constexpr const char* os="macos";
#elif defined(__linux__)
    constexpr const char* os="linux";
#else
    constexpr const char* os="unknown";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
    constexpr const char* arch="arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    constexpr const char* arch="x64";
#else
    constexpr const char* arch="unknown";
#endif
    const std::string exact=std::string(os)+"-"+arch;
    matches=matches||std::find(manifest.platforms.begin(),manifest.platforms.end(),os)!=manifest.platforms.end()||
           std::find(manifest.platforms.begin(),manifest.platforms.end(),exact)!=manifest.platforms.end();
    if(!matches)return false;
#ifdef WOBBLESCRIPT_VERSION
    if(!manifest.wobbleVersion.empty())
    {
        const auto constraint=VersionConstraint::parse(manifest.wobbleVersion);
        const auto current=SemanticVersion::parse(WOBBLESCRIPT_VERSION);
        if(!constraint||!current||!constraint->accepts(*current))return false;
    }
#endif
    return true;
}

std::map<std::string, std::string> projectDependencies(const fs::path& projectFile)
{
    const auto json = readFile(projectFile);
    return stringMap(jsonObject(json, "dependencies"));
}

std::vector<std::string> projectModuleDependencies(const std::string& json)
{
    auto modules=stringArray(json,"moduleDependencies");
    if(modules.empty()&&jsonObject(json,"dependencies").empty())modules=stringArray(json,"dependencies");
    return modules;
}

void commitTemporaryFile(const fs::path& temporary,const fs::path& destination)
{
    std::error_code ec;fs::rename(temporary,destination,ec);
    if(!ec)return;
    const auto backup=destination.string()+".wobble-backup";
    if(fs::exists(destination))
    {
        fs::remove(backup,ec);ec.clear();fs::rename(destination,backup,ec);
        if(ec)throw std::runtime_error("could not preserve existing file before replacement: "+ec.message());
    }
    fs::rename(temporary,destination,ec);
    if(ec)
    {
        const auto failure=ec.message();
        if(fs::exists(backup)){std::error_code restore;fs::rename(backup,destination,restore);}
        fs::remove(temporary);
        throw std::runtime_error("could not replace file: "+failure);
    }
    fs::remove(backup,ec);
}

void writeProjectDependencies(const fs::path& projectFile, const std::map<std::string, std::string>& dependencies)
{
    std::string json = readFile(projectFile);
    const auto moduleDependencies=projectModuleDependencies(json);
    std::ostringstream object; object << "{\n";
    for (auto it=dependencies.begin();it!=dependencies.end();++it)
        object << "    \"" << jsonEscape(it->first) << "\": \"" << jsonEscape(it->second) << "\"" << (std::next(it)==dependencies.end()?"\n":",\n");
    object << "  }";
    std::smatch match;
    const std::regex pattern("(\\\"dependencies\\\"\\s*:\\s*)(?:\\[[^\\]]*\\]|\\{[^}]*\\})");
    if (std::regex_search(json, match, pattern)) json.replace(static_cast<std::size_t>(match.position()+match.length(1)), static_cast<std::size_t>(match.length()-match.length(1)), object.str());
    else
    {
        const auto close = json.rfind('}');
        if (close == std::string::npos) throw std::runtime_error("project file is malformed JSON");
        auto previous=close;
        while(previous>0&&std::isspace(static_cast<unsigned char>(json[previous-1])))--previous;
        const bool needsComma=previous>0&&json[previous-1]!='{';
        json.insert(close, std::string(needsComma?",\n":"\n")+"  \"dependencies\": " + object.str() + "\n");
    }
    if(!moduleDependencies.empty()&&json.find("\"moduleDependencies\"")==std::string::npos)
    {
        const auto close=json.rfind('}');if(close==std::string::npos)throw std::runtime_error("project file is malformed JSON");
        std::ostringstream modules;modules<<"  ,\n  \"moduleDependencies\": [";
        for(std::size_t i=0;i<moduleDependencies.size();++i){if(i)modules<<", ";modules<<"\""<<jsonEscape(moduleDependencies[i])<<"\"";}
        modules<<"]\n";json.insert(close,modules.str());
    }
    const auto temporary = projectFile.string() + ".tmp";
    { std::ofstream output(temporary, std::ios::binary|std::ios::trunc); output << json; if (!output) throw std::runtime_error("could not write project file"); }
    commitTemporaryFile(temporary,projectFile);
}

fs::path manifestPath(const fs::path& directory, const std::string& name)
{
    for (const auto& candidate : {directory/(name+".wbspkg"), directory/"package.wbspkg", directory/"manifest.wbspkg"})
        if (fs::is_regular_file(candidate)) return candidate;
    return {};
}

struct Resolved
{
    Manifest manifest;
    fs::path source;
    std::string checksum;
    std::map<std::string, std::string> dependencies;
};

class Resolver
{
public:
    explicit Resolver(fs::path registry) : registry_(std::move(registry)) {}

    std::map<std::string, Resolved> resolve(const std::map<std::string, std::string>& roots)
    {
        for (const auto& [name, constraint] : roots) visit(name, constraint, {});
        return selected_;
    }

private:
    std::vector<std::pair<Manifest, fs::path>> versions(const std::string& name)
    {
        if (!safeName(name)) throw std::runtime_error("invalid package name: " + name);
        const fs::path packagePath = registry_ / "packages" / name;
        std::vector<std::pair<Manifest, fs::path>> result;
        std::error_code ec;
        for (fs::directory_iterator it(packagePath, ec), end; !ec && it != end; it.increment(ec))
        {
            if (!it->is_directory()) continue;
            const auto file = manifestPath(it->path(), name); if (file.empty()) continue;
            try { auto manifest = readManifest(file); if (manifest.name == name) result.emplace_back(std::move(manifest), it->path()); }
            catch (const std::exception&) { /* Invalid registry entries are not candidates. */ }
        }
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b)
        { return SemanticVersion::parse(a.first.version)->compare(*SemanticVersion::parse(b.first.version)) > 0; });
        return result;
    }

    void visit(const std::string& name, const std::string& constraintText, const std::vector<std::string>& chain)
    {
        if (std::find(chain.begin(), chain.end(), name) != chain.end())
        {
            std::string path; for (const auto& part : chain) { if (!path.empty()) path += " -> "; path += part; }
            throw std::runtime_error("dependency cycle detected: " + path + " -> " + name);
        }
        const auto constraint = VersionConstraint::parse(constraintText);
        if (!constraint) throw std::runtime_error("invalid version constraint for " + name + ": " + constraintText);
        if (const auto existing = selected_.find(name); existing != selected_.end())
        {
            const auto version = SemanticVersion::parse(existing->second.manifest.version);
            if (!version || !constraint->accepts(*version)) throw std::runtime_error("version conflict for " + name + ": selected " + existing->second.manifest.version + " does not satisfy " + constraintText);
            return;
        }
        auto candidates = versions(name);
        auto chosen = std::find_if(candidates.begin(), candidates.end(), [&](const auto& item)
        { return platformSupported(item.first)&&constraint->accepts(*SemanticVersion::parse(item.first.version)); });
        if (chosen == candidates.end()) throw std::runtime_error("no local registry version of " + name + " satisfies " + constraintText);
        const auto manifest = chosen->first;
        const auto source = chosen->second;
        const auto checksum = directoryChecksum(source,&manifest);
        selected_.emplace(name, Resolved{manifest, source, checksum, {}});
        auto nextChain = chain; nextChain.push_back(name);
        for (const auto& [dependency, range] : manifest.dependencies) visit(dependency, range, nextChain);
        for (const auto& [dependency, range] : manifest.optionalDependencies)
        {
            const auto previous=selected_;
            try { visit(dependency, range, nextChain); }
            catch (const std::exception&) { selected_=previous; /* Optional dependencies may be unavailable or conflict. */ }
        }
    }

    fs::path registry_;
    std::map<std::string, Resolved> selected_;
};

void copyPackage(const fs::path& source, const fs::path& destination)
{
    if (fs::exists(destination)) return;
    fs::create_directories(destination.parent_path());
    const auto canonicalSource = fs::canonical(source);
    for (fs::recursive_directory_iterator it(source, fs::directory_options::skip_permission_denied), end; it != end; ++it)
    {
        const auto status = it->symlink_status();
        if (fs::is_symlink(status)) throw std::runtime_error("package contains a symbolic link: " + it->path().string());
        const auto relative = it->path().lexically_relative(source);
        if (excluded(relative)) { if (it->is_directory()) it.disable_recursion_pending(); continue; }
        const auto target = destination / relative;
        if (it->is_directory()) fs::create_directories(target);
        else if (it->is_regular_file())
        {
            const auto resolved = fs::canonical(it->path());
            const auto inside = resolved.lexically_relative(canonicalSource);
            if (inside.empty() || *inside.begin() == "..") throw std::runtime_error("package path escapes its registry directory");
            fs::create_directories(target.parent_path()); fs::copy_file(it->path(), target);
        }
    }
}

std::string readLock(const fs::path& lockFile)
{ return fs::exists(lockFile) ? readFile(lockFile) : std::string{}; }

struct LockedPackage { std::string version, checksum, source; std::map<std::string,std::string> dependencies; std::vector<std::string> platforms; };

std::map<std::string, LockedPackage> lockPackages(const std::string& json)
{
    std::map<std::string, LockedPackage> result;
    if(!json.empty()&&!std::regex_search(json,std::regex(R"("lockVersion"\s*:\s*1\b)")))
        throw std::runtime_error("unsupported or malformed wobble.lock format");
    const auto object = jsonObject(json, "packages");
    if(object.empty())return result;
    std::size_t cursor=object.find('{')+1;
    while(cursor<object.size())
    {
        while(cursor<object.size()&&(std::isspace(static_cast<unsigned char>(object[cursor]))||object[cursor]==','))++cursor;
        if(cursor>=object.size()||object[cursor]=='}')break;
        if(object[cursor]!='"')throw std::runtime_error("malformed package key in wobble.lock");
        const auto keyStart=++cursor;bool escaped=false;
        while(cursor<object.size())
        {
            if(escaped){escaped=false;++cursor;continue;}
            if(object[cursor]=='\\'){escaped=true;++cursor;continue;}
            if(object[cursor]=='"')break;
            ++cursor;
        }
        if(cursor>=object.size())throw std::runtime_error("unterminated package key in wobble.lock");
        const std::string name=object.substr(keyStart,cursor-keyStart);++cursor;
        while(cursor<object.size()&&std::isspace(static_cast<unsigned char>(object[cursor])))++cursor;
        if(cursor>=object.size()||object[cursor++]!=':')throw std::runtime_error("missing colon after package key in wobble.lock");
        while(cursor<object.size()&&std::isspace(static_cast<unsigned char>(object[cursor])))++cursor;
        if(cursor>=object.size()||object[cursor]!='{')throw std::runtime_error("package lock entry must be an object");
        const auto start=cursor;int depth=0;bool quoted=false;escaped=false;
        for(;cursor<object.size();++cursor)
        {
            const char ch=object[cursor];
            if(quoted){if(escaped)escaped=false;else if(ch=='\\')escaped=true;else if(ch=='"')quoted=false;}
            else if(ch=='"')quoted=true;
            else if(ch=='{')++depth;
            else if(ch=='}'&&--depth==0){++cursor;break;}
        }
        if(depth!=0)throw std::runtime_error("unterminated package object in wobble.lock");
        const auto body=object.substr(start,cursor-start);
        LockedPackage locked;
        locked.version = jsonString(body, "version").value_or("");
        locked.checksum = jsonString(body, "checksum").value_or("");
        locked.source = jsonString(body, "source").value_or("");
        locked.dependencies = stringMap(jsonObject(body,"dependencies"));
        locked.platforms = stringArray(body,"platforms");
        if(!safeName(name)||!SemanticVersion::parse(locked.version))throw std::runtime_error("invalid package name or version in wobble.lock");
        if(!locked.checksum.empty()&&!std::regex_match(locked.checksum,std::regex("sha256:[0-9a-f]{64}")))throw std::runtime_error("invalid checksum in wobble.lock for "+name);
        if(!result.emplace(name,std::move(locked)).second)throw std::runtime_error("duplicate package entry in wobble.lock: "+name);
    }
    return result;
}

void writeLock(const fs::path& file, const std::map<std::string, Resolved>& packages)
{
    std::ostringstream output;
    output << "{\n  \"lockVersion\": 1,\n  \"registry\": \"local\",\n  \"packages\": {\n";
    for (auto it=packages.begin();it!=packages.end();++it)
    {
        output << "    \"" << jsonEscape(it->first) << "\": {\"version\": \"" << jsonEscape(it->second.manifest.version)
               << "\", \"source\": \"registry/packages/" << jsonEscape(it->first) << "/" << jsonEscape(it->second.manifest.version)
               << "\", \"checksum\": \"sha256:" << it->second.checksum << "\", \"platforms\": [";
        for(std::size_t i=0;i<it->second.manifest.platforms.size();++i){if(i)output<<", ";output<<"\""<<jsonEscape(it->second.manifest.platforms[i])<<"\"";}
        output << "], \"dependencies\": {";
        bool first = true;
        for (const auto& [name, range] : it->second.manifest.dependencies) { if (!first) output << ", "; first=false; output << "\"" << jsonEscape(name) << "\": \"" << jsonEscape(range) << "\""; }
        for(const auto& [name,range]:it->second.manifest.optionalDependencies){if(!first)output<<", ";first=false;output<<"\""<<jsonEscape(name)<<"\": \""<<jsonEscape(range)<<"\"";}
        output << "}}" << (std::next(it)==packages.end()?"\n":",\n");
    }
    output << "  }\n}\n";
    const auto temporary=file.string()+".tmp";
    { std::ofstream stream(temporary,std::ios::binary|std::ios::trunc); stream<<output.str(); if(!stream)throw std::runtime_error("could not write wobble.lock"); }
    commitTemporaryFile(temporary,file);
}

void copyManifestMetadata(const Manifest& m, const fs::path& source, const fs::path& destination)
{
    const auto manifest = manifestPath(source, m.name);
    if (manifest.empty()) throw std::runtime_error("package manifest was not found");
    fs::create_directories(destination);
    for (fs::recursive_directory_iterator it(source), end; it != end; ++it)
    {
        const auto relative = it->path().lexically_relative(source);
        if (excluded(relative)) { if (it->is_directory()) it.disable_recursion_pending(); continue; }
        if (it->is_symlink()) throw std::runtime_error("package contains symbolic links; refusing to publish");
        if(!includedByManifest(relative,m)){if(it->is_directory())it.disable_recursion_pending();continue;}
        const auto target=destination/relative;
        if(it->is_directory())fs::create_directories(target);
        else if(it->is_regular_file()){fs::create_directories(target.parent_path());fs::copy_file(it->path(),target,fs::copy_options::overwrite_existing);}
    }
}

int commandNewPackage(const std::vector<std::string>& args)
{
    if (args.size() != 3 || args[1] != "package" || !safeName(args[2]))
        throw std::runtime_error("usage: wobble new package <Name>");
    const fs::path root=args[2]; if(fs::exists(root))throw std::runtime_error("destination already exists: "+root.string());
    fs::create_directories(root/"src");
    std::ofstream manifest(root/(args[2]+".wbspkg"));
    manifest << "{\n  \"name\": \"" << jsonEscape(args[2]) << "\",\n  \"version\": \"1.0.0\",\n"
             << "  \"description\": \"\",\n  \"author\": \"\",\n  \"license\": \"MIT\",\n  \"wobbleVersion\": \"^26.0.0\",\n"
             << "  \"entry\": \"src/" << jsonEscape(args[2]) << ".wbs\",\n  \"dependencies\": {},\n"
             << "  \"optionalDependencies\": {},\n  \"platforms\": [\"any\"],\n  \"files\": [\"src/**\", \"README.md\", \"LICENSE\"],\n  \"keywords\": []\n}\n";
    std::ofstream source(root/"src"/(args[2]+".wbs"));
    source << "namespace " << args[2] << " {\n    public void Initialize() {}\n}\n";
    std::ofstream readme(root/"README.md"); readme << "# " << args[2] << "\n\nPackage for WobbleScript.\n";
    std::ofstream license(root/"LICENSE"); license << "MIT License\n\nCopyright (c) " << args[2] << " contributors\n";
    std::cout << "Created package project " << root.string() << "\n";
    return 0;
}

int commandPack(const bool listOnly=false)
{
    const auto root=fs::current_path();
    const auto manifestFile=manifestPath(root,root.filename().string());
    if(manifestFile.empty())throw std::runtime_error("no <package-name>.wbspkg manifest found in current directory");
    const auto manifest=readManifest(manifestFile);
    const auto output=root.parent_path()/(manifest.name+"-"+manifest.version+".wpk");
    std::vector<std::pair<std::string,std::string>> entries;
    std::uint64_t packageBytes=0;
    for(fs::recursive_directory_iterator it(root),end;it!=end;++it)
    {
        const auto relative=it->path().lexically_relative(root);
        if(excluded(relative)){if(it->is_directory())it.disable_recursion_pending();continue;}
        if(it->is_symlink())throw std::runtime_error("package contains symbolic links; refusing to pack");
        if(!includedByManifest(relative,manifest)){if(it->is_directory())it.disable_recursion_pending();continue;}
        if(it->is_regular_file())
        {
            const auto size=it->file_size();
            if(size>64ull*1024*1024||packageBytes+size>512ull*1024*1024)throw std::runtime_error("package exceeds the 512 MiB total or 64 MiB per-file limit");
            packageBytes+=size;entries.emplace_back(relative.generic_string(),readFile(it->path()));
        }
    }
    std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    if(listOnly)
    {
        std::cout<<"Package contents for "<<manifest.name<<"@"<<manifest.version<<":\n";
        for(const auto& [path,contents]:entries)std::cout<<"  "<<path<<" ("<<contents.size()<<" bytes)\n";
        return 0;
    }
    std::ofstream archive(output,std::ios::binary|std::ios::trunc);
    if(!archive)throw std::runtime_error("could not create archive: "+output.string());
    archive.write("WPKG0001",8);
    const auto write32=[&](std::uint32_t value){for(int shift=0;shift<32;shift+=8)archive.put(static_cast<char>(value>>shift));};
    const auto write64=[&](std::uint64_t value){for(int shift=0;shift<64;shift+=8)archive.put(static_cast<char>(value>>shift));};
    write32(static_cast<std::uint32_t>(entries.size()));
    for(const auto& [path,contents]:entries)
    {
        if(path.size()>4096)throw std::runtime_error("package path is too long");
        write32(static_cast<std::uint32_t>(path.size()));write64(contents.size());
        archive.write(path.data(),static_cast<std::streamsize>(path.size()));
        const auto digest=sha256(contents);archive.write(digest.data(),static_cast<std::streamsize>(digest.size()));
        archive.write(contents.data(),static_cast<std::streamsize>(contents.size()));
    }
    if(!archive)throw std::runtime_error("failed while writing package archive");
    std::cout<<"Packed "<<manifest.name<<"@"<<manifest.version<<" -> "<<output.string()<<" ("<<entries.size()<<" files)\nSHA-256: "<<sha256(readFile(output))<<'\n';
    return 0;
}

int commandPublish()
{
    const auto root=fs::current_path();
    const auto manifestFile=manifestPath(root,root.filename().string());
    if(manifestFile.empty())throw std::runtime_error("no package manifest found; run publish from a package project");
    const auto m=readManifest(manifestFile);
    if(!fs::is_regular_file(root/m.entry))throw std::runtime_error("package entry file does not exist: "+m.entry);
    const auto registry=registryRoot();
    const auto destination=registry/"packages"/m.name/m.version;
    if(fs::exists(destination))throw std::runtime_error(m.name+"@"+m.version+" already exists in the local registry");
    std::cout<<"Publish locally to "<<destination.string()<<"? [y/N] ";
    std::string confirmation;std::getline(std::cin,confirmation);
    if(confirmation!="y"&&confirmation!="Y"){std::cout<<"Publish cancelled.\n";return 0;}
    copyManifestMetadata(m,root,destination);
    std::cout<<"Published "<<m.name<<"@"<<m.version<<" to the local development registry.\n";
    return 0;
}

int commandCacheClean()
{
    const auto path=cacheRoot();std::error_code ec;
    if(!fs::exists(path)){std::cout<<"Package cache is already empty.\n";return 0;}
    std::uintmax_t bytes=0;
    for(fs::recursive_directory_iterator it(path,fs::directory_options::skip_permission_denied,ec),end;!ec&&it!=end;it.increment(ec))
        if(it->is_regular_file(ec))bytes+=it->file_size(ec);
    if(ec)throw std::runtime_error("could not measure package cache: "+ec.message());
    fs::remove_all(path,ec);if(ec)throw std::runtime_error("could not clean package cache: "+ec.message());
    std::cout<<"Removed "<<bytes<<" bytes from package cache at "<<path.string()<<"\n";return 0;
}

int addDependency(const fs::path& root,const std::string& spec);

fs::path unpackArchive(const fs::path& archive)
{
    constexpr std::uint64_t maxArchive=512ull*1024*1024,maxFile=64ull*1024*1024;
    std::error_code sizeError;
    if(fs::file_size(archive,sizeError)>maxArchive||sizeError)throw std::runtime_error("package archive exceeds the 512 MiB limit or cannot be read");
    const auto bytes=readFile(archive);
    if(bytes.size()>maxArchive)throw std::runtime_error("package archive exceeds the 512 MiB download limit");
    std::size_t cursor=0;
    const auto take=[&](const std::size_t count)->std::string_view
    {
        if(count>bytes.size()-cursor)throw std::runtime_error("truncated package archive");
        const auto result=std::string_view(bytes).substr(cursor,count);cursor+=count;return result;
    };
    if(take(8)!="WPKG0001")throw std::runtime_error("unsupported or invalid .wpk archive header");
    const auto read32=[&](){std::uint32_t value=0;for(unsigned i=0;i<4;++i)value|=std::uint32_t(static_cast<unsigned char>(take(1)[0]))<<(8*i);return value;};
    const auto read64=[&](){std::uint64_t value=0;for(unsigned i=0;i<8;++i)value|=std::uint64_t(static_cast<unsigned char>(take(1)[0]))<<(8*i);return value;};
    const auto count=read32();if(count>10000)throw std::runtime_error("package archive contains too many entries");
    const auto temporary=cacheRoot()/"incoming"/(sha256(archive.string()+std::to_string(bytes.size())).substr(0,20));
    std::error_code ec;fs::remove_all(temporary,ec);fs::create_directories(temporary);
    std::unordered_set<std::string> seen;std::uint64_t total=0;
    try
    {
        for(std::uint32_t i=0;i<count;++i)
        {
            const auto pathLength=read32();const auto fileSize=read64();
            if(pathLength==0||pathLength>4096||fileSize>maxFile||total+fileSize>maxArchive)throw std::runtime_error("package archive entry exceeds size or path limits");
            const std::string relative(take(pathLength));const auto expected=take(64);const auto contents=take(static_cast<std::size_t>(fileSize));total+=fileSize;
            const fs::path relativePath(relative);
            if(relative.find('\\')!=std::string::npos||relative.find(':')!=std::string::npos||relativePath.is_absolute()||relativePath.has_root_name())throw std::runtime_error("unsafe path in package archive");
            for(const auto& part:relativePath)if(part.empty()||part=="."||part=="..")throw std::runtime_error("path traversal entry in package archive");
            if(!seen.insert(relativePath.generic_string()).second)throw std::runtime_error("duplicate path in package archive");
            if(sha256(contents)!=expected)throw std::runtime_error("package archive entry checksum mismatch: "+relative);
            const auto destination=temporary/relativePath;
            fs::create_directories(destination.parent_path());
            const auto canonicalParent=fs::weakly_canonical(destination.parent_path());
            const auto canonicalRoot=fs::weakly_canonical(temporary);
            const auto inside=canonicalParent.lexically_relative(canonicalRoot);
            if(inside.empty()||*inside.begin()=="..")throw std::runtime_error("package archive path escapes extraction directory");
            std::ofstream output(destination,std::ios::binary|std::ios::trunc);output.write(contents.data(),static_cast<std::streamsize>(contents.size()));
            if(!output)throw std::runtime_error("could not extract package file: "+relative);
        }
        if(cursor!=bytes.size())throw std::runtime_error("package archive has unexpected trailing data");
        return temporary;
    }
    catch(...){fs::remove_all(temporary,ec);throw;}
}

int installArchive(const fs::path& root,const fs::path& archive)
{
    const auto extracted=unpackArchive(archive);
    try
    {
        const auto manifestFile=manifestPath(extracted,archive.stem().string().substr(0,archive.stem().string().rfind('-')));
        if(manifestFile.empty())throw std::runtime_error("archive does not contain a package manifest");
        const auto manifest=readManifest(manifestFile);
        std::cerr<<"Warning: installing untrusted package "<<manifest.name<<"@"<<manifest.version<<". No package scripts or binaries will be executed.\n";
        const auto destination=registryRoot()/"packages"/manifest.name/manifest.version;
        if(fs::exists(destination))
        {
            if(directoryChecksum(destination,&manifest)!=directoryChecksum(extracted,&manifest))throw std::runtime_error("local registry already has a different package with this name and version");
        }
        else copyManifestMetadata(manifest,extracted,destination);
        std::error_code ec;fs::remove_all(extracted,ec);
        return addDependency(root,manifest.name+"@="+manifest.version);
    }
    catch(...){std::error_code ec;fs::remove_all(extracted,ec);throw;}
}

int commandInfo(const fs::path& registry, const std::string& name)
{
    if(!safeName(name))throw std::runtime_error("invalid package name: "+name);
    const auto packageDir=registry/"packages"/name;
    bool found=false;
    for(fs::directory_iterator it(packageDir),end;it!=end;++it)if(it->is_directory())
    {
        const auto manifest=manifestPath(it->path(),name);if(manifest.empty())continue;
        const auto m=readManifest(manifest);if(!found)std::cout<<m.name<<" — "<<m.description<<"\nAuthor: "<<m.author<<"\nLicense: "<<m.license<<"\nDocumentation: "<<m.documentation<<"\nRepository: "<<m.repository<<"\nPlatforms: ";
        if(!found)std::cout<<(m.platforms.empty()?"any":m.platforms.front())<<'\n';
        std::cout<<"Version: "<<m.version<<"  dependencies: ";
        if(m.dependencies.empty())std::cout<<"none";else for(const auto& [dep,range]:m.dependencies)std::cout<<dep<<"@"<<range<<' ';
        std::cout<<'\n';found=true;
    }
    if(!found)throw std::runtime_error("package not found in local registry: "+name);
    return 0;
}

int commandSearch(const fs::path& registry, const std::string& query)
{
    const auto packages=registry/"packages";bool found=false;std::error_code ec;
    for(fs::directory_iterator it(packages,ec),end;!ec&&it!=end;it.increment(ec))if(it->is_directory())
    {
        const auto manifest=manifestPath(it->path(),it->path().filename().string());if(manifest.empty())continue;
        try { const auto m=readManifest(manifest);if(m.name.find(query)!=std::string::npos||m.description.find(query)!=std::string::npos||std::any_of(m.keywords.begin(),m.keywords.end(),[&](const auto& k){return k.find(query)!=std::string::npos;})){std::cout<<m.name<<"@"<<m.version<<"  "<<m.description<<'\n';found=true;} }
        catch(const std::exception&){}
    }
    if(!found)std::cout<<"No local package matches '"<<query<<"'.\n";
    return 0;
}

int commandList(const fs::path& root)
{
    const auto locked=lockPackages(readLock(root/"wobble.lock"));
    if(locked.empty()){std::cout<<"No packages are installed.\n";return 0;}
    for(const auto& [name,pkg]:locked)std::cout<<name<<"@"<<pkg.version<<"  "<<pkg.source<<'\n';
    return 0;
}

int commandCheck(const fs::path& root)
{
    const auto project=projectDependencies(root/"project.wbsproj");const auto lock=lockPackages(readLock(root/"wobble.lock"));
    bool valid=true;
    for(const auto& [name,constraintText]:project)
    {
        const auto constraint=VersionConstraint::parse(constraintText);
        if(!constraint){std::cerr<<"Invalid constraint for "<<name<<": "<<constraintText<<'\n';valid=false;continue;}
        const auto found=lock.find(name);
        if(found==lock.end()){std::cerr<<"Missing from wobble.lock: "<<name<<'\n';valid=false;continue;}
        const auto version=SemanticVersion::parse(found->second.version);
        if(!version||!constraint->accepts(*version)){std::cerr<<"Locked version conflict for "<<name<<": "<<found->second.version<<" does not satisfy "<<constraintText<<'\n';valid=false;}
        const auto installed=root/"packages"/name/found->second.version;
        if(!fs::is_directory(installed)){std::cerr<<"Package not installed: "<<name<<"@"<<found->second.version<<'\n';valid=false;continue;}
        try
        {
            const auto manifest=readManifest(manifestPath(installed,name));
            if(!platformSupported(manifest)){std::cerr<<"Package is not compatible with this platform/compiler: "<<name<<"@"<<found->second.version<<'\n';valid=false;}
            if(found->second.checksum.starts_with("sha256:")&&directoryChecksum(installed,&manifest)!=found->second.checksum.substr(7)){std::cerr<<"Checksum mismatch: "<<name<<"@"<<found->second.version<<'\n';valid=false;}
        }
        catch(const std::exception& error){std::cerr<<"Invalid installed package "<<name<<": "<<error.what()<<'\n';valid=false;}
    }
    for(const auto& [name,package]:lock)
    {
        const auto installed=root/"packages"/name/package.version;
        if(!fs::is_directory(installed)){std::cerr<<"Locked transitive package is not installed: "<<name<<"@"<<package.version<<'\n';valid=false;continue;}
        try
        {
            const auto manifest=readManifest(manifestPath(installed,name));
            if(package.checksum.starts_with("sha256:")&&directoryChecksum(installed,&manifest)!=package.checksum.substr(7))
            {std::cerr<<"Checksum mismatch: "<<name<<"@"<<package.version<<'\n';valid=false;}
            for(const auto& [dependency,range]:manifest.dependencies)
            {
                const auto found=lock.find(dependency);const auto constraint=VersionConstraint::parse(range);
                const auto version=found==lock.end()?std::optional<SemanticVersion>{}:SemanticVersion::parse(found->second.version);
                if(found==lock.end()||!constraint||!version||!constraint->accepts(*version))
                {std::cerr<<"Locked dependency conflict: "<<name<<" requires "<<dependency<<"@"<<range<<'\n';valid=false;}
            }
        }
        catch(const std::exception& error){std::cerr<<"Invalid locked package "<<name<<": "<<error.what()<<'\n';valid=false;}
    }
    if(valid){std::cout<<"Package dependencies are consistent. "<<lock.size()<<" package(s) locked.\n";return 0;}
    return 1;
}

int installDependencies(const fs::path& root,const std::map<std::string,std::string>& dependencies,
                        const bool restore,const bool update)
{
    const auto registry=registryRoot();
    std::map<std::string,Resolved> resolved;
    if(restore)
    {
        const auto lock=lockPackages(readLock(root/"wobble.lock"));
        if(lock.empty()&&!dependencies.empty())throw std::runtime_error("wobble.lock is missing or empty; run 'wobble install' or 'wobble add' first");
        for(const auto& [name,constraintText]:dependencies)
        {
            const auto locked=lock.find(name);if(locked==lock.end())throw std::runtime_error("wobble.lock does not contain project dependency "+name);
            const auto constraint=VersionConstraint::parse(constraintText);const auto version=SemanticVersion::parse(locked->second.version);
            if(!constraint||!version||!constraint->accepts(*version))throw std::runtime_error("lock entry for "+name+" violates project constraint "+constraintText);
            const auto source=registry/"packages"/name/locked->second.version;const auto file=manifestPath(source,name);
            if(file.empty())throw std::runtime_error("locked package is missing from registry: "+name+"@"+locked->second.version);
            const auto manifest=readManifest(file);const auto checksum=directoryChecksum(source,&manifest);
            if(!platformSupported(manifest))throw std::runtime_error("locked package is incompatible with this platform/compiler: "+name);
            const auto expected=locked->second.checksum;
            if(expected.starts_with("sha256:")&&checksum!=expected.substr(7))throw std::runtime_error("registry checksum changed for locked package "+name+"@"+locked->second.version);
            resolved.emplace(name,Resolved{manifest,source,checksum,{}});
        }
        // Lock entries contain the full resolved graph; preserve all exact versions on restore.
        for(const auto& [name,item]:lock)if(!resolved.contains(name))
        {
            const auto source=registry/"packages"/name/item.version;const auto file=manifestPath(source,name);
            if(file.empty())throw std::runtime_error("locked transitive dependency is missing: "+name+"@"+item.version);
            const auto manifest=readManifest(file);const auto checksum=directoryChecksum(source,&manifest);
            if(!platformSupported(manifest))throw std::runtime_error("locked package is incompatible with this platform/compiler: "+name);
            if(item.checksum.starts_with("sha256:")&&checksum!=item.checksum.substr(7))throw std::runtime_error("checksum mismatch for locked package "+name);
            resolved.emplace(name,Resolved{manifest,source,checksum,{}});
        }
        for(const auto& [name,item]:resolved)
        {
            for(const auto& [dependency,range]:item.manifest.dependencies)
            {
                const auto found=resolved.find(dependency);const auto constraint=VersionConstraint::parse(range);
                const auto version=found==resolved.end()?std::optional<SemanticVersion>{}:SemanticVersion::parse(found->second.manifest.version);
                if(found==resolved.end()||!constraint||!version||!constraint->accepts(*version))
                    throw std::runtime_error("wobble.lock has an inconsistent dependency graph: "+name+" requires "+dependency+"@"+range);
            }
        }
    }
    else
    {
        Resolver resolver(registry);resolved=resolver.resolve(dependencies);
    }
    // Package installation is staged in a sibling directory so a failed copy never leaves a partial tree.
    const auto stage=root/".wobble-package-stage";
    std::error_code ec;fs::remove_all(stage,ec);
    std::vector<fs::path> newlyInstalled;
    try
    {
        for(const auto& [name,item]:resolved)
        {
            const auto cache=cacheRoot()/name/item.manifest.version;
            fs::path cachedSource=item.source;
            if(fs::exists(cache))
            {
                try
                {
                    if(directoryChecksum(cache,&item.manifest)==item.checksum)cachedSource=cache;
                    else {fs::remove_all(cache,ec);std::cerr<<"Warning: discarded corrupted cache entry for "<<name<<"@"<<item.manifest.version<<".\n";}
                }
                catch(const std::exception&){fs::remove_all(cache,ec);std::cerr<<"Warning: discarded invalid cache entry for "<<name<<"@"<<item.manifest.version<<".\n";}
            }
            const auto target=stage/name/item.manifest.version;copyPackage(cachedSource,target);
            if(directoryChecksum(target,&item.manifest)!=item.checksum)throw std::runtime_error("checksum verification failed for "+name+"@"+item.manifest.version);
        }
        fs::create_directories(root/"packages");
        for(const auto& [name,item]:resolved)
        {
            const auto staged=stage/name/item.manifest.version;const auto destination=root/"packages"/name/item.manifest.version;
            if(fs::exists(destination))
            {
                const auto old=directoryChecksum(destination,&item.manifest);
                if(old!=item.checksum)throw std::runtime_error("refusing to overwrite modified package directory: "+destination.string());
                fs::remove_all(staged,ec);
            }
            else {fs::create_directories(destination.parent_path());fs::rename(staged,destination,ec);if(ec)throw std::runtime_error("could not install package: "+ec.message());newlyInstalled.push_back(destination);}
            const auto cache=cacheRoot()/name/item.manifest.version;
            if(!fs::exists(cache)){fs::create_directories(cache.parent_path());copyPackage(item.source,cache);if(directoryChecksum(cache,&item.manifest)!=item.checksum){fs::remove_all(cache,ec);throw std::runtime_error("cached package checksum mismatch for "+name);}}
        }
        fs::remove_all(stage,ec);
        writeLock(root/"wobble.lock",resolved);
    }
    catch(...){for(const auto& path:newlyInstalled)fs::remove_all(path,ec);fs::remove_all(stage,ec);throw;}
    static_cast<void>(update);
    std::cout<<"Restored "<<resolved.size()<<" package(s)"<<(restore?" from wobble.lock":" from local registry")<<".\n";
    return 0;
}

int removeDependency(const fs::path& root,const std::string& name)
{
    auto dependencies=projectDependencies(root/"project.wbsproj");
    if(!dependencies.erase(name))throw std::runtime_error("project does not depend on package: "+name);
    const auto previous=lockPackages(readLock(root/"wobble.lock"));
    const auto registry=registryRoot();Resolver resolver(registry);const auto resolved=resolver.resolve(dependencies);
    writeProjectDependencies(root/"project.wbsproj",dependencies);
    writeLock(root/"wobble.lock",resolved);
    std::error_code ec;
    for(const auto& [oldName,oldPackage]:previous)
    {
        const auto stillNeeded=resolved.find(oldName);
        if(stillNeeded!=resolved.end()&&stillNeeded->second.manifest.version==oldPackage.version)continue;
        fs::remove_all(root/"packages"/oldName/oldPackage.version,ec);
        if(ec)throw std::runtime_error("could not remove unused package "+oldName+": "+ec.message());
    }
    std::cout<<"Removed dependency "<<name<<" and pruned packages no longer required.\n";
    return 0;
}

int addDependency(const fs::path& root,const std::string& spec)
{
    const auto at=spec.find('@');const auto name=spec.substr(0,at);const auto constraint=at==std::string::npos?"*":spec.substr(at+1);
    if(!safeName(name)||!VersionConstraint::parse(constraint))throw std::runtime_error("expected package name optionally followed by @version-constraint");
    auto dependencies=projectDependencies(root/"project.wbsproj");
    const auto old=dependencies.find(name);const bool existed=old!=dependencies.end();const std::string previous=existed?old->second:std::string{};
    dependencies[name]=constraint;
    writeProjectDependencies(root/"project.wbsproj",dependencies);
    try{return installDependencies(root,dependencies,false,false);}
    catch(...){if(existed)dependencies[name]=previous;else dependencies.erase(name);try{writeProjectDependencies(root/"project.wbsproj",dependencies);}catch(...){}throw;}
}

void usage()
{
    std::cerr<<"Package commands:\n"
             <<"  wobble install <name[@constraint]> | wobble add <name[@constraint]>\n"
             <<"  wobble remove <name> | wobble update [name] | wobble restore | wobble list\n"
             <<"  wobble search <query> | wobble info <name> | wobble check\n"
             <<"  wobble cache clean | wobble new package <name> | wobble pack | wobble publish\n"
             <<"Set WOBBLESCRIPT_REGISTRY to a local registry directory containing packages/<name>/<version>/.\n";
}
} // namespace

int PackageManager::run(const std::vector<std::string>& args) const
{
    try
    {
        if(args.empty()){usage();return 2;}
        if(args[0]=="new")return commandNewPackage(args);
        if(args[0]=="pack")
        {if(args.size()==1)return commandPack();if(args.size()==2&&args[1]=="--list")return commandPack(true);throw std::runtime_error("usage: wobble pack [--list]");}
        if(args[0]=="publish")return commandPublish();
        if(args[0]=="cache")
        {if(args.size()==2&&args[1]=="clean")return commandCacheClean();throw std::runtime_error("usage: wobble cache clean");}
        if(args[0]=="search")
        {if(args.size()!=2)throw std::runtime_error("usage: wobble search <query>");return commandSearch(registryRoot(),args[1]);}
        if(args[0]=="info")
        {if(args.size()!=2)throw std::runtime_error("usage: wobble info <package>");return commandInfo(registryRoot(),args[1]);}
        if(args[0]=="install"||args[0]=="add")
        {
            if(args.size()!=2)throw std::runtime_error("usage: wobble "+args[0]+" <name[@constraint]>");
            const auto root=projectRoot();
            if(args[0]=="install"&&fs::is_regular_file(args[1])&&fs::path(args[1]).extension()==".wpk")return installArchive(root,args[1]);
            return addDependency(root,args[1]);
        }
        if(args[0]=="list")
        {if(args.size()!=1)throw std::runtime_error("usage: wobble list");return commandList(projectRoot());}
        if(args[0]=="check")
        {if(args.size()!=1)throw std::runtime_error("usage: wobble check");return commandCheck(projectRoot());}
        if(args[0]=="restore")
        {if(args.size()!=1)throw std::runtime_error("usage: wobble restore");const auto root=projectRoot();return installDependencies(root,projectDependencies(root/"project.wbsproj"),true,false);}
        if(args[0]=="remove")
        {if(args.size()!=2||!safeName(args[1]))throw std::runtime_error("usage: wobble remove <package>");return removeDependency(projectRoot(),args[1]);}
        if(args[0]=="update")
        {
            if(args.size()>2)throw std::runtime_error("usage: wobble update [package]");
            const auto root=projectRoot();auto dependencies=projectDependencies(root/"project.wbsproj");
            if(args.size()==2&&!dependencies.contains(args[1]))throw std::runtime_error("project does not depend on package: "+args[1]);
            if(args.size()==2)
            {
                const auto locked=lockPackages(readLock(root/"wobble.lock"));
                for(auto& [name,constraint]:dependencies)if(name!=args[1]&&locked.contains(name))constraint="="+locked.at(name).version;
            }
            return installDependencies(root,dependencies,false,true);
        }
        usage();return 2;
    }
    catch(const std::exception& error){std::cerr<<"Package manager error: "<<error.what()<<'\n';return 1;}
}
} // namespace wobble::packages
