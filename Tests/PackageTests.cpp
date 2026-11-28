#include "SemVer.hpp"
#include "PackageManager.hpp"

#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace
{
int failures=0, assertions=0;
void expect(bool condition,const std::string& message)
{++assertions;if(!condition){++failures;std::cerr<<"FAIL: "<<message<<'\n';}}

void append32(std::string& bytes,std::uint32_t value)
{for(unsigned i=0;i<4;++i)bytes.push_back(static_cast<char>(value>>(8*i)));}
void append64(std::string& bytes,std::uint64_t value)
{for(unsigned i=0;i<8;++i)bytes.push_back(static_cast<char>(value>>(8*i)));}

std::string emptyArchiveEntry(const std::string& path)
{
    std::string archive="WPKG0001";
    append32(archive,1);append32(archive,static_cast<std::uint32_t>(path.size()));append64(archive,0);
    archive+=path;
    archive+="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
    return archive;
}

void setEnvironment(const char* key,const std::string& value)
{
#ifdef _WIN32
    _putenv_s(key,value.c_str());
#else
    setenv(key,value.c_str(),1);
#endif
}

void testArchivePathTraversalIsRejected()
{
    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path()/"wobble-package-archive-test";
    std::error_code ec;fs::remove_all(root,ec);fs::create_directories(root/"project");
    {std::ofstream project(root/"project"/"project.wbsproj");project<<"{\"name\":\"ArchiveTest\",\"entry\":\"Main.wbs\",\"dependencies\":[]}\n";}
    const auto original=fs::current_path();fs::current_path(root/"project");
    setEnvironment("WOBBLESCRIPT_REGISTRY",(root/"registry").string());
    setEnvironment("WOBBLESCRIPT_CACHE",(root/"cache").string());
    const auto archive=root/"escape.wpk";
    {std::ofstream output(archive,std::ios::binary);const auto bytes=emptyArchiveEntry("../../escaped.txt");output.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));}
    const auto result=wobble::packages::PackageManager{}.run({"install",archive.string()});
    expect(result!=0,"path-traversal archive is rejected");
    expect(!fs::exists(root.parent_path()/"escaped.txt"),"archive extraction does not write outside its temporary root");
    fs::current_path(original);fs::remove_all(root,ec);
}
}

int main()
{
    using wobble::packages::SemanticVersion;
    using wobble::packages::VersionConstraint;
    const auto v100=SemanticVersion::parse("1.0.0");
    const auto v121=SemanticVersion::parse("1.2.1");
    const auto v200=SemanticVersion::parse("2.0.0");
    expect(v100.has_value(),"parses semantic versions");
    expect(!SemanticVersion::parse("1.0"),"rejects incomplete semantic versions");
    expect(SemanticVersion::parse("1.0.0-alpha")->compare(*v100)<0,"prerelease sorts before stable release");
    expect(SemanticVersion::parse("1.0.0-alpha.2")->compare(*SemanticVersion::parse("1.0.0-alpha.10"))<0,"numeric prerelease identifiers sort numerically");
    const auto caret=VersionConstraint::parse("^1.2.0");
    expect(caret&&caret->accepts(*v121)&&!caret->accepts(*v200),"caret range excludes next major");
    const auto range=VersionConstraint::parse(">=1.0.0 <2.0.0");
    expect(range&&range->accepts(*v100)&&range->accepts(*v121)&&!range->accepts(*v200),"compound comparator ranges work");
    const auto wildcard=VersionConstraint::parse("1.2.x");
    expect(wildcard&&wildcard->accepts(*v121)&&!wildcard->accepts(*v100),"wildcard ranges select a minor line");
    const auto alternatives=VersionConstraint::parse("<1.0.0 || >=2.0.0");
    expect(alternatives&&alternatives->accepts(*v200)&&!alternatives->accepts(*v121),"disjunction ranges work");
    const auto tilde=VersionConstraint::parse("~1.2.0");
    expect(tilde&&tilde->accepts(*v121)&&!tilde->accepts(*v200),"tilde range stays within its minor line");
    const auto stable=VersionConstraint::parse("*");
    expect(stable&&!stable->accepts(*SemanticVersion::parse("1.0.0-beta")),"wildcard ranges exclude prerelease versions by default");
    testArchivePathTraversalIsRejected();
    if(failures){std::cerr<<failures<<" of "<<assertions<<" package assertions failed.\n";return 1;}
    std::cout<<"All "<<assertions<<" package assertions passed.\n";return 0;
}
