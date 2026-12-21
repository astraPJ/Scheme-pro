#include "Reader.h"
#include "Exception.h"

#include <stdexcept>
#include <cstdint>
#include <cctype>
#include <numeric>

namespace Lexer {
    bool validSymbol(const std::string& symbol)
    {
        if (symbol.empty()) return false;

        if (symbol.size() == 1 && CharSets::is_peculiar_identifier(symbol.front()))
            return true;
        
        if (symbol == "...")
            return true;

        if (!CharSets::is_initial(symbol.front()))
            return false;

        for (std::size_t i = 1; i < symbol.size(); ++i) {
            const char ch = symbol[i];
            if (!CharSets::is_initial(ch) && !CharSets::is_digit(ch) && !CharSets::is_special_subsequent(ch))
                return false;
        }
        return true;
    }

    bool CharSets::is_digit(char ch)
    {
        return ch >= '0' && ch <= '9';
    }

    bool CharSets::is_hex_digit(char ch)
    {
        return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F') || (ch >= 'a' && ch <= 'f');
    }

    bool CharSets::is_initial(char ch)
    {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))
        return true;

        switch (ch) {
            case '!': case '$': case '%': case '&': case '*': case '/':
            case ':': case '<': case '=': case '>': case '?': case '^':
            case '_': case '~':
                return true;
            default:
                return false;
        }
    }

    bool CharSets::is_special_subsequent(char ch)
    {
        return ch == '+' || ch == '-' || ch == '.' || ch == '@';
    }

    bool CharSets::is_peculiar_identifier(char ch)
    {
        return ch == '+' || ch == '-';
    }

    bool CharSets::is_delimiter(char ch)
    {
        return ch == ' '  || ch == '\t' || ch == '\n' || ch == '\r'
        || ch == '\v' || ch == '\f'
        || ch == '('  || ch == ')'
        || ch == '"'  || ch == ';'  || ch == '\'';
    }

    bool digit_check(size_t rdx, char ch)
    {
        int value;
        if (ch >= '0' && ch <= '9')
            value = ch - '0';
        else if (ch >= 'a' && ch <= 'z')
            value = 10 + (ch - 'a');
        else if (ch >= 'A' && ch <= 'Z')
            value = 10 + (ch - 'A');
        else
            return false;

        return value < rdx;
    }

    namespace {
        std::optional<std::int64_t> parse_digits(const std::string& text,
                                                std::size_t begin,
                                                std::size_t end,
                                                int radix,
                                                std::int64_t limit)
        {
            if (begin == end)
                return std::nullopt;

            std::int64_t value = 0;
            for (std::size_t i = begin; i < end; ++i) {
                const char ch = text[i];
                if (!digit_check(static_cast<std::size_t>(radix), ch))
                    return std::nullopt;

                int digit;
                if (ch >= '0' && ch <= '9')
                    digit = ch - '0';
                else if (ch >= 'a' && ch <= 'z')
                    digit = 10 + (ch - 'a');
                else
                    digit = 10 + (ch - 'A');

                if (value > (limit - digit) / radix)
                    return std::nullopt;
                value = value * radix + digit;
            }
            return value;
        }
    }

    std::optional<std::variant<int, std::pair<int, int>>> validNumber(const std::string& number)
        {
        if (number.empty())
            return std::nullopt;
        
        std::size_t pos = 0;
        int radix = 10;
        if (number[0] == '#') {
            if (number.size() < 2)
                return std::nullopt;
            switch (number[1]) {
                case 'b': radix = 2; break;
                case 'o': radix = 8; break;
                case 'd': radix = 10; break;
                case 'x': radix = 16; break;
                default: return std::nullopt;
            }
            pos = 2;
        }

        bool negative = false;
        if (pos < number.size() && (number[pos] == '+' || number[pos] == '-')) {
            negative = (number[pos] == '-');
            ++pos;
        }

        std::size_t end = pos;
        while (end < number.size() && number[end] != '/')
            ++end;

        const std::int64_t max_int = std::numeric_limits<int>::max();
        const std::int64_t min_int = std::numeric_limits<int>::min();
        const std::int64_t limit = negative ? -min_int : max_int;

        const auto numerator = parse_digits(number, pos, end, radix, limit);
        if (!numerator)
            return std::nullopt;

        const std::int64_t signed_numerator = negative ? -*numerator : *numerator;

        if (end == number.size()) {
            if (signed_numerator < min_int || signed_numerator > max_int)
                return std::nullopt;
            return static_cast<int>(signed_numerator);
        }

        const auto denominator = parse_digits(number, end + 1, number.size(),
                                          radix, max_int);
        if (!denominator || *denominator == 0)
            return std::nullopt;

        const std::int64_t divisor = std::gcd(signed_numerator, *denominator);
        return std::make_pair(static_cast<int>(signed_numerator / divisor),
                            static_cast<int>(*denominator / divisor));
        }

}


namespace Reader {
    CharStream::CharStream(std::istream& input) : in_(input) {}

    int CharStream::peek() const
    {
        return in_.peek();
    }

    int CharStream::get()
    {
        const int character = in_.get();
        if (character == '\n') ++line_;
        return character;
    }

namespace {
    constexpr int kEof = std::char_traits<char>::eof();
    void skip_trivia(CharStream& stream)
    {
        while (true) {
            const int character = stream.peek();
            if (character == kEof)
                return;
            if (std::isspace(static_cast<unsigned char>(character))) {
                stream.get();
                continue;
            }
            if (character == ';') {
                while (stream.peek() != kEof && stream.get() != '\n') {}
                continue;
            }
            return;
        }
    }
        
    Datum read_string(CharStream& stream)
    {
        if (stream.peek() != '"')
            throw SchemeException::Reader_Error("Expected '\"' to start a string");
        stream.get(); 
        std::string value;
        while (true) {
            const int character = stream.peek();
            if (character == kEof)
                throw SchemeException::Reader_Error("Unterminated string literal");
            stream.get();
            if (character == '"')
                break;
            if (character == '\\') {
                const int escaped = stream.peek();
                if (escaped == kEof)
                    throw SchemeException::Reader_Error("Unterminated escape sequence in string");
                stream.get();
                switch (escaped) {
                    case 'n': value.push_back('\n'); break;
                    case 't': value.push_back('\t'); break;
                    case '\\': value.push_back('\\'); break;
                    case '"': value.push_back('"'); break;
                    default:
                        throw SchemeException::Reader_Error("Invalid escape sequence in string");
               }
            } else {
                value.push_back(static_cast<char>(character));
            }
        }
        return Datum(std::make_shared<StringDatum>(std::move(value)));
    }
        
    Datum read_character(CharStream& stream)
    {
        const int character = stream.peek();
        if (character == kEof)
            throw SchemeException::Reader_Error("Expected a character after #\\");
        stream.get();
        return Datum(std::make_shared<CharacterDatum>(static_cast<char>(character)));
    }

    std::string read_token(CharStream& stream)
    {
        std::string token;
        while (stream.peek() != kEof && !Lexer::CharSets::is_delimiter(static_cast<char>(stream.peek()))) {
            token.push_back(static_cast<char>(stream.get()));
        }
        if (token.empty())
            throw SchemeException::Invalid_Token("Empty token");
        return token;
    }

    Datum read_atom(const std::string& token)
    {
        if(const auto number = Lexer::validNumber(token)){
            if (const auto integer = std::get_if<int>(&*number))
                return Datum(std::make_shared<IntegerDatum>(*integer));
            if (const auto rational = std::get_if<std::pair<int, int>>(&*number))
                return Datum(std::make_shared<RationalNumberDatum>(*rational));
            throw SchemeException::Invalid_Token("Unsupported number: " + token);
        }
        if(Lexer::validSymbol(token)){
            return Datum(std::make_shared<SymbolDatum>(token));
        }
        throw SchemeException::Invalid_Token("Invalid token: " + token);
    }

    Datum build_list(const std::vector<Datum>& elements, Datum tail)
    {
        for (auto it = elements.rbegin(); it != elements.rend(); ++it)
            tail = Datum(std::make_shared<PairDatum>(std::make_pair(*it, std::move(tail))));
        return tail;
    }

    Datum read_list(CharStream& stream)
    {
        if(stream.peek() != '('){
            throw SchemeException::Reader_Error("Expected '(' to start a list");
        }
        stream.get();
        std::vector<Datum> elements;

        while (true) {
            skip_trivia(stream);
            const int character = stream.peek();    
            if (character == kEof)
                throw SchemeException::Reader_Error("Unterminated list"); 
            if (character == ')'){
                stream.get();
                return build_list(elements, NilAccessor::nil_datum());
            }
            
            if (character == '(' || character == '\'' || character == '"' || character == '#') {
                elements.push_back(read_datum(stream));
                continue;
            }

            if (character == '.') {
                const std::string token = read_token(stream);
                if (token == ".") {
                    if (elements.empty())
                        throw SchemeException::Reader_Error("Dotted pair must have an element before '.'");
                skip_trivia(stream);
                if (stream.peek() == kEof || stream.peek() == ')')
                    throw SchemeException::Reader_Error("Dotted pair is missing its tail datum");
                Datum tail = read_datum(stream);
                skip_trivia(stream);
                if (stream.peek() != ')')
                    throw SchemeException::Reader_Error("Dotted pair must have exactly one tail datum");
                stream.get();
                return build_list(elements, std::move(tail));
            }
            elements.push_back(read_atom(token));
            continue;
            }
            elements.push_back(read_atom(read_token(stream)));
        }
    }

    Datum read_quote(CharStream& stream)
    {
        if (stream.peek() != '\'')
            throw SchemeException::Reader_Error("Expected ''' to start a quote");
        stream.get();                     

        Datum quoted = read_datum(stream);
        Datum tail(std::make_shared<PairDatum>(std::make_pair(std::move(quoted), NilAccessor::nil_datum())));
        return Datum(std::make_shared<PairDatum>(std::make_pair(Datum(std::make_shared<SymbolDatum>("quote")), std::move(tail))));
    }

}

    Datum read_datum(CharStream& stream)
    {
        skip_trivia(stream);
        const int peek = stream.peek();
        if(peek == kEof){
            throw SchemeException::Reader_Error("Unexpected end of input");
        }

        if(peek == '('){
            return read_list(stream);
        }
        if(peek == ')'){
            throw SchemeException::Unexpected_Token("Unexpected ')'");
        }

        if(peek == '\''){
            return read_quote(stream);
        }

        if(peek == '"'){
            return read_string(stream);
        }

        if(peek == '#'){
            stream.get();                   
            const int next = stream.peek();

            if (next == kEof)
                throw SchemeException::Invalid_Token("Incomplete '#' literal");

            if (next == '\\') {
                stream.get();             
                return read_character(stream);
            }

            if (next == 't' || next == 'f') {
                const std::string token = "#" + read_token(stream);
                if (token == "#t")
                    return Datum(std::make_shared<BooleanDatum>(true));
                if (token == "#f")
                    return Datum(std::make_shared<BooleanDatum>(false));
                throw SchemeException::Invalid_Token("Invalid boolean literal: " + token);
            }

            if (next == 'b' || next == 'o' || next == 'd' || next == 'x') {
                const std::string token = "#" + read_token(stream);
                return read_atom(token);
            }
            
            throw SchemeException::Invalid_Token("Invalid '#' literal");
        }
        return read_atom(read_token(stream));
    }
}
