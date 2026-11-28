#include "Modules/ImportResolver.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace
{
int failures = 0;
int assertions = 0;

void expect(const bool condition, const std::string& message)
{
    ++assertions;
    if (!condition)
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void write(const std::filesystem::path& path, const std::string& contents)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << contents;
}

std::filesystem::path makeProject(const std::string& name)
{
    const auto root = std::filesystem::temp_directory_path() / ("wobble-module-test-" + name);
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    write(root / "project.wbsproj",
          "{\n  \"name\": \"TestProject\",\n  \"version\": \"1.0\",\n"
          "  \"entry\": \"src/Main.wbs\",\n  \"sourceDirectories\": [\"src\"],\n"
          "  \"output\": \"Build/Test.wbc\",\n  \"compiler\": {\"warnings\": true, \"languageStandard\": \"c++20\"},\n"
          "  \"dependencies\": []\n}\n");
    return root;
}

bool hasDiagnostic(const wobble::ModuleLoadResult& result, const std::string& code,
                   const std::string& text = {})
{
    for (const auto& diagnostic : result.diagnostics)
        if (diagnostic.code == code && (text.empty() || diagnostic.description.find(text) != std::string::npos))
            return true;
    return false;
}

void testRelativeImportAndProjectMetadata()
{
    const auto root = makeProject("relative");
    write(root / "src/Main.wbs", "import Library.Tools as Tools; namespace Main { void Entry() {} }");
    write(root / "src/Library/Tools.wbs", "namespace Library { public int Value() { return 42; } }");

    wobble::ImportResolver resolver;
    const auto result = resolver.load(root / "project.wbsproj", false);
    expect(result.successful(), "relative imports resolve from configured source directories");
    expect(result.sourceFiles.size() == 2, "only entry and required imported source are loaded");
    expect(result.modulesResolved == 2, "project modules are collected");
    expect(result.configuration.compilerSettings.contains("warnings"), "compiler settings are parsed");
    bool dependencyRecorded = false;
    if (result.program)
        for (const auto& module : result.program->modules)
            if (module->name == "src.Main" && module->dependencies.size() == 1)
                dependencyRecorded = true;
    expect(dependencyRecorded, "resolved import is recorded in the dependency graph");
    std::filesystem::remove_all(root);
}

void testUsingLoadsDependencyAndCyclesAreReported()
{
    const auto root = makeProject("using-cycle");
    write(root / "src/Main.wbs", "using Library; namespace Main { void Entry() {} }");
    write(root / "src/Library.wbs", "using Main; namespace Library { void Helper() {} }");

    wobble::ImportResolver resolver;
    const auto result = resolver.load(root / "project.wbsproj", false);
    expect(hasDiagnostic(result, "E3010", "Circular module dependency"),
           "cycles through namespace using directives are reported");
    expect(result.sourceFiles.size() == 2, "using dependency is loaded once");
    std::filesystem::remove_all(root);
}

void testConfiguredDependencies()
{
    const auto root = makeProject("configured-dependency");
    write(root / "src/Main.wbs", "namespace Main { void Entry() {} }");
    write(root / "src/MathUtils.wbs", "namespace MathUtils { public int Clamp() { return 1; } }");
    const auto projectFile = root / "project.wbsproj";
    std::ifstream input(projectFile);
    std::string config{std::istreambuf_iterator<char>(input), {}};
    const auto marker = config.find("\"dependencies\": []");
    config.replace(marker, std::string("\"dependencies\": []").size(),
                   "\"dependencies\": [\"MathUtils\"]");
    write(projectFile, config);

    wobble::ImportResolver resolver;
    const auto result = resolver.load(projectFile, false);
    expect(result.successful(), "configured source dependencies resolve");
    expect(result.sourceFiles.size() == 2, "configured dependency source is included");
    bool entryDependency = false;
    if (result.program)
        for (const auto& module : result.program->modules)
            if (module->name == "src.Main" && module->dependencies.size() == 1 &&
                module->dependencies.front() == "src.MathUtils")
                entryDependency = true;
    expect(entryDependency, "configured dependency is included in the module graph");
    std::filesystem::remove_all(root);
}

void testMissingImportAndCacheInvalidation()
{
    const auto root = makeProject("cache");
    const auto main = root / "src/Main.wbs";
    write(main, "namespace Main { int Value() { return 1; } }");
    wobble::ImportResolver resolver;
    auto first = resolver.load(main, false);
    expect(first.successful(), "single-file project loads");
    expect(wobble::printAst(*first.program).find("Literal (1)") != std::string::npos,
           "initial source contents are parsed");
    write(main, "namespace Main { int Value() { return 2; } }");
    auto second = resolver.load(main, false);
    expect(second.successful(), "updated source reloads");
    expect(wobble::printAst(*second.program).find("Literal (2)") != std::string::npos,
           "changed source does not return stale cached AST");

    write(main, "import Missing.Library; namespace Main { void Entry() {} }");
    const auto missing = resolver.load(main, false);
    expect(hasDiagnostic(missing, "E3001", "Missing.Library"), "missing module receives a specific diagnostic");
    std::filesystem::remove_all(root);
}
} // namespace

int main()
{
    testRelativeImportAndProjectMetadata();
    testUsingLoadsDependencyAndCyclesAreReported();
    testConfiguredDependencies();
    testMissingImportAndCacheInvalidation();
    if (failures != 0)
    {
        std::cerr << failures << " of " << assertions << " assertions failed.\n";
        return 1;
    }
    std::cout << "All " << assertions << " module assertions passed.\n";
    return 0;
}
