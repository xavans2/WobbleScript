#include "ExpressionEvaluator.hpp"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string>
#include <variant>

namespace wobble
{
namespace
{
enum class TokenKind { End, Identifier, Number, String, LeftParen, RightParen, LeftBracket,
    RightBracket, Dot, Plus, Minus, Star, Slash, Percent, Bang, EqualEqual, BangEqual,
    Less, LessEqual, Greater, GreaterEqual, AndAnd, OrOr };
struct Token { TokenKind kind=TokenKind::End; std::string text; };

class Parser final
{
public:
    Parser(std::string_view source,ExpressionEvaluator::IdentifierReader identifier,
        ExpressionEvaluator::MemberReader member,ExpressionEvaluator::IndexReader index)
        : source_(source),readIdentifier_(std::move(identifier)),readMember_(std::move(member)),readIndex_(std::move(index))
    { advance(); }

    RuntimeValue parse()
    {
        auto value=parseOr();
        if(token_.kind!=TokenKind::End)throw std::runtime_error("Unexpected token in debugger expression: '"+token_.text+"'.");
        return value;
    }

private:
    void advance()
    {
        while(position_<source_.size()&&(source_[position_]==' '||source_[position_]=='\t'||source_[position_]=='\r'||source_[position_]=='\n'))++position_;
        token_={};if(position_>=source_.size())return;
        const char c=source_[position_];
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_')
        {const auto begin=position_++;while(position_<source_.size()){const char v=source_[position_];if((v>='a'&&v<='z')||(v>='A'&&v<='Z')||(v>='0'&&v<='9')||v=='_')++position_;else break;}token_={TokenKind::Identifier,std::string(source_.substr(begin,position_-begin))};return;}
        if((c>='0'&&c<='9')||(c=='.'&&position_+1<source_.size()&&source_[position_+1]>='0'&&source_[position_+1]<='9'))
        {const auto begin=position_++;while(position_<source_.size()){const char v=source_[position_];if((v>='0'&&v<='9')||v=='.'||v=='e'||v=='E'||v=='+'||v=='-'){if((v=='+'||v=='-')&&source_[position_-1]!='e'&&source_[position_-1]!='E')break;++position_;}else break;}token_={TokenKind::Number,std::string(source_.substr(begin,position_-begin))};return;}
        if(c=='"')
        {++position_;std::string value;bool closed=false;while(position_<source_.size()){char v=source_[position_++];if(v=='"'){closed=true;break;}if(v=='\\'&&position_<source_.size()){v=source_[position_++];if(v=='n')v='\n';else if(v=='t')v='\t';else if(v=='r')v='\r';}value+=v;}if(!closed)throw std::runtime_error("Unterminated string in debugger expression.");token_={TokenKind::String,std::move(value)};return;}
        ++position_;
        const auto pair=[&](const char expected,const TokenKind two,const TokenKind one){if(position_<source_.size()&&source_[position_]==expected){++position_;token_.kind=two;}else token_.kind=one;};
        switch(c)
        {
        case '(':token_.kind=TokenKind::LeftParen;break;case ')':token_.kind=TokenKind::RightParen;break;
        case '[':token_.kind=TokenKind::LeftBracket;break;case ']':token_.kind=TokenKind::RightBracket;break;
        case '.':token_.kind=TokenKind::Dot;break;case '+':token_.kind=TokenKind::Plus;break;
        case '-':token_.kind=TokenKind::Minus;break;case '*':token_.kind=TokenKind::Star;break;
        case '/':token_.kind=TokenKind::Slash;break;case '%':token_.kind=TokenKind::Percent;break;
        case '!':pair('=',TokenKind::BangEqual,TokenKind::Bang);break;
        case '=':if(position_<source_.size()&&source_[position_]=='='){++position_;token_.kind=TokenKind::EqualEqual;}else throw std::runtime_error("Assignment is not allowed in debugger expressions.");break;
        case '<':pair('=',TokenKind::LessEqual,TokenKind::Less);break;case '>':pair('=',TokenKind::GreaterEqual,TokenKind::Greater);break;
        case '&':if(position_<source_.size()&&source_[position_]=='&'){++position_;token_.kind=TokenKind::AndAnd;}else throw std::runtime_error("Unsupported '&' operator.");break;
        case '|':if(position_<source_.size()&&source_[position_]=='|'){++position_;token_.kind=TokenKind::OrOr;}else throw std::runtime_error("Unsupported '|' operator.");break;
        default:throw std::runtime_error("Unsupported character in debugger expression.");
        }
        token_.text=std::string(1,c);
    }

    bool match(const TokenKind kind){if(token_.kind!=kind)return false;advance();return true;}
    void require(const TokenKind kind,const char* message){if(!match(kind))throw std::runtime_error(message);}
    RuntimeValue parseOr(){auto left=parseAnd();while(match(TokenKind::OrOr)){auto right=parseAnd();left=RuntimeValue(truth(left)||truth(right));}return left;}
    RuntimeValue parseAnd(){auto left=parseEquality();while(match(TokenKind::AndAnd)){auto right=parseEquality();left=RuntimeValue(truth(left)&&truth(right));}return left;}
    RuntimeValue parseEquality(){auto left=parseComparison();while(token_.kind==TokenKind::EqualEqual||token_.kind==TokenKind::BangEqual){auto op=token_.kind;advance();auto right=parseComparison();bool same=false;if(left.isNumber()&&right.isNumber())same=numeric(left)==numeric(right);else if(left.storage().index()==right.storage().index())same=left.storage()==right.storage();left=RuntimeValue(op==TokenKind::EqualEqual?same:!same);}return left;}
    RuntimeValue parseComparison(){auto left=parseTerm();while(token_.kind==TokenKind::Less||token_.kind==TokenKind::LessEqual||token_.kind==TokenKind::Greater||token_.kind==TokenKind::GreaterEqual){auto op=token_.kind;advance();auto right=parseTerm();bool result=false;if(left.isNumber()&&right.isNumber()){const auto a=numeric(left),b=numeric(right);result=op==TokenKind::Less?a<b:op==TokenKind::LessEqual?a<=b:op==TokenKind::Greater?a>b:a>=b;}else if(left.isString()&&right.isString()){const auto& a=std::get<std::string>(left.storage());const auto& b=std::get<std::string>(right.storage());result=op==TokenKind::Less?a<b:op==TokenKind::LessEqual?a<=b:op==TokenKind::Greater?a>b:a>=b;}else throw std::runtime_error("Debugger comparisons need values of matching numeric or string types.");left=RuntimeValue(result);}return left;}
    RuntimeValue parseTerm(){auto left=parseFactor();while(token_.kind==TokenKind::Plus||token_.kind==TokenKind::Minus){auto op=token_.kind;advance();auto right=parseFactor();if(op==TokenKind::Plus&&left.isString()&&right.isString()){left=RuntimeValue(std::get<std::string>(left.storage())+std::get<std::string>(right.storage()));continue;}if(!left.isNumber()||!right.isNumber())throw std::runtime_error("Debugger arithmetic requires numeric values.");left=numberResult(op==TokenKind::Plus?numeric(left)+numeric(right):numeric(left)-numeric(right),left,right);}return left;}
    RuntimeValue parseFactor(){auto left=parseUnary();while(token_.kind==TokenKind::Star||token_.kind==TokenKind::Slash||token_.kind==TokenKind::Percent){auto op=token_.kind;advance();auto right=parseUnary();if(!left.isNumber()||!right.isNumber())throw std::runtime_error("Debugger arithmetic requires numeric values.");const auto a=numeric(left),b=numeric(right);if((op==TokenKind::Slash||op==TokenKind::Percent)&&b==0)throw std::runtime_error("Division by zero in debugger expression.");if(op==TokenKind::Percent){const auto ai=integer(left),bi=integer(right);left=RuntimeValue(ai==std::numeric_limits<std::int64_t>::min()&&bi==-1?0:ai%bi);}else left=numberResult(op==TokenKind::Star?a*b:a/b,left,right);}return left;}
    RuntimeValue parseUnary(){if(match(TokenKind::Bang))return RuntimeValue(!truth(parseUnary()));if(match(TokenKind::Minus)){auto value=parseUnary();if(!value.isNumber())throw std::runtime_error("Unary '-' requires a number.");if(const auto* integerValue=std::get_if<std::int64_t>(&value.storage())){if(*integerValue==std::numeric_limits<std::int64_t>::min())throw std::runtime_error("Integer overflow in debugger expression.");return RuntimeValue(-*integerValue);}return RuntimeValue(static_cast<double>(-numeric(value)));}if(match(TokenKind::Plus)){auto value=parseUnary();if(!value.isNumber())throw std::runtime_error("Unary '+' requires a number.");return value;}return parsePostfix();}
    RuntimeValue parsePostfix(){auto value=parsePrimary();for(;;){if(match(TokenKind::Dot)){if(token_.kind!=TokenKind::Identifier)throw std::runtime_error("Expected member name after '.'.");auto name=token_.text;advance();value=readMember_(value,name);}else if(match(TokenKind::LeftBracket)){auto index=parseOr();require(TokenKind::RightBracket,"Expected ']' in debugger expression.");value=readIndex_(value,index);}else break;}return value;}
    RuntimeValue parsePrimary(){if(match(TokenKind::LeftParen)){auto value=parseOr();require(TokenKind::RightParen,"Expected ')' in debugger expression.");return value;}if(token_.kind==TokenKind::Number){const auto text=token_.text;advance();if(text.find_first_of(".eE")==std::string::npos){std::int64_t integerValue=0;const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),integerValue);if(error==std::errc{}&&end==text.data()+text.size())return RuntimeValue(integerValue);}char* end=nullptr;const double value=std::strtod(text.c_str(),&end);if(end!=text.c_str()+text.size())throw std::runtime_error("Invalid number in debugger expression.");return RuntimeValue(value);}if(token_.kind==TokenKind::String){auto value=token_.text;advance();return RuntimeValue(std::move(value));}if(token_.kind==TokenKind::Identifier){const auto name=token_.text;advance();if(name=="true")return RuntimeValue(true);if(name=="false")return RuntimeValue(false);if(name=="null")return RuntimeValue();if(token_.kind==TokenKind::LeftParen)throw std::runtime_error("Function calls are not allowed in debugger expressions.");return readIdentifier_(name);}throw std::runtime_error("Expected a value in debugger expression.");}
    static long double numeric(const RuntimeValue& value){if(const auto* v=std::get_if<std::int64_t>(&value.storage()))return *v;if(const auto* v=std::get_if<float>(&value.storage()))return *v;if(const auto* v=std::get_if<double>(&value.storage()))return *v;throw std::runtime_error("Expected a number.");}
    static std::int64_t integer(const RuntimeValue& value){if(const auto* v=std::get_if<std::int64_t>(&value.storage()))return *v;throw std::runtime_error("Modulo requires integer values.");}
    static bool truth(const RuntimeValue& value){if(const auto* v=std::get_if<bool>(&value.storage()))return *v;throw std::runtime_error("Logical operators require boolean values.");}
    static RuntimeValue numberResult(const long double result,const RuntimeValue& left,const RuntimeValue& right){if(std::holds_alternative<std::int64_t>(left.storage())&&std::holds_alternative<std::int64_t>(right.storage())&&std::trunc(result)==result&&result>=std::numeric_limits<std::int64_t>::min()&&result<=std::numeric_limits<std::int64_t>::max())return RuntimeValue(static_cast<std::int64_t>(result));return RuntimeValue(static_cast<double>(result));}

    std::string_view source_;std::size_t position_=0;Token token_;
    ExpressionEvaluator::IdentifierReader readIdentifier_;
    ExpressionEvaluator::MemberReader readMember_;
    ExpressionEvaluator::IndexReader readIndex_;
};
} // namespace

RuntimeValue ExpressionEvaluator::evaluate(const std::string_view expression,
    const IdentifierReader& readIdentifier,const MemberReader& readMember,const IndexReader& readIndex)
{
    if(expression.empty())throw std::runtime_error("Debugger expression is empty.");
    return Parser(expression,readIdentifier,readMember,readIndex).parse();
}
} // namespace wobble
