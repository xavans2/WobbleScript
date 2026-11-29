#include "Parser.hpp"

#include <initializer_list>
#include <utility>

namespace wobble
{
ParserError::ParserError(std::string description, SourceLocation location)
    : std::runtime_error(formatMessage(description, location)),
      description_(std::move(description)), location_(std::move(location))
{
}

std::string ParserError::formatMessage(const std::string& description,
                                       const SourceLocation& location)
{
    std::string message = "Parser Error:\n" + description;
    if (!location.filename.empty())
    {
        message += "\n\nFile: " + location.filename;
    }
    message += "\nLine: " + std::to_string(location.line);
    message += "\nColumn: " + std::to_string(location.column);
    return message;
}

Parser::Parser(std::vector<Token> tokens) : tokens_(std::move(tokens))
{
    if (tokens_.empty())
    {
        tokens_.push_back(Token{TokenType::Eof, "", "", 1, 1});
    }
    else if (tokens_.back().type != TokenType::Eof)
    {
        const Token& last = tokens_.back();
        tokens_.push_back(Token{TokenType::Eof, "", last.filename, last.line, last.column});
    }
}

ParseResult Parser::parse()
{
    auto program = std::make_unique<Program>(locationOf(current()));
    while (!atEnd())
    {
        const std::size_t before = currentIndex_;
        try
        {
            program->declarations.push_back(parseDeclaration());
        }
        catch (const ParserError& errorValue)
        {
            errors_.push_back(errorValue);
            synchronize(false);
        }
        if (currentIndex_ == before && !atEnd())
        {
            static_cast<void>(advance());
        }
    }
    return ParseResult{std::move(program), std::move(errors_)};
}

const Token& Parser::current() const
{
    return tokens_[currentIndex_ < tokens_.size() ? currentIndex_ : tokens_.size() - 1];
}

const Token& Parser::previous() const
{
    return tokens_[currentIndex_ == 0 ? 0 : currentIndex_ - 1];
}

const Token& Parser::advance()
{
    if (!atEnd())
    {
        ++currentIndex_;
    }
    return previous();
}

bool Parser::atEnd() const
{
    return current().type == TokenType::Eof;
}

bool Parser::check(const TokenType type) const
{
    return current().type == type;
}

bool Parser::match(const TokenType type)
{
    if (!check(type))
    {
        return false;
    }
    static_cast<void>(advance());
    return true;
}

const Token& Parser::consume(const TokenType type, const std::string& message)
{
    if (check(type))
    {
        return advance();
    }
    throw error(current(), message);
}

SourceLocation Parser::locationOf(const Token& token) const
{
    return SourceLocation{token.filename, token.line, token.column};
}

ParserError Parser::error(const Token& token, const std::string& message) const
{
    return ParserError(message, locationOf(token));
}

bool Parser::isTypeToken(const TokenType type, const bool allowVoid) const noexcept
{
    return type == TokenType::Int || type == TokenType::FloatType ||
           type == TokenType::Double || type == TokenType::Bool ||
           type == TokenType::StringType || type == TokenType::CharType ||
           (allowVoid && type == TokenType::Void);
}

bool Parser::isTypedDeclarationStart() const noexcept
{
    if (isTypeToken(current().type, true))
    {
        return true;
    }
    if (!check(TokenType::Identifier))
    {
        return false;
    }

    std::size_t index=currentIndex_+1;
    while(index+1<tokens_.size()&&tokens_[index].type==TokenType::Dot&&tokens_[index+1].type==TokenType::Identifier)index+=2;
    if(index<tokens_.size()&&tokens_[index].type==TokenType::LeftBracket&&index+1<tokens_.size()&&tokens_[index+1].type==TokenType::RightBracket)index+=2;
    while(index<tokens_.size()&&tokens_[index].type==TokenType::Multiply)++index;
    return index<tokens_.size()&&tokens_[index].type==TokenType::Identifier;
}

bool Parser::isDeclarationStart() const noexcept
{
    return current().type == TokenType::Using || current().type == TokenType::Import || current().type == TokenType::Namespace || current().type == TokenType::Class ||
           current().type == TokenType::Func || current().type == TokenType::Const ||
           isTypedDeclarationStart();
}

bool Parser::isStatementStart() const noexcept
{
    switch (current().type)
    {
    case TokenType::LeftBrace:
    case TokenType::If:
    case TokenType::While:
    case TokenType::For:
    case TokenType::Return:
    case TokenType::Break:
    case TokenType::Continue:
    case TokenType::Identifier:
    case TokenType::Integer:
    case TokenType::FloatLiteral:
    case TokenType::StringLiteral:
    case TokenType::CharLiteral:
    case TokenType::True:
    case TokenType::False:
    case TokenType::New:
    case TokenType::Delete:
    case TokenType::LeftParen:
    case TokenType::Not:
    case TokenType::Minus:
    case TokenType::Plus:
    case TokenType::Increment:
    case TokenType::Decrement:
    case TokenType::Multiply:
        return true;
    default:
        return isDeclarationStart();
    }
}

void Parser::synchronize(const bool stopAtRightBrace)
{
    if (atEnd())
    {
        return;
    }
    if (check(TokenType::RightBrace))
    {
        if (!stopAtRightBrace)
        {
            static_cast<void>(advance());
        }
        return;
    }

    while (!atEnd())
    {
        if (check(TokenType::Semicolon))
        {
            static_cast<void>(advance());
            return;
        }
        if (previous().type == TokenType::Semicolon)
        {
            return;
        }
        if (check(TokenType::RightBrace))
        {
            if (!stopAtRightBrace)
            {
                static_cast<void>(advance());
            }
            return;
        }
        if (isStatementStart())
        {
            return;
        }
        static_cast<void>(advance());
    }
}

std::unique_ptr<Declaration> Parser::parseDeclaration(const AccessModifier access)
{
    const std::string documentation = takeDocumentation();
    AccessModifier declarationAccess=access;
    if(match(TokenType::Public))declarationAccess=AccessModifier::Public;
    else if(match(TokenType::Private))declarationAccess=AccessModifier::Private;
    if (match(TokenType::Using)) { auto node=parseUsing(); node->documentation=documentation; return node; }
    if (match(TokenType::Import)) { auto node=parseImport(); node->documentation=documentation; return node; }
    std::unique_ptr<Declaration> result;
    if (match(TokenType::Namespace))
    {
        result = parseNamespace();
    }
    else if (match(TokenType::Class))
    {
        result = parseClass(declarationAccess);
    }
    else
    {
        const bool isConstant = match(TokenType::Const);
        if (match(TokenType::Func))
        {
            std::string returnType = "void";
            if (isTypedDeclarationStart()) returnType = parseType(true);
            const Token& name = consume(TokenType::Identifier, "Expected a function name after 'func'.");
            if (isConstant) throw error(name, "A function cannot be declared with 'const'.");
            result = parseFunction(std::move(returnType), name, declarationAccess);
        }
        else
        {
            if (!isTypedDeclarationStart())
            {
                const std::string value = current().value.empty() ? "end of file" : current().value;
                throw error(current(), "Unexpected token '" + value + "'.");
            }
            result = parseTypedDeclaration(declarationAccess, true, isConstant);
        }
    }
    if (result) result->documentation = documentation;
    return result;
}

std::string Parser::takeDocumentation()
{
    std::string result;
    while (match(TokenType::DocumentationComment))
    {
        if (!result.empty()) result += '\n';
        result += previous().value;
    }
    return result;
}

std::unique_ptr<UsingDeclaration> Parser::parseUsing()
{
    const Token token=previous();
    const Token& first=consume(TokenType::Identifier,"Expected a namespace name after 'using'.");
    auto declaration=std::make_unique<UsingDeclaration>(locationOf(token));declaration->name=first.value;
    while(match(TokenType::Dot)){const Token& part=consume(TokenType::Identifier,"Expected namespace name after '.'.");declaration->name+='.'+part.value;}
    consumeSemicolon("Expected ';' after using directive.");return declaration;
}

std::unique_ptr<ImportDeclaration> Parser::parseImport()
{
    const Token token=previous();
    const Token& first=consume(TokenType::Identifier,"Expected a module or symbol name after 'import'.");
    auto declaration=std::make_unique<ImportDeclaration>(locationOf(token));
    declaration->path=first.value;
    while(match(TokenType::Dot))
    {
        const Token& part=consume(TokenType::Identifier,"Expected a name after '.'.");
        declaration->path+='.'+part.value;
    }
    if(match(TokenType::As))
    {
        const Token& alias=consume(TokenType::Identifier,"Expected an alias after 'as'.");
        declaration->alias=ImportAlias{alias.value};
    }
    consumeSemicolon("Expected ';' after import declaration.");
    return declaration;
}

std::unique_ptr<NamespaceDeclaration> Parser::parseNamespace()
{
    const Token& namespaceToken = previous();
    const Token& firstName = consume(TokenType::Identifier,
                                     "Expected a namespace name after 'namespace'.");
    auto declaration = std::make_unique<NamespaceDeclaration>(locationOf(namespaceToken));
    declaration->name = firstName.value;
    while (match(TokenType::Dot))
    {
        const Token& part = consume(TokenType::Identifier,
                                    "Expected a namespace name after '.'.");
        declaration->name += "." + part.value;
    }
    consume(TokenType::LeftBrace, "Expected '{' after namespace name.");

    while (!check(TokenType::RightBrace) && !atEnd())
    {
        const std::size_t before = currentIndex_;
        try
        {
            declaration->declarations.push_back(parseDeclaration());
        }
        catch (const ParserError& errorValue)
        {
            errors_.push_back(errorValue);
            synchronize(true);
        }
        if (currentIndex_ == before && !check(TokenType::RightBrace) && !atEnd())
        {
            static_cast<void>(advance());
        }
    }
    consume(TokenType::RightBrace, "Expected '}' to close namespace.");
    return declaration;
}

std::unique_ptr<ClassDeclaration> Parser::parseClass(const AccessModifier access)
{
    const Token& classToken = previous();
    const Token& name = consume(TokenType::Identifier,
                                "Expected a class name after 'class'.");
    auto declaration = std::make_unique<ClassDeclaration>(locationOf(classToken));
    declaration->name = name.value;
    declaration->access = access;
    consume(TokenType::LeftBrace, "Expected '{' after class name.");

    while (!check(TokenType::RightBrace) && !atEnd())
    {
        const std::size_t before = currentIndex_;
        try
        {
            AccessModifier access = AccessModifier::Private;
            if (match(TokenType::Public))
            {
                access = AccessModifier::Public;
            }
            else if (match(TokenType::Private))
            {
                access = AccessModifier::Private;
            }

            auto member = parseDeclaration(access);
            if (auto* field = dynamic_cast<VariableDeclaration*>(member.get()))
            {
                member.release();
                declaration->fields.emplace_back(field);
            }
            else if (auto* method = dynamic_cast<FunctionDeclaration*>(member.get()))
            {
                member.release();
                declaration->methods.emplace_back(method);
            }
            else
            {
                throw error(previous(), "Only fields and methods are allowed in a class.");
            }
        }
        catch (const ParserError& errorValue)
        {
            errors_.push_back(errorValue);
            synchronize(true);
        }
        if (currentIndex_ == before && !check(TokenType::RightBrace) && !atEnd())
        {
            static_cast<void>(advance());
        }
    }
    consume(TokenType::RightBrace, "Expected '}' to close class.");
    return declaration;
}

std::unique_ptr<Declaration> Parser::parseTypedDeclaration(
    const AccessModifier access, const bool allowVoid, const bool isConstant)
{
    std::string type = parseType(allowVoid);
    const Token& name = consume(TokenType::Identifier, "Expected a name after type.");
    if (check(TokenType::LeftParen))
    {
        if (isConstant)
        {
            throw error(name, "A function cannot be declared with 'const'.");
        }
        return parseFunction(std::move(type), name, access);
    }
    if (type == "void" || type == "void[]")
    {
        throw error(name, "A variable cannot have type 'void'.");
    }
    return parseVariable(std::move(type), name, isConstant, access);
}

std::unique_ptr<FunctionDeclaration> Parser::parseFunction(
    std::string returnType, const Token& name, const AccessModifier access)
{
    auto function = std::make_unique<FunctionDeclaration>(locationOf(name));
    function->returnType = std::move(returnType);
    function->name = name.value;
    function->access = access;
    consume(TokenType::LeftParen, "Expected '(' after function name.");
    function->parameters = parseParameters();
    consume(TokenType::RightParen, "Expected ')' after function parameters.");
    if (!check(TokenType::LeftBrace))
    {
        throw error(current(), "Expected a function body.");
    }
    function->body = parseBlock();
    return function;
}

std::unique_ptr<VariableDeclaration> Parser::parseVariable(
    std::string type, const Token& name, const bool isConstant,
    const AccessModifier access, const bool consumeTerminator)
{
    auto variable = std::make_unique<VariableDeclaration>(locationOf(name));
    variable->type = std::move(type);
    variable->name = name.value;
    variable->isConstant = isConstant;
    variable->access = access;

    if (match(TokenType::Assign))
    {
        if (check(TokenType::LeftBrace))
        {
            variable->initializer = parseArrayInitializer();
        }
        else
        {
            variable->initializer = parseExpression();
        }
    }
    if (consumeTerminator)
    {
        consumeSemicolon("Expected ';' after variable declaration.");
    }
    return variable;
}

std::string Parser::parseType(const bool allowVoid)
{
    if (!isTypeToken(current().type, allowVoid) && !check(TokenType::Identifier))
    {
        throw error(current(), "Expected a type name.");
    }
    const Token typeToken = advance();
    std::string type = typeToken.value;
    while(match(TokenType::Dot))
    {
        const Token& part=consume(TokenType::Identifier,"Expected type name after '.'.");
        type+='.'+part.value;
    }
    if (check(TokenType::LeftBracket) && currentIndex_ + 1 < tokens_.size() &&
        tokens_[currentIndex_ + 1].type == TokenType::RightBracket)
    {
        static_cast<void>(advance());
        consume(TokenType::RightBracket, "Expected ']' after '[' in array type.");
        type += "[]";
    }
    while(match(TokenType::Multiply))type+='*';
    return type;
}

std::vector<Parameter> Parser::parseParameters()
{
    std::vector<Parameter> parameters;
    if (check(TokenType::RightParen))
    {
        return parameters;
    }
    do
    {
        const std::string type = parseType(false);
        const Token& name = consume(TokenType::Identifier, "Expected a parameter name.");
        parameters.push_back(Parameter{locationOf(name), type, name.value});
    } while (match(TokenType::Comma));
    return parameters;
}

std::unique_ptr<Statement> Parser::parseStatement()
{
    if (check(TokenType::LeftBrace))
    {
        return parseBlock();
    }
    if (match(TokenType::If))
    {
        return parseIfStatement();
    }
    if (match(TokenType::While))
    {
        return parseWhileStatement();
    }
    if (match(TokenType::For))
    {
        return parseForStatement();
    }
    if (match(TokenType::Return))
    {
        return parseReturnStatement();
    }
    if(match(TokenType::Delete))return parseDeleteStatement();
    if(check(TokenType::Identifier)&&current().value=="Wm"&&currentIndex_+4<tokens_.size()&&
       tokens_[currentIndex_+1].type==TokenType::Dot&&tokens_[currentIndex_+2].type==TokenType::Identifier&&
       tokens_[currentIndex_+2].value=="OnQuit"&&tokens_[currentIndex_+3].type==TokenType::LeftParen&&
       tokens_[currentIndex_+4].type==TokenType::RightParen)
        return parseWmOnQuitStatement();
    if (match(TokenType::Break))
    {
        const Token token = previous();
        consumeSemicolon("Expected ';' after 'break'.");
        return std::make_unique<BreakStatement>(locationOf(token));
    }
    if (match(TokenType::Continue))
    {
        const Token token = previous();
        consumeSemicolon("Expected ';' after 'continue'.");
        return std::make_unique<ContinueStatement>(locationOf(token));
    }

    const bool isConstant = match(TokenType::Const);
    if (isTypedDeclarationStart())
    {
        auto declaration = parseTypedDeclaration(AccessModifier::Default, false, isConstant);
        return std::unique_ptr<Statement>(std::move(declaration));
    }
    if (isConstant)
    {
        throw error(current(), "Expected a type after 'const'.");
    }

    const Token start = current();
    auto statement = std::make_unique<ExpressionStatement>(locationOf(start));
    statement->expression = parseExpression();
    consumeSemicolon("Expected ';' after expression.");
    return statement;
}

std::unique_ptr<Statement> Parser::parseWmOnQuitStatement()
{
    const Token start=advance();
    consume(TokenType::Dot,"Expected '.' after Wm.");
    consume(TokenType::Identifier,"Expected OnQuit after Wm.");
    consume(TokenType::LeftParen,"Expected '(' after Wm.OnQuit.");
    consume(TokenType::RightParen,"Wm.OnQuit takes no arguments.");
    if(!check(TokenType::LeftBrace))throw error(current(),"Expected a '{ ... }' event block after Wm.OnQuit().");
    auto statement=std::make_unique<WmOnQuitStatement>(locationOf(start));
    statement->body=parseBlock();
    return statement;
}

std::unique_ptr<Statement> Parser::parseDeleteStatement()
{
    const Token token=previous();auto statement=std::make_unique<DeleteStatement>(locationOf(token));
    statement->target=parseExpression();consumeSemicolon("Expected ';' after delete expression.");return statement;
}

std::unique_ptr<BlockStatement> Parser::parseBlock()
{
    const Token& openingBrace = consume(TokenType::LeftBrace, "Expected '{' to start block.");
    auto block = std::make_unique<BlockStatement>(locationOf(openingBrace));
    while (!check(TokenType::RightBrace) && !atEnd())
    {
        const std::size_t before = currentIndex_;
        try
        {
            block->statements.push_back(parseStatement());
        }
        catch (const ParserError& errorValue)
        {
            errors_.push_back(errorValue);
            synchronize(true);
        }
        if (currentIndex_ == before && !check(TokenType::RightBrace) && !atEnd())
        {
            static_cast<void>(advance());
        }
    }
    consume(TokenType::RightBrace, "Expected '}' to close block.");
    return block;
}

std::unique_ptr<Statement> Parser::parseIfStatement()
{
    const Token keyword = previous();
    consume(TokenType::LeftParen, "Expected '(' after 'if'.");
    auto statement = std::make_unique<IfStatement>(locationOf(keyword));
    statement->condition = parseExpression();
    consume(TokenType::RightParen, "Expected ')' after if condition.");
    statement->thenBranch = parseStatement();
    if (match(TokenType::Else))
    {
        statement->elseBranch = parseStatement();
    }
    return statement;
}

std::unique_ptr<Statement> Parser::parseWhileStatement()
{
    const Token keyword = previous();
    consume(TokenType::LeftParen, "Expected '(' after 'while'.");
    auto statement = std::make_unique<WhileStatement>(locationOf(keyword));
    statement->condition = parseExpression();
    consume(TokenType::RightParen, "Expected ')' after while condition.");
    statement->body = parseStatement();
    return statement;
}

std::unique_ptr<Statement> Parser::parseForStatement()
{
    const Token keyword = previous();
    consume(TokenType::LeftParen, "Expected '(' after 'for'.");
    auto statement = std::make_unique<ForStatement>(locationOf(keyword));

    if (match(TokenType::Semicolon))
    {
        statement->initializer.reset();
    }
    else
    {
        const bool isConstant = match(TokenType::Const);
        if (isTypedDeclarationStart())
        {
            std::string type = parseType(false);
            const Token& name = consume(TokenType::Identifier,
                                        "Expected a variable name in for initializer.");
            statement->initializer = parseVariable(std::move(type), name, isConstant,
                                                   AccessModifier::Default, true);
        }
        else
        {
            if (isConstant)
            {
                throw error(current(), "Expected a type after 'const'.");
            }
            const Token start = current();
            auto initializer = std::make_unique<ExpressionStatement>(locationOf(start));
            initializer->expression = parseExpression();
            consumeSemicolon("Expected ';' after for initializer.");
            statement->initializer = std::move(initializer);
        }
    }

    if (!check(TokenType::Semicolon))
    {
        statement->condition = parseExpression();
    }
    consumeSemicolon("Expected ';' after for condition.");
    if (!check(TokenType::RightParen))
    {
        statement->increment = parseExpression();
    }
    consume(TokenType::RightParen, "Expected ')' after for clauses.");
    statement->body = parseStatement();
    return statement;
}

std::unique_ptr<Statement> Parser::parseReturnStatement()
{
    const Token keyword = previous();
    auto statement = std::make_unique<ReturnStatement>(locationOf(keyword));
    if (!check(TokenType::Semicolon))
    {
        statement->value = parseExpression();
    }
    consumeSemicolon("Expected ';' after return statement.");
    return statement;
}

std::unique_ptr<Expression> Parser::parseArrayInitializer()
{
    const Token& openingBrace = consume(TokenType::LeftBrace,
                                        "Expected '{' to start array initializer.");
    auto initializer = std::make_unique<ArrayInitializerExpression>(locationOf(openingBrace));
    if (!check(TokenType::RightBrace))
    {
        do
        {
            initializer->elements.push_back(parseExpression());
        } while (match(TokenType::Comma) && !check(TokenType::RightBrace));
    }
    consume(TokenType::RightBrace, "Expected '}' to close array initializer.");
    return initializer;
}

void Parser::consumeSemicolon(const std::string& description)
{
    static_cast<void>(consume(TokenType::Semicolon, description));
}

std::unique_ptr<Expression> Parser::parseExpression()
{
    return parseAssignment();
}

std::unique_ptr<Expression> Parser::parseAssignment()
{
    auto target = parseLogicalOr();
    if (match(TokenType::Assign) || match(TokenType::PlusAssign) ||
        match(TokenType::MinusAssign) || match(TokenType::MultiplyAssign) ||
        match(TokenType::DivideAssign))
    {
        const Token op = previous();
        const SourceLocation location = target->location;
        auto assignment = std::make_unique<AssignmentExpression>(location);
        assignment->target = std::move(target);
        assignment->op = op.value;
        assignment->value = parseAssignment();
        return assignment;
    }
    return target;
}

std::unique_ptr<Expression> Parser::makeBinary(
    std::unique_ptr<Expression> left, const Token& op,
    std::unique_ptr<Expression> right)
{
    const SourceLocation location = left->location;
    auto expression = std::make_unique<BinaryExpression>(location);
    expression->left = std::move(left);
    expression->op = op.value;
    expression->right = std::move(right);
    return expression;
}

std::unique_ptr<Expression> Parser::parseLogicalOr()
{
    auto expression = parseLogicalAnd();
    while (match(TokenType::Or))
    {
        const Token op = previous();
        expression = makeBinary(std::move(expression), op, parseLogicalAnd());
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parseLogicalAnd()
{
    auto expression = parseEquality();
    while (match(TokenType::And))
    {
        const Token op = previous();
        expression = makeBinary(std::move(expression), op, parseEquality());
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parseEquality()
{
    auto expression = parseComparison();
    while (match(TokenType::Equal) || match(TokenType::NotEqual))
    {
        const Token op = previous();
        expression = makeBinary(std::move(expression), op, parseComparison());
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parseComparison()
{
    auto expression = parseTerm();
    while (match(TokenType::Greater) || match(TokenType::GreaterEqual) ||
           match(TokenType::Less) || match(TokenType::LessEqual))
    {
        const Token op = previous();
        expression = makeBinary(std::move(expression), op, parseTerm());
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parseTerm()
{
    auto expression = parseFactor();
    while (match(TokenType::Plus) || match(TokenType::Minus))
    {
        const Token op = previous();
        expression = makeBinary(std::move(expression), op, parseFactor());
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parseFactor()
{
    auto expression = parseUnary();
    while (match(TokenType::Multiply) || match(TokenType::Divide) ||
           match(TokenType::Modulo))
    {
        const Token op = previous();
        expression = makeBinary(std::move(expression), op, parseUnary());
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parseUnary()
{
    if (match(TokenType::Not) || match(TokenType::Minus) || match(TokenType::Plus) ||
        match(TokenType::Increment) || match(TokenType::Decrement) || match(TokenType::Multiply))
    {
        const Token op = previous();
        auto expression = std::make_unique<UnaryExpression>(locationOf(op));
        expression->op = op.value;
        expression->operand = parseUnary();
        return expression;
    }
    return parsePostfix();
}

std::unique_ptr<Expression> Parser::parsePostfix()
{
    auto expression = parsePrimary();
    while (true)
    {
        if (match(TokenType::LeftParen))
        {
            const SourceLocation location = expression->location;
            auto call = std::make_unique<FunctionCallExpression>(location);
            call->callee = std::move(expression);
            call->arguments = parseArguments();
            consume(TokenType::RightParen, "Expected ')' after function arguments.");
            expression = std::move(call);
        }
        else if (match(TokenType::Dot))
        {
            const Token& member = consume(TokenType::Identifier,
                                          "Expected a member name after '.'.");
            const SourceLocation location = expression->location;
            auto access = std::make_unique<MemberAccessExpression>(location);
            access->object = std::move(expression);
            access->member = member.value;
            if(member.value=="Mode"&&match(TokenType::Less))
            {
                const Token& mode=consume(TokenType::Identifier,"Expected Fullscreen, Borderless, or Windowed after Mode<.");
                consume(TokenType::Greater,"Expected '>' after window mode.");
                consume(TokenType::LeftParen,"Expected '(' after window mode.");
                consume(TokenType::RightParen,"Expected ')' after window mode.");
                auto call=std::make_unique<FunctionCallExpression>(location);call->callee=std::move(access);call->genericArgument=mode.value;expression=std::move(call);
            }
            else expression = std::move(access);
        }
        else if(match(TokenType::Arrow))
        {
            const Token& member=consume(TokenType::Identifier,"Expected a member name after '->'.");
            const SourceLocation location=expression->location;auto access=std::make_unique<MemberAccessExpression>(location);
            access->object=std::move(expression);access->member=member.value;access->throughPointer=true;expression=std::move(access);
        }
        else if (match(TokenType::LeftBracket))
        {
            const SourceLocation location = expression->location;
            auto access = std::make_unique<ArrayAccessExpression>(location);
            access->array = std::move(expression);
            access->index = parseExpression();
            consume(TokenType::RightBracket, "Expected ']' after array index.");
            expression = std::move(access);
        }
        else if (match(TokenType::Increment) || match(TokenType::Decrement))
        {
            const Token op = previous();
            const SourceLocation location = expression->location;
            auto unary = std::make_unique<UnaryExpression>(location);
            unary->op = op.value;
            unary->operand = std::move(expression);
            unary->isPostfix = true;
            expression = std::move(unary);
        }
        else
        {
            break;
        }
    }
    return expression;
}

std::unique_ptr<Expression> Parser::parsePrimary()
{
    if (match(TokenType::Integer) || match(TokenType::FloatLiteral) ||
        match(TokenType::StringLiteral) || match(TokenType::CharLiteral) ||
        match(TokenType::True) || match(TokenType::False))
    {
        const Token token = previous();
        auto literal = std::make_unique<LiteralExpression>(locationOf(token));
        literal->literalType = token.type;
        literal->value = token.value;
        return literal;
    }
    if (match(TokenType::Identifier))
    {
        const Token token = previous();
        auto identifier = std::make_unique<IdentifierExpression>(locationOf(token));
        identifier->name = token.value;
        return identifier;
    }
    if (match(TokenType::New))
    {
        const Token keyword = previous();
        const std::string type=parseType(false);
        auto expression = std::make_unique<NewExpression>(locationOf(keyword));
        expression->typeName=type;
        if(match(TokenType::LeftBracket))
        {expression->pointerAllocation=true;expression->arraySize=parseExpression();consume(TokenType::RightBracket,"Expected ']' after allocation size.");}
        else if(match(TokenType::LeftParen))
        {expression->arguments=parseArguments();consume(TokenType::RightParen,"Expected ')' after constructor arguments.");}
        else expression->pointerAllocation=true;
        return expression;
    }
    if (match(TokenType::LeftParen))
    {
        auto expression = parseExpression();
        consume(TokenType::RightParen, "Expected ')' after expression.");
        return expression;
    }
    if (check(TokenType::Eof))
    {
        throw error(current(), "Unexpected end of file while parsing expression.");
    }
    const std::string value = current().value.empty() ? "<token>" : current().value;
    throw error(current(), "Unexpected token '" + value + "'.");
}

std::vector<std::unique_ptr<Expression>> Parser::parseArguments()
{
    std::vector<std::unique_ptr<Expression>> arguments;
    if (check(TokenType::RightParen))
    {
        return arguments;
    }
    do
    {
        arguments.push_back(parseExpression());
    } while (match(TokenType::Comma));
    return arguments;
}
} // namespace wobble
