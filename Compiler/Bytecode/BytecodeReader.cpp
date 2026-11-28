#include "BytecodeReader.hpp"

#include <bit>
#include <fstream>
#include <istream>
#include <limits>
#include <map>

namespace wobble
{
namespace
{
std::uint8_t readU8(std::istream& in)
{
    const int value = in.get();
    if (value == std::char_traits<char>::eof()) throw BytecodeError("Unexpected end of WBC file.");
    return static_cast<std::uint8_t>(value);
}
std::uint16_t readU16(std::istream& in)
{
    const std::uint16_t a = readU8(in), b = readU8(in);
    return static_cast<std::uint16_t>(a | (b << 8U));
}
std::uint32_t readU32(std::istream& in)
{
    std::uint32_t value = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) value |= std::uint32_t(readU8(in)) << shift;
    return value;
}
std::uint64_t readU64(std::istream& in)
{
    std::uint64_t value = 0;
    for (unsigned shift = 0; shift < 64; shift += 8) value |= std::uint64_t(readU8(in)) << shift;
    return value;
}
std::string readString(std::istream& in)
{
    const std::uint32_t size = readU32(in);
    if (size > 64U * 1024U * 1024U) throw BytecodeError("WBC string exceeds the safety limit.");
    std::string value(size, '\0');
    in.read(value.data(), static_cast<std::streamsize>(size));
    if (!in) throw BytecodeError("Unexpected end of WBC string.");
    return value;
}
std::uint32_t readCount(std::istream& in, const char* what)
{
    const std::uint32_t count = readU32(in);
    if (count > 4U * 1024U * 1024U) throw BytecodeError(std::string("WBC ") + what + " count exceeds the safety limit.");
    return count;
}
void validateStringId(const Bytecode& code, const std::uint32_t id)
{
    if (id >= code.stringTable.size()) throw BytecodeError("WBC contains an invalid string table reference.");
}
} // namespace

Bytecode BytecodeReader::read(std::istream& in)
{
    char magic[4]{};
    in.read(magic, 4);
    if (!in || std::string(magic, 4) != std::string("WBC\0", 4))
        throw BytecodeError("Not a WBC bytecode file (invalid magic header).");

    Bytecode code;
    code.version = readU16(in);
    if (code.version < WbcMinimumReadableVersion || code.version > WbcFormatVersion)
        throw BytecodeError("Unsupported WBC bytecode version.");
    if (code.version == 1) code.debugInfoEnabled = false;
    const auto flags=readU16(in);if((flags&~std::uint16_t{1})!=0)throw BytecodeError("Unsupported WBC format flags.");
    code.mmEnabled=(flags&1U)!=0;

    const std::uint32_t strings = readCount(in, "string");
    code.stringTable.reserve(strings);
    for (std::uint32_t i = 0; i < strings; ++i) code.stringTable.push_back(readString(in));

    const std::uint32_t constants = readCount(in, "constant");
    code.constants.reserve(constants);
    for (std::uint32_t i = 0; i < constants; ++i)
    {
        BytecodeConstant constant;
        const auto tag = static_cast<ConstantKind>(readU8(in));
        constant.kind = tag;
        switch (tag)
        {
        case ConstantKind::Integer: constant.value = std::bit_cast<std::int64_t>(readU64(in)); break;
        case ConstantKind::Float: constant.value = std::bit_cast<float>(readU32(in)); break;
        case ConstantKind::Double: constant.value = std::bit_cast<double>(readU64(in)); break;
        case ConstantKind::Boolean:
        {
            const std::uint8_t value = readU8(in);
            if (value > 1) throw BytecodeError("Invalid boolean constant in WBC file.");
            constant.value = value != 0;
            break;
        }
        case ConstantKind::String: case ConstantKind::Character:
            constant.value = readU32(in); break;
        case ConstantKind::Null: constant.value = std::monostate{}; break;
        default: throw BytecodeError("Invalid constant tag in WBC file.");
        }
        code.constants.push_back(constant);
    }

    const std::uint32_t globals = readCount(in, "global");
    code.globals.reserve(globals);
    for (std::uint32_t i = 0; i < globals; ++i)
        code.globals.push_back({readU32(in), readU32(in), readU32(in), readU32(in)});

    const std::uint32_t classes = readCount(in, "class");
    code.classes.reserve(classes);
    for (std::uint32_t i = 0; i < classes; ++i)
    {
        ClassMetadata cls;
        cls.id = readU32(in); cls.name = readU32(in); cls.qualifiedName = readU32(in);
        const std::uint32_t fields = readCount(in, "field");
        cls.fields.reserve(fields);
        for (std::uint32_t field = 0; field < fields; ++field)
            cls.fields.push_back({readU32(in), readU32(in), readU32(in)});
        code.classes.push_back(std::move(cls));
    }

    const std::uint32_t functions = readCount(in, "function");
    code.functions.reserve(functions);
    for (std::uint32_t i = 0; i < functions; ++i)
    {
        FunctionMetadata fn;
        fn.id = readU32(in); fn.name = readU32(in); fn.qualifiedName = readU32(in);
        fn.nameSpace = readU32(in); fn.className = readU32(in); fn.returnType = readU32(in);
        fn.startInstruction = readU32(in); fn.instructionCount = readU32(in);
        fn.parameterCount = readU16(in); fn.localCount = readU16(in);
        const std::uint8_t flags = readU8(in);
        if ((flags & ~std::uint8_t{7}) != 0) throw BytecodeError("Invalid function flags.");
        fn.isNative = (flags & 1U) != 0; fn.hasReceiver = (flags & 2U) != 0;
        fn.variadic = (flags & 4U) != 0;
        for (std::uint16_t p = 0; p < fn.parameterCount; ++p)
        {
            fn.parameterNames.push_back(readU32(in)); fn.parameterTypes.push_back(readU32(in));
        }
        code.functions.push_back(std::move(fn));
    }
    code.entryFunctionId = readU32(in);

    const std::uint32_t instructions = readCount(in, "instruction");
    code.instructions.reserve(instructions);
    for (std::uint32_t i = 0; i < instructions; ++i)
    {
        const std::uint8_t opcode = readU8(in);
        if (!isValidOpcode(opcode)) throw BytecodeError("Invalid opcode in WBC file.");
        Instruction instruction;
        instruction.opcode = static_cast<Opcode>(opcode);
        const std::uint8_t operands = readU8(in);
        instruction.operands.reserve(operands);
        for (std::uint8_t op = 0; op < operands; ++op)
            instruction.operands.push_back(std::bit_cast<std::int64_t>(readU64(in)));
        instruction.line = readU32(in); instruction.column = readU32(in);
        instruction.sourceFile = readU32(in);
        code.instructions.push_back(std::move(instruction));
    }

    if (code.version >= 2)
    {
        const auto enabled = readU8(in);
        if (enabled > 1) throw BytecodeError("Invalid debug metadata flag.");
        code.debugInfoEnabled = enabled != 0;
        if (code.debugInfoEnabled)
        {
            const auto modules = readCount(in, "debug module");
            code.debugModules.reserve(modules);
            for (std::uint32_t i = 0; i < modules; ++i)
                code.debugModules.push_back({readU32(in), readU32(in), readU32(in)});
            const auto globalsWithDebug = readCount(in, "global debug metadata");
            if (globalsWithDebug != code.globals.size()) throw BytecodeError("Global debug metadata count mismatch.");
            for (std::uint32_t i = 0; i < globalsWithDebug; ++i)
            {
                code.globalSourceFiles.push_back(readU32(in));
                code.globalSourceLines.push_back(readU32(in));
                code.globalSourceColumns.push_back(readU32(in));
            }
            const auto functionsWithDebug = readCount(in, "function debug metadata");
            if (functionsWithDebug != code.functions.size()) throw BytecodeError("Function debug metadata count mismatch.");
            code.functionSourceFiles.reserve(functionsWithDebug);
            code.functionSourceLines.reserve(functionsWithDebug);
            code.functionSourceColumns.reserve(functionsWithDebug);
            code.functionVariables.resize(functionsWithDebug);
            for (std::uint32_t i = 0; i < functionsWithDebug; ++i)
            {
                code.functionSourceFiles.push_back(readU32(in));
                code.functionSourceLines.push_back(readU32(in));
                code.functionSourceColumns.push_back(readU32(in));
                const auto variables = readCount(in, "debug variable");
                code.functionVariables[i].reserve(variables);
                for (std::uint32_t v = 0; v < variables; ++v)
                {
                    DebugVariableMetadata variable;
                    variable.name = readU32(in); variable.type = readU32(in); variable.slot = readU32(in);
                    variable.scopeStartInstruction = readU32(in); variable.scopeEndInstruction = readU32(in);
                    variable.sourceFile = readU32(in); variable.declarationLine = readU32(in);
                    variable.declarationColumn = readU32(in); variable.scopeId = readU32(in);
                    const auto variableFlags = readU8(in);
                    if (variableFlags & ~std::uint8_t{3}) throw BytecodeError("Invalid debug variable flags.");
                    variable.isParameter = (variableFlags & 1U) != 0;
                    variable.isReceiver = (variableFlags & 2U) != 0;
                    code.functionVariables[i].push_back(variable);
                }
            }
        }
    }

    for (const auto& global : code.globals)
    { validateStringId(code, global.name); validateStringId(code, global.qualifiedName); validateStringId(code, global.type); }
    for (const auto& cls : code.classes)
    {
        if (cls.id >= code.classes.size() || &cls != &code.classes[cls.id])
            throw BytecodeError("WBC class ids are not contiguous.");
        validateStringId(code, cls.name); validateStringId(code, cls.qualifiedName);
        for (const auto& field : cls.fields) { validateStringId(code, field.name); validateStringId(code, field.type); }
    }
    if (code.debugInfoEnabled)
    {
        const auto validOptionalString = [&](const std::uint32_t id)
        { if (id != NoDebugString) validateStringId(code, id); };
        for (const auto& module : code.debugModules)
        { validateStringId(code, module.name); validateStringId(code, module.nameSpace); validOptionalString(module.sourceFile); }
        for (const auto id : code.globalSourceFiles) validOptionalString(id);
        for (const auto id : code.functionSourceFiles) validOptionalString(id);
        for (std::size_t i = 0; i < code.functionVariables.size(); ++i)
            for (const auto& variable : code.functionVariables[i])
            {
                validateStringId(code, variable.name); validateStringId(code, variable.type);
                validOptionalString(variable.sourceFile);
                if (variable.slot >= code.functions[i].localCount ||
                    variable.scopeStartInstruction > variable.scopeEndInstruction ||
                    variable.scopeEndInstruction > code.instructions.size())
                    throw BytecodeError("Invalid debug variable scope metadata.");
            }
    }
    for (std::size_t functionIndex = 0; functionIndex < code.functions.size(); ++functionIndex)
    {
        const auto& fn = code.functions[functionIndex];
        if (fn.id != functionIndex) throw BytecodeError("WBC function ids are not contiguous.");
        validateStringId(code, fn.name); validateStringId(code, fn.qualifiedName);
        validateStringId(code, fn.nameSpace); validateStringId(code, fn.className); validateStringId(code, fn.returnType);
        for (const auto id : fn.parameterNames) validateStringId(code, id);
        for (const auto id : fn.parameterTypes) validateStringId(code, id);
        if (!fn.isNative && (fn.startInstruction > code.instructions.size() ||
            fn.instructionCount > code.instructions.size() - fn.startInstruction))
            throw BytecodeError("Function range extends beyond the instruction section.");
    }
    for (const auto& constant : code.constants)
        if (constant.kind == ConstantKind::String || constant.kind == ConstantKind::Character)
            validateStringId(code, std::get<std::uint32_t>(constant.value));
    for (std::size_t instructionIndex = 0; instructionIndex < code.instructions.size(); ++instructionIndex)
    {
        const auto& instruction = code.instructions[instructionIndex];
        validateStringId(code, instruction.sourceFile);
        const auto operandCount = instruction.operands.size();
        const auto requireOperands = [&](const std::size_t expected)
        { if (operandCount != expected) throw BytecodeError("Invalid operand count for " + std::string(opcodeName(instruction.opcode)) + "."); };
        switch (instruction.opcode)
        {
        case Opcode::PushInt: case Opcode::PushFloat: case Opcode::PushDouble: case Opcode::PushBool:
        case Opcode::PushString: case Opcode::PushNull: case Opcode::PushChar:
        case Opcode::LoadLocal: case Opcode::StoreLocal: case Opcode::LoadGlobal: case Opcode::StoreGlobal:
        case Opcode::Jump: case Opcode::JumpIfFalse: case Opcode::JumpIfTrue: case Opcode::Return:
        case Opcode::NewObject:
            if(operandCount!=1&&operandCount!=2)throw BytecodeError("Invalid operand count for NEW_OBJECT.");
            if(operandCount==2&&(instruction.operands[1]<0||instruction.operands[1]>1))throw BytecodeError("Invalid object ownership mode.");
            if(operandCount==2&&instruction.operands[1]==1&&!code.mmEnabled)throw BytecodeError("Managed object allocation requires Mm bytecode mode.");
            break;
        case Opcode::NewArray: requireOperands(1); break;
        case Opcode::VectorComponent: requireOperands(1); break;
        case Opcode::Call: case Opcode::GetField: case Opcode::SetField: case Opcode::NewPointer: requireOperands(2); break;
        default: requireOperands(0); break;
        }
        if (instruction.opcode == Opcode::Call && (instruction.operands[0] < 0 ||
            static_cast<std::uint64_t>(instruction.operands[0]) >= code.functions.size() || instruction.operands[1] < 0))
            throw BytecodeError("Invalid function reference in WBC instruction.");
        if (instruction.opcode == Opcode::Call)
        {
            const auto& target=code.functions[static_cast<std::size_t>(instruction.operands[0])];
            const std::uint64_t expected=target.parameterCount+(target.hasReceiver?1U:0U);
            if(!target.variadic&&static_cast<std::uint64_t>(instruction.operands[1])!=expected)
                throw BytecodeError("CALL argument count does not match function metadata.");
            if(target.variadic&&static_cast<std::uint64_t>(instruction.operands[1])<target.parameterCount)
                throw BytecodeError("CALL supplies too few arguments.");
        }
        if (instruction.opcode == Opcode::NewObject && (instruction.operands[0] < 0 ||
            static_cast<std::uint64_t>(instruction.operands[0]) >= code.classes.size()))
            throw BytecodeError("Invalid class reference in WBC instruction.");
        if(instruction.opcode==Opcode::NewPointer)
        {
            const auto typeId=instruction.operands[0],mode=instruction.operands[1];
            if(typeId<0||static_cast<std::uint64_t>(typeId)>=code.stringTable.size()||(mode!=0&&mode!=1))
                throw BytecodeError("Invalid pointer allocation metadata.");
        }
        if ((instruction.opcode == Opcode::GetField || instruction.opcode == Opcode::SetField) &&
            (instruction.operands[0] < 0 || static_cast<std::uint64_t>(instruction.operands[0]) >= code.classes.size() ||
             instruction.operands[1] < 0 || static_cast<std::uint64_t>(instruction.operands[1]) >=
                 code.classes[static_cast<std::size_t>(instruction.operands[0])].fields.size()))
            throw BytecodeError("Invalid field reference in WBC instruction.");
        if (instruction.opcode == Opcode::NewArray && instruction.operands[0] < 0)
            throw BytecodeError("Invalid array length in WBC instruction.");
        if (instruction.opcode == Opcode::LoadGlobal || instruction.opcode == Opcode::StoreGlobal)
            if (instruction.operands[0] < 0 || static_cast<std::uint64_t>(instruction.operands[0]) >= code.globals.size())
                throw BytecodeError("Invalid global slot in WBC instruction.");
        const FunctionMetadata* owner = nullptr;
        for (const auto& fn : code.functions)
            if (!fn.isNative && instructionIndex >= fn.startInstruction &&
                instructionIndex < static_cast<std::size_t>(fn.startInstruction) + fn.instructionCount)
            { owner = &fn; break; }
        if ((instruction.opcode == Opcode::LoadLocal || instruction.opcode == Opcode::StoreLocal) &&
            (owner == nullptr || instruction.operands[0] < 0 ||
             static_cast<std::uint64_t>(instruction.operands[0]) >= owner->localCount))
            throw BytecodeError("Invalid local slot in WBC instruction.");
        const std::map<Opcode, ConstantKind> constantKinds = {
            {Opcode::PushInt,ConstantKind::Integer},{Opcode::PushFloat,ConstantKind::Float},
            {Opcode::PushDouble,ConstantKind::Double},{Opcode::PushBool,ConstantKind::Boolean},
            {Opcode::PushString,ConstantKind::String},{Opcode::PushNull,ConstantKind::Null},
            {Opcode::PushChar,ConstantKind::Character}};
        if (const auto expected = constantKinds.find(instruction.opcode); expected != constantKinds.end())
        {
            const auto index = instruction.operands.front();
            if (index < 0 || static_cast<std::uint64_t>(index) >= code.constants.size() ||
                code.constants[static_cast<std::size_t>(index)].kind != expected->second)
                throw BytecodeError("Invalid constant reference in WBC instruction.");
        }
        for (const auto operand : instruction.operands)
            if ((instruction.opcode == Opcode::Jump || instruction.opcode == Opcode::JumpIfFalse ||
                 instruction.opcode == Opcode::JumpIfTrue) &&
                (operand < 0 || static_cast<std::uint64_t>(operand) > code.instructions.size()))
                throw BytecodeError("Invalid jump target in WBC file.",
                                    {code.stringTable[instruction.sourceFile], instruction.line, instruction.column});
            else if ((instruction.opcode == Opcode::Jump || instruction.opcode == Opcode::JumpIfFalse ||
                      instruction.opcode == Opcode::JumpIfTrue) && owner != nullptr &&
                     (static_cast<std::uint64_t>(operand) < owner->startInstruction ||
                      static_cast<std::uint64_t>(operand) > static_cast<std::uint64_t>(owner->startInstruction) + owner->instructionCount))
                throw BytecodeError("Jump target leaves its function range.",
                                    {code.stringTable[instruction.sourceFile], instruction.line, instruction.column});
    }
    if (code.entryFunctionId != NoFunction && code.entryFunctionId >= code.functions.size())
        throw BytecodeError("Invalid entry function id in WBC file.");
    return code;
}

Bytecode BytecodeReader::readFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw BytecodeError("Could not read WBC file: " + path.string());
    return read(input);
}
} // namespace wobble
