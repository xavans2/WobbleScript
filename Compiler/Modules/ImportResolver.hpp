#pragma once

#include "../Diagnostics/Diagnostic.hpp"
#include "../Parser/AST.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace wobble
{
struct ProjectConfiguration
{
    std::string name;
    std::string version = "26.0.3";
    std::filesystem::path entry;
    std::vector<std::filesystem::path> sourceDirectories;
    std::filesystem::path output = "Build/program.wbc";
    std::unordered_map<std::string,std::string> compilerSettings;
    std::vector<std::string> dependencies;
    std::unordered_map<std::string,std::string> dependencyConstraints;
    bool fromProjectFile = false;
};

struct ModuleLoadResult
{
    std::unique_ptr<Program> program;
    ProjectConfiguration configuration;
    std::filesystem::path projectRoot;
    std::vector<std::filesystem::path> sourceFiles;
    std::vector<Diagnostic> diagnostics;
    std::size_t modulesResolved = 0;
    [[nodiscard]] bool successful() const noexcept { return diagnostics.empty() && program != nullptr; }
};

class ImportResolver final
{
public:
    [[nodiscard]] ModuleLoadResult load(const std::filesystem::path& input,
                                        bool includeAllProjectSources = false);

private:
    struct ParsedModule
    {
        std::filesystem::path path;
        std::string name;
        std::unique_ptr<Program> program;
        std::filesystem::file_time_type modified{};
        std::uintmax_t size = 0;
        bool loaded = false;
        std::vector<std::filesystem::path> dependencyFiles;
    };
    struct ResolvedImport
    {
        std::filesystem::path file;
        std::string module;
        std::string symbol;
    };

    [[nodiscard]] bool readConfiguration(const std::filesystem::path& projectFile,
                                         ProjectConfiguration& configuration,
                                         std::vector<Diagnostic>& diagnostics) const;
    [[nodiscard]] bool parseModule(const std::filesystem::path& file,
                                   std::vector<Diagnostic>& diagnostics);
    [[nodiscard]] std::optional<ResolvedImport> resolvePath(const std::string& dottedPath,
        const std::filesystem::path& importer, const std::vector<std::filesystem::path>& roots,
        bool allowSymbolTail) const;
    void resolveImports(ModuleLoadResult& result,
                        const std::vector<std::filesystem::path>& roots,
                        const std::vector<std::filesystem::path>& initialFiles);
    [[nodiscard]] std::string moduleName(const std::filesystem::path& file,
                                         const std::filesystem::path& root) const;
    [[nodiscard]] std::string declaredNamespace(const Program& program) const;
    [[nodiscard]] bool isBuiltin(const std::string& name) const;

    std::unordered_map<std::string,ParsedModule> cache_;
};
} // namespace wobble
