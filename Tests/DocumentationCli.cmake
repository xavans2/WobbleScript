if(NOT DEFINED WOBBLESCRIPT OR NOT DEFINED TEST_ROOT)
    message(FATAL_ERROR "DocumentationCli requires WOBBLESCRIPT and TEST_ROOT")
endif()
file(REMOVE_RECURSE "${TEST_ROOT}")
file(MAKE_DIRECTORY "${TEST_ROOT}/src")
file(WRITE "${TEST_ROOT}/project.wbsproj"
    "{\n  \"name\": \"DocumentationCli\",\n  \"version\": \"1.0.0\",\n  \"entry\": \"src/Main.wbs\",\n  \"sourceDirectories\": [\"src\"],\n  \"output\": \"Build/DocumentationCli.wbc\",\n  \"dependencies\": []\n}\n")
file(WRITE "${TEST_ROOT}/src/Main.wbs"
    "/// Example namespace.\nnamespace Sample {\n  /// Adds two values.\n  /// @param left Left value.\n  /// @param right Right value.\n  /// @returns Their sum.\n  /// @example\n  /// int result = 2 + 3;\n  public int Add(int left, int right) { return left + right; }\n}\n")
file(WRITE "${TEST_ROOT}/wbsdoc.json"
    "{\n  \"projectName\": \"Configured Docs\",\n  \"outputDirectory\": \"api-docs\",\n  \"formats\": [\"markdown\", \"html\"],\n  \"includeBuiltins\": true,\n  \"theme\": \"dark\",\n  \"navigation\": [\"Sample\", \"Math\"]\n}\n")
execute_process(COMMAND "${WOBBLESCRIPT}" docs generate "${TEST_ROOT}"
    WORKING_DIRECTORY "${TEST_ROOT}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "docs generate failed: ${output}${error}")
endif()
foreach(path "${TEST_ROOT}/api-docs/index.html" "${TEST_ROOT}/api-docs/index.md"
             "${TEST_ROOT}/api-docs/api-reference.md" "${TEST_ROOT}/api-docs/namespaces/sample.md")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "docs generate did not create ${path}")
    endif()
endforeach()
file(READ "${TEST_ROOT}/api-docs/index.html" html)
if(NOT html MATCHES "Configured Docs" OR NOT html MATCHES "Sample.Add" OR NOT html MATCHES "Math.Sin" OR NOT html MATCHES "color-scheme:dark")
    message(FATAL_ERROR "HTML output is missing project API, built-ins, or configured metadata")
endif()
execute_process(COMMAND "${WOBBLESCRIPT}" docs check "${TEST_ROOT}" --check-examples
    WORKING_DIRECTORY "${TEST_ROOT}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "docs check failed: ${output}${error}")
endif()

file(MAKE_DIRECTORY "${TEST_ROOT}/package/src")
file(WRITE "${TEST_ROOT}/package/package.wbspkg"
    "{\n  \"name\": \"DocPackage\",\n  \"version\": \"2.1.0\",\n  \"description\": \"Package description\",\n  \"author\": \"Docs Team\",\n  \"documentation\": \"https://example.invalid/docs\",\n  \"dependencies\": { \"MathUtils\": \"^1.0.0\" }\n}\n")
file(WRITE "${TEST_ROOT}/package/README.md" "Package README metadata.\n")
file(WRITE "${TEST_ROOT}/package/src/Package.wbs" "/// Package API.\nnamespace Package { public int Value() { return 2; } }\n")
execute_process(COMMAND "${WOBBLESCRIPT}" docs generate "${TEST_ROOT}/package/package.wbspkg" --format html
    WORKING_DIRECTORY "${TEST_ROOT}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "package docs generation failed: ${output}${error}")
endif()
file(READ "${TEST_ROOT}/package/docs/index.html" packageHtml)
if(NOT packageHtml MATCHES "DocPackage" OR NOT packageHtml MATCHES "2.1.0" OR
   NOT packageHtml MATCHES "MathUtils" OR NOT packageHtml MATCHES "Package README metadata")
    message(FATAL_ERROR "package docs are missing manifest or README metadata")
endif()
