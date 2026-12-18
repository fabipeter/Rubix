#include "rubix/luau_vm.hpp"
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace rubix {

struct LuaEnv;

struct Expr;
struct Stmt;
using ExprPtr = std::shared_ptr<Expr>;
using StmtPtr = std::shared_ptr<Stmt>;

struct LuaClosure {
    std::vector<std::string> params;
    std::vector<StmtPtr> body;
    std::shared_ptr<LuaEnv> env;
};

struct LuaEnv : std::enable_shared_from_this<LuaEnv> {
    std::shared_ptr<LuaEnv> parent;
    std::unordered_map<std::string, LuaValue> vars;

    explicit LuaEnv(std::shared_ptr<LuaEnv> p = nullptr) : parent(std::move(p)) {}

    void define(const std::string& name, LuaValue val) {
        vars[name] = std::move(val);
    }

    bool assign(const std::string& name, LuaValue val) {
        auto it = vars.find(name);
        if (it != vars.end()) {
            it->second = std::move(val);
            return true;
        }
        if (parent) return parent->assign(name, std::move(val));
        return false;
    }

    LuaValue get(const std::string& name) const {
        auto it = vars.find(name);
        if (it != vars.end()) return it->second;
        if (parent) return parent->get(name);
        return LuaValue::nullVal();
    }
};

std::string LuaValue::toString() const {
    switch (type) {
        case Type::Null: return "nil";
        case Type::Bool: return bVal ? "true" : "false";
        case Type::Number: {
            if (std::fabs(nVal - std::round(nVal)) < 1e-9 && std::fabs(nVal) < 1e12) {
                return std::to_string(static_cast<long long>(std::llround(nVal)));
            }
            std::ostringstream oss;
            oss << nVal;
            return oss.str();
        }
        case Type::String: return sVal;
        case Type::Table: return "table";
        case Type::Closure: return "function";
        case Type::NativeFn: return "function";
        case Type::Instance: return iVal ? iVal->name() : "nil";
        case Type::Vec3: {
            std::ostringstream oss;
            oss << v3Val.x << ", " << v3Val.y << ", " << v3Val.z;
            return oss.str();
        }
        case Type::Color3: {
            std::ostringstream oss;
            oss << colVal.r << ", " << colVal.g << ", " << colVal.b;
            return oss.str();
        }
        case Type::CFrame: {
            std::ostringstream oss;
            oss << cfVal.position.x << ", " << cfVal.position.y << ", " << cfVal.position.z;
            return oss.str();
        }
        case Type::Signal: return "RBXScriptSignal";
    }
    return "nil";
}

enum class TokKind {
    Eof, Ident, Number, String,
    Local, Function, End, If, Then, ElseIf, Else, While, Do, For, In, Repeat, Until, Return, Break,
    And, Or, Not, True, False, Nil,
    LParen, RParen, LBrace, RBrace, LBracket, RBracket,
    Comma, Dot, DotDot, Colon, Semicolon,
    Assign, Plus, Minus, Star, Slash, Percent, Caret, Hash,
    PlusEq, MinusEq, StarEq, SlashEq, DotDotEq,
    Eq, Neq, Lt, Le, Gt, Ge, Arrow
};

struct Expr {
    enum class Kind {
        Nil, Bool, Number, String, Var, Unary, Binary, Call, MethodCall, Field, Index, Table, Func
    };
    Kind kind;
    bool bVal = false;
    double nVal = 0.0;
    std::string str;
    TokKind op = TokKind::Eof;
    ExprPtr lhs, rhs;
    std::vector<ExprPtr> args;
    std::vector<std::pair<std::string, ExprPtr>> tableFields;
    std::vector<std::string> params;
    std::vector<StmtPtr> body;
};

struct Stmt {
    enum class Kind {
        Local, Assign, CompoundAssign, ExprStmt, If, While, NumericFor, GenericFor, Repeat, Return, Break, FuncDef
    };
    Kind kind;
    std::string name;
    bool isLocal = false;
    TokKind op = TokKind::Eof;
    ExprPtr target;
    ExprPtr expr;
    ExprPtr startExpr, stopExpr, stepExpr;
    std::string var1, var2;
    std::vector<std::string> params;
    std::vector<StmtPtr> body;
    std::vector<std::pair<ExprPtr, std::vector<StmtPtr>>> branches;
    std::vector<StmtPtr> elseBody;
};

namespace {

// ==================== LEXER ====================

struct Token {
    TokKind kind = TokKind::Eof;
    std::string text;
    double num = 0.0;
    int line = 1;
};

class Lexer {
public:
    explicit Lexer(const std::string& src) : s_(src) {}

    std::vector<Token> tokenize() {
        std::vector<Token> out;
        while (pos_ < s_.size()) {
            skipWsAndComments();
            if (pos_ >= s_.size()) break;
            int line = line_;
            char c = s_[pos_];

            if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                size_t start = pos_;
                while (pos_ < s_.size() && (std::isalnum(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '_')) ++pos_;
                std::string word = s_.substr(start, pos_ - start);
                TokKind k = TokKind::Ident;
                if (word == "local") k = TokKind::Local;
                else if (word == "function") k = TokKind::Function;
                else if (word == "end") k = TokKind::End;
                else if (word == "if") k = TokKind::If;
                else if (word == "then") k = TokKind::Then;
                else if (word == "elseif") k = TokKind::ElseIf;
                else if (word == "else") k = TokKind::Else;
                else if (word == "while") k = TokKind::While;
                else if (word == "do") k = TokKind::Do;
                else if (word == "for") k = TokKind::For;
                else if (word == "in") k = TokKind::In;
                else if (word == "repeat") k = TokKind::Repeat;
                else if (word == "until") k = TokKind::Until;
                else if (word == "return") k = TokKind::Return;
                else if (word == "break") k = TokKind::Break;
                else if (word == "and") k = TokKind::And;
                else if (word == "or") k = TokKind::Or;
                else if (word == "not") k = TokKind::Not;
                else if (word == "true") k = TokKind::True;
                else if (word == "false") k = TokKind::False;
                else if (word == "nil") k = TokKind::Nil;
                out.push_back({k, word, 0.0, line});
                continue;
            }

            if (std::isdigit(static_cast<unsigned char>(c))) {
                size_t start = pos_;
                while (pos_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '.')) ++pos_;
                std::string numStr = s_.substr(start, pos_ - start);
                out.push_back({TokKind::Number, numStr, std::stod(numStr), line});
                continue;
            }

            if (c == '"' || c == '\'') {
                char quote = c;
                ++pos_;
                std::string str;
                while (pos_ < s_.size() && s_[pos_] != quote) {
                    if (s_[pos_] == '\\' && pos_ + 1 < s_.size()) {
                        ++pos_;
                        char esc = s_[pos_++];
                        switch (esc) {
                            case 'n': str.push_back('\n'); break;
                            case 't': str.push_back('\t'); break;
                            case 'r': str.push_back('\r'); break;
                            case '\\': str.push_back('\\'); break;
                            case '"': str.push_back('"'); break;
                            case '\'': str.push_back('\''); break;
                            default: str.push_back(esc); break;
                        }
                    } else {
                        if (s_[pos_] == '\n') ++line_;
                        str.push_back(s_[pos_++]);
                    }
                }
                if (pos_ < s_.size()) ++pos_;
                out.push_back({TokKind::String, str, 0.0, line});
                continue;
            }

            // Two/three-char operators
            auto peek = [&](size_t off) -> char { return pos_ + off < s_.size() ? s_[pos_ + off] : '\0'; };
            if (c == '.' && peek(1) == '.' && peek(2) == '=') { pos_ += 3; out.push_back({TokKind::DotDotEq, "..=", 0, line}); continue; }
            if (c == '.' && peek(1) == '.') { pos_ += 2; out.push_back({TokKind::DotDot, "..", 0, line}); continue; }
            if (c == '=' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::Eq, "==", 0, line}); continue; }
            if (c == '~' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::Neq, "~=", 0, line}); continue; }
            if (c == '!' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::Neq, "!=", 0, line}); continue; }
            if (c == '<' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::Le, "<=", 0, line}); continue; }
            if (c == '>' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::Ge, ">=", 0, line}); continue; }
            if (c == '+' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::PlusEq, "+=", 0, line}); continue; }
            if (c == '-' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::MinusEq, "-=", 0, line}); continue; }
            if (c == '*' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::StarEq, "*=", 0, line}); continue; }
            if (c == '/' && peek(1) == '=') { pos_ += 2; out.push_back({TokKind::SlashEq, "/=", 0, line}); continue; }
            if (c == '-' && peek(1) == '>') { pos_ += 2; out.push_back({TokKind::Arrow, "->", 0, line}); continue; }

            ++pos_;
            switch (c) {
                case '(': out.push_back({TokKind::LParen, "(", 0, line}); break;
                case ')': out.push_back({TokKind::RParen, ")", 0, line}); break;
                case '{': out.push_back({TokKind::LBrace, "{", 0, line}); break;
                case '}': out.push_back({TokKind::RBrace, "}", 0, line}); break;
                case '[': out.push_back({TokKind::LBracket, "[", 0, line}); break;
                case ']': out.push_back({TokKind::RBracket, "]", 0, line}); break;
                case ',': out.push_back({TokKind::Comma, ",", 0, line}); break;
                case '.': out.push_back({TokKind::Dot, ".", 0, line}); break;
                case ':': out.push_back({TokKind::Colon, ":", 0, line}); break;
                case ';': out.push_back({TokKind::Semicolon, ";", 0, line}); break;
                case '=': out.push_back({TokKind::Assign, "=", 0, line}); break;
                case '+': out.push_back({TokKind::Plus, "+", 0, line}); break;
                case '-': out.push_back({TokKind::Minus, "-", 0, line}); break;
                case '*': out.push_back({TokKind::Star, "*", 0, line}); break;
                case '/': out.push_back({TokKind::Slash, "/", 0, line}); break;
                case '%': out.push_back({TokKind::Percent, "%", 0, line}); break;
                case '^': out.push_back({TokKind::Caret, "^", 0, line}); break;
                case '#': out.push_back({TokKind::Hash, "#", 0, line}); break;
                case '<': out.push_back({TokKind::Lt, "<", 0, line}); break;
                case '>': out.push_back({TokKind::Gt, ">", 0, line}); break;
                default: break;
            }
        }
        out.push_back({TokKind::Eof, "", 0, line_});
        return out;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;
    int line_ = 1;

    void skipWsAndComments() {
        while (pos_ < s_.size()) {
            char c = s_[pos_];
            if (std::isspace(static_cast<unsigned char>(c))) {
                if (c == '\n') ++line_;
                ++pos_;
            } else if (c == '-' && pos_ + 1 < s_.size() && s_[pos_ + 1] == '-') {
                pos_ += 2;
                if (pos_ + 1 < s_.size() && s_[pos_] == '[' && s_[pos_ + 1] == '[') {
                    pos_ += 2;
                    while (pos_ + 1 < s_.size() && !(s_[pos_] == ']' && s_[pos_ + 1] == ']')) {
                        if (s_[pos_] == '\n') ++line_;
                        ++pos_;
                    }
                    if (pos_ + 1 < s_.size()) pos_ += 2;
                } else {
                    while (pos_ < s_.size() && s_[pos_] != '\n') ++pos_;
                }
            } else {
                break;
            }
        }
    }
};

// ==================== PARSER ====================
class Parser {
public:
    explicit Parser(std::vector<Token> toks) : toks_(std::move(toks)) {}

    std::vector<StmtPtr> parseProgram() {
        std::vector<StmtPtr> stmts;
        while (!check(TokKind::Eof)) {
            if (match(TokKind::Semicolon)) continue;
            stmts.push_back(parseStmt());
        }
        return stmts;
    }

private:
    std::vector<Token> toks_;
    size_t pos_ = 0;

    const Token& peek(size_t off = 0) const {
        return pos_ + off < toks_.size() ? toks_[pos_ + off] : toks_.back();
    }
    const Token& advance() {
        if (pos_ < toks_.size()) return toks_[pos_++];
        return toks_.back();
    }
    bool check(TokKind k) const { return peek().kind == k; }
    bool match(TokKind k) {
        if (check(k)) { advance(); return true; }
        return false;
    }
    const Token& expect(TokKind k, const std::string& msg) {
        if (!check(k)) {
            throw std::runtime_error("Line " + std::to_string(peek().line) + ": " + msg + " (got '" + peek().text + "')");
        }
        return advance();
    }

    // Skip optional Luau type annotation like `: number` or `: { string }` or `-> ()`
    void skipTypeAnnotation() {
        if (!match(TokKind::Colon)) return;
        skipTypeExpr();
    }

    void skipReturnType() {
        if (!match(TokKind::Arrow) && !match(TokKind::Colon)) return;
        skipTypeExpr();
    }

    void skipTypeExpr() {
        if (match(TokKind::LParen)) {
            int depth = 1;
            while (!check(TokKind::Eof) && depth > 0) {
                if (match(TokKind::LParen)) ++depth;
                else if (match(TokKind::RParen)) --depth;
                else advance();
            }
        } else if (match(TokKind::LBrace)) {
            int depth = 1;
            while (!check(TokKind::Eof) && depth > 0) {
                if (match(TokKind::LBrace)) ++depth;
                else if (match(TokKind::RBrace)) --depth;
                else advance();
            }
        } else if (check(TokKind::Ident) || check(TokKind::Nil)) {
            advance();
            if (peek().text == "?") advance();
        }
    }

    std::vector<StmtPtr> parseBlock(const std::vector<TokKind>& terminators) {
        std::vector<StmtPtr> stmts;
        while (!check(TokKind::Eof)) {
            bool stop = false;
            for (auto t : terminators) if (check(t)) { stop = true; break; }
            if (stop) break;
            if (match(TokKind::Semicolon)) continue;
            stmts.push_back(parseStmt());
        }
        return stmts;
    }

    StmtPtr parseStmt() {
        if (match(TokKind::Local)) {
            if (match(TokKind::Function)) {
                auto st = std::make_shared<Stmt>();
                st->kind = Stmt::Kind::FuncDef;
                st->isLocal = true;
                st->name = expect(TokKind::Ident, "Expected function name").text;
                parseFuncParamsAndBody(st->params, st->body);
                return st;
            }
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::Local;
            st->name = expect(TokKind::Ident, "Expected variable name").text;
            skipTypeAnnotation();
            if (match(TokKind::Assign)) {
                st->expr = parseExpr();
            }
            return st;
        }
        if (match(TokKind::Function)) {
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::FuncDef;
            st->isLocal = false;
            st->name = expect(TokKind::Ident, "Expected function name").text;
            parseFuncParamsAndBody(st->params, st->body);
            return st;
        }
        if (match(TokKind::If)) {
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::If;
            auto cond = parseExpr();
            expect(TokKind::Then, "Expected 'then'");
            auto body = parseBlock({TokKind::ElseIf, TokKind::Else, TokKind::End});
            st->branches.push_back({cond, body});
            while (match(TokKind::ElseIf)) {
                auto c2 = parseExpr();
                expect(TokKind::Then, "Expected 'then'");
                auto b2 = parseBlock({TokKind::ElseIf, TokKind::Else, TokKind::End});
                st->branches.push_back({c2, b2});
            }
            if (match(TokKind::Else)) {
                st->elseBody = parseBlock({TokKind::End});
            }
            expect(TokKind::End, "Expected 'end'");
            return st;
        }
        if (match(TokKind::While)) {
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::While;
            st->expr = parseExpr();
            expect(TokKind::Do, "Expected 'do'");
            st->body = parseBlock({TokKind::End});
            expect(TokKind::End, "Expected 'end'");
            return st;
        }
        if (match(TokKind::Repeat)) {
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::Repeat;
            st->body = parseBlock({TokKind::Until});
            expect(TokKind::Until, "Expected 'until'");
            st->expr = parseExpr();
            return st;
        }
        if (match(TokKind::For)) {
            std::string v1 = expect(TokKind::Ident, "Expected loop variable").text;
            if (match(TokKind::Assign)) {
                auto st = std::make_shared<Stmt>();
                st->kind = Stmt::Kind::NumericFor;
                st->var1 = v1;
                st->startExpr = parseExpr();
                expect(TokKind::Comma, "Expected ',' in numeric for");
                st->stopExpr = parseExpr();
                if (match(TokKind::Comma)) {
                    st->stepExpr = parseExpr();
                }
                expect(TokKind::Do, "Expected 'do'");
                st->body = parseBlock({TokKind::End});
                expect(TokKind::End, "Expected 'end'");
                return st;
            } else {
                auto st = std::make_shared<Stmt>();
                st->kind = Stmt::Kind::GenericFor;
                st->var1 = v1;
                if (match(TokKind::Comma)) {
                    st->var2 = expect(TokKind::Ident, "Expected second loop variable").text;
                }
                expect(TokKind::In, "Expected 'in'");
                st->expr = parseExpr();
                expect(TokKind::Do, "Expected 'do'");
                st->body = parseBlock({TokKind::End});
                expect(TokKind::End, "Expected 'end'");
                return st;
            }
        }
        if (match(TokKind::Return)) {
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::Return;
            if (!check(TokKind::End) && !check(TokKind::Else) && !check(TokKind::ElseIf) && !check(TokKind::Until) && !check(TokKind::Eof) && !check(TokKind::Semicolon)) {
                st->expr = parseExpr();
            }
            return st;
        }
        if (match(TokKind::Break)) {
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::Break;
            return st;
        }

        auto lhs = parsePrimaryAndPostfix();
        if (match(TokKind::Assign)) {
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::Assign;
            st->target = lhs;
            st->expr = parseExpr();
            return st;
        }
        if (check(TokKind::PlusEq) || check(TokKind::MinusEq) || check(TokKind::StarEq) || check(TokKind::SlashEq) || check(TokKind::DotDotEq)) {
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::CompoundAssign;
            st->op = advance().kind;
            st->target = lhs;
            st->expr = parseExpr();
            return st;
        }
        auto st = std::make_shared<Stmt>();
        st->kind = Stmt::Kind::ExprStmt;
        st->expr = lhs;
        return st;
    }

    void parseFuncParamsAndBody(std::vector<std::string>& params, std::vector<StmtPtr>& body) {
        expect(TokKind::LParen, "Expected '('");
        if (!check(TokKind::RParen)) {
            do {
                params.push_back(expect(TokKind::Ident, "Expected parameter name").text);
                skipTypeAnnotation();
            } while (match(TokKind::Comma));
        }
        expect(TokKind::RParen, "Expected ')'");
        skipReturnType();
        body = parseBlock({TokKind::End});
        expect(TokKind::End, "Expected 'end'");
    }

    ExprPtr parseExpr() { return parseOr(); }

    ExprPtr parseOr() {
        auto left = parseAnd();
        while (match(TokKind::Or)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Binary;
            e->op = TokKind::Or;
            e->lhs = left;
            e->rhs = parseAnd();
            left = e;
        }
        return left;
    }

    ExprPtr parseAnd() {
        auto left = parseCmp();
        while (match(TokKind::And)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Binary;
            e->op = TokKind::And;
            e->lhs = left;
            e->rhs = parseCmp();
            left = e;
        }
        return left;
    }

    ExprPtr parseCmp() {
        auto left = parseConcat();
        while (check(TokKind::Eq) || check(TokKind::Neq) || check(TokKind::Lt) ||
               check(TokKind::Le) || check(TokKind::Gt) || check(TokKind::Ge)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Binary;
            e->op = advance().kind;
            e->lhs = left;
            e->rhs = parseConcat();
            left = e;
        }
        return left;
    }

    ExprPtr parseConcat() {
        auto left = parseAdd();
        while (match(TokKind::DotDot)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Binary;
            e->op = TokKind::DotDot;
            e->lhs = left;
            e->rhs = parseAdd();
            left = e;
        }
        return left;
    }

    ExprPtr parseAdd() {
        auto left = parseMul();
        while (check(TokKind::Plus) || check(TokKind::Minus)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Binary;
            e->op = advance().kind;
            e->lhs = left;
            e->rhs = parseMul();
            left = e;
        }
        return left;
    }

    ExprPtr parseMul() {
        auto left = parseUnary();
        while (check(TokKind::Star) || check(TokKind::Slash) || check(TokKind::Percent) || check(TokKind::Caret)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Binary;
            e->op = advance().kind;
            e->lhs = left;
            e->rhs = parseUnary();
            left = e;
        }
        return left;
    }

    ExprPtr parseUnary() {
        if (check(TokKind::Minus) || check(TokKind::Not) || check(TokKind::Hash)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Unary;
            e->op = advance().kind;
            e->lhs = parseUnary();
            return e;
        }
        return parsePrimaryAndPostfix();
    }

    ExprPtr parsePrimaryAndPostfix() {
        auto expr = parsePrimary();
        while (true) {
            if (match(TokKind::Dot)) {
                auto e = std::make_shared<Expr>();
                e->kind = Expr::Kind::Field;
                e->lhs = expr;
                e->str = expect(TokKind::Ident, "Expected field name").text;
                expr = e;
            } else if (match(TokKind::LBracket)) {
                auto e = std::make_shared<Expr>();
                e->kind = Expr::Kind::Index;
                e->lhs = expr;
                e->rhs = parseExpr();
                expect(TokKind::RBracket, "Expected ']'");
                expr = e;
            } else if (match(TokKind::Colon)) {
                auto e = std::make_shared<Expr>();
                e->kind = Expr::Kind::MethodCall;
                e->lhs = expr;
                e->str = expect(TokKind::Ident, "Expected method name").text;
                expect(TokKind::LParen, "Expected '('");
                if (!check(TokKind::RParen)) {
                    do { e->args.push_back(parseExpr()); } while (match(TokKind::Comma));
                }
                expect(TokKind::RParen, "Expected ')'");
                expr = e;
            } else if (match(TokKind::LParen)) {
                auto e = std::make_shared<Expr>();
                e->kind = Expr::Kind::Call;
                e->lhs = expr;
                if (!check(TokKind::RParen)) {
                    do { e->args.push_back(parseExpr()); } while (match(TokKind::Comma));
                }
                expect(TokKind::RParen, "Expected ')'");
                expr = e;
            } else {
                break;
            }
        }
        return expr;
    }

    ExprPtr parsePrimary() {
        if (match(TokKind::Nil)) { auto e = std::make_shared<Expr>(); e->kind = Expr::Kind::Nil; return e; }
        if (match(TokKind::True)) { auto e = std::make_shared<Expr>(); e->kind = Expr::Kind::Bool; e->bVal = true; return e; }
        if (match(TokKind::False)) { auto e = std::make_shared<Expr>(); e->kind = Expr::Kind::Bool; e->bVal = false; return e; }
        if (check(TokKind::Number)) {
            auto t = advance();
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Number;
            e->nVal = t.num;
            return e;
        }
        if (check(TokKind::String)) {
            auto t = advance();
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::String;
            e->str = t.text;
            return e;
        }
        if (check(TokKind::Ident)) {
            auto t = advance();
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Var;
            e->str = t.text;
            return e;
        }
        if (match(TokKind::LParen)) {
            auto e = parseExpr();
            expect(TokKind::RParen, "Expected ')'");
            return e;
        }
        if (match(TokKind::Function)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Func;
            parseFuncParamsAndBody(e->params, e->body);
            return e;
        }
        if (match(TokKind::LBrace)) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Table;
            while (!check(TokKind::RBrace) && !check(TokKind::Eof)) {
                if (check(TokKind::Ident) && peek(1).kind == TokKind::Assign) {
                    std::string k = advance().text;
                    advance(); // '='
                    e->tableFields.push_back({k, parseExpr()});
                } else {
                    e->tableFields.push_back({"", parseExpr()});
                }
                if (!match(TokKind::Comma) && !match(TokKind::Semicolon)) break;
            }
            expect(TokKind::RBrace, "Expected '}'");
            return e;
        }
        throw std::runtime_error("Line " + std::to_string(peek().line) + ": Unexpected token '" + peek().text + "'");
    }
};

// ==================== EVALUATOR ====================
struct ReturnSignal { LuaValue value; };
struct BreakSignal {};
struct StopSignal {};

class Evaluator {
public:
    Evaluator(LuauVM* vm, std::shared_ptr<LuaEnv> globalEnv)
        : vm_(vm), globalEnv_(std::move(globalEnv)) {}

    LuaValue execBlock(const std::vector<StmtPtr>& stmts, const std::shared_ptr<LuaEnv>& env) {
        for (const auto& s : stmts) {
            if (vm_->isStopping()) throw StopSignal{};
            if (++steps_ > 250000) {
                throw std::runtime_error("Script execution timeout (infinite loop without task.wait)");
            }
            execStmt(s, env);
        }
        return LuaValue::nullVal();
    }

    LuaValue callClosure(const std::shared_ptr<LuaClosure>& fn, const std::vector<LuaValue>& args) {
        auto localEnv = std::make_shared<LuaEnv>(fn->env);
        for (size_t i = 0; i < fn->params.size(); ++i) {
            localEnv->define(fn->params[i], i < args.size() ? args[i] : LuaValue::nullVal());
        }
        try {
            execBlock(fn->body, localEnv);
        } catch (const ReturnSignal& r) {
            return r.value;
        }
        return LuaValue::nullVal();
    }

    void resetSteps() { steps_ = 0; }

private:
    LuauVM* vm_;
    std::shared_ptr<LuaEnv> globalEnv_;
    size_t steps_ = 0;

    void execStmt(const StmtPtr& s, const std::shared_ptr<LuaEnv>& env) {
        switch (s->kind) {
            case Stmt::Kind::Local: {
                LuaValue val = s->expr ? evalExpr(s->expr, env) : LuaValue::nullVal();
                env->define(s->name, std::move(val));
                break;
            }
            case Stmt::Kind::FuncDef: {
                auto cl = std::make_shared<LuaClosure>();
                cl->params = s->params;
                cl->body = s->body;
                cl->env = env;
                if (s->isLocal) env->define(s->name, LuaValue::closure(cl));
                else globalEnv_->define(s->name, LuaValue::closure(cl));
                break;
            }
            case Stmt::Kind::Assign: {
                LuaValue val = evalExpr(s->expr, env);
                assignTarget(s->target, std::move(val), env);
                break;
            }
            case Stmt::Kind::CompoundAssign: {
                LuaValue cur = evalExpr(s->target, env);
                LuaValue rhs = evalExpr(s->expr, env);
                TokKind binOp = TokKind::Plus;
                if (s->op == TokKind::MinusEq) binOp = TokKind::Minus;
                else if (s->op == TokKind::StarEq) binOp = TokKind::Star;
                else if (s->op == TokKind::SlashEq) binOp = TokKind::Slash;
                else if (s->op == TokKind::DotDotEq) binOp = TokKind::DotDot;
                LuaValue res = applyBinary(binOp, cur, rhs);
                assignTarget(s->target, std::move(res), env);
                break;
            }
            case Stmt::Kind::ExprStmt: {
                evalExpr(s->expr, env);
                break;
            }
            case Stmt::Kind::If: {
                bool ran = false;
                for (const auto& br : s->branches) {
                    if (evalExpr(br.first, env).isTruthy()) {
                        execBlock(br.second, std::make_shared<LuaEnv>(env));
                        ran = true;
                        break;
                    }
                }
                if (!ran && !s->elseBody.empty()) {
                    execBlock(s->elseBody, std::make_shared<LuaEnv>(env));
                }
                break;
            }
            case Stmt::Kind::While: {
                while (evalExpr(s->expr, env).isTruthy()) {
                    if (vm_->isStopping()) throw StopSignal{};
                    try {
                        execBlock(s->body, std::make_shared<LuaEnv>(env));
                    } catch (const BreakSignal&) {
                        break;
                    }
                }
                break;
            }
            case Stmt::Kind::Repeat: {
                do {
                    if (vm_->isStopping()) throw StopSignal{};
                    try {
                        execBlock(s->body, std::make_shared<LuaEnv>(env));
                    } catch (const BreakSignal&) {
                        break;
                    }
                } while (!evalExpr(s->expr, env).isTruthy());
                break;
            }
            case Stmt::Kind::NumericFor: {
                double start = evalExpr(s->startExpr, env).nVal;
                double stop = evalExpr(s->stopExpr, env).nVal;
                double step = s->stepExpr ? evalExpr(s->stepExpr, env).nVal : 1.0;
                if (step == 0.0) break;
                for (double i = start; step > 0 ? (i <= stop) : (i >= stop); i += step) {
                    if (vm_->isStopping()) throw StopSignal{};
                    auto loopEnv = std::make_shared<LuaEnv>(env);
                    loopEnv->define(s->var1, LuaValue::number(i));
                    try {
                        execBlock(s->body, loopEnv);
                    } catch (const BreakSignal&) {
                        break;
                    }
                }
                break;
            }
            case Stmt::Kind::GenericFor: {
                // Support `for i, v in ipairs(t)` and `for k, v in pairs(t)`
                LuaValue iterVal = evalExpr(s->expr, env);
                if (iterVal.type == LuaValue::Type::Table && iterVal.tVal) {
                    for (size_t i = 0; i < iterVal.tVal->array.size(); ++i) {
                        auto loopEnv = std::make_shared<LuaEnv>(env);
                        loopEnv->define(s->var1, LuaValue::number(static_cast<double>(i + 1)));
                        if (!s->var2.empty()) loopEnv->define(s->var2, iterVal.tVal->array[i]);
                        try { execBlock(s->body, loopEnv); } catch (const BreakSignal&) { break; }
                    }
                    for (const auto& [k, v] : iterVal.tVal->map) {
                        auto loopEnv = std::make_shared<LuaEnv>(env);
                        loopEnv->define(s->var1, LuaValue::string(k));
                        if (!s->var2.empty()) loopEnv->define(s->var2, v);
                        try { execBlock(s->body, loopEnv); } catch (const BreakSignal&) { break; }
                    }
                }
                break;
            }
            case Stmt::Kind::Return: {
                LuaValue val = s->expr ? evalExpr(s->expr, env) : LuaValue::nullVal();
                throw ReturnSignal{std::move(val)};
            }
            case Stmt::Kind::Break: {
                throw BreakSignal{};
            }
        }
    }

    void assignTarget(const ExprPtr& target, LuaValue val, const std::shared_ptr<LuaEnv>& env) {
        if (target->kind == Expr::Kind::Var) {
            if (!env->assign(target->str, val)) {
                globalEnv_->define(target->str, std::move(val));
            }
        } else if (target->kind == Expr::Kind::Field) {
            LuaValue obj = evalExpr(target->lhs, env);
            setField(obj, target->str, std::move(val));
        } else if (target->kind == Expr::Kind::Index) {
            LuaValue obj = evalExpr(target->lhs, env);
            LuaValue key = evalExpr(target->rhs, env);
            if (obj.type == LuaValue::Type::Table && obj.tVal) {
                if (key.type == LuaValue::Type::Number) {
                    size_t idx = static_cast<size_t>(key.nVal);
                    if (idx >= 1) {
                        if (idx > obj.tVal->array.size()) obj.tVal->array.resize(idx);
                        obj.tVal->array[idx - 1] = std::move(val);
                    }
                } else {
                    obj.tVal->map[key.toString()] = std::move(val);
                }
            }
        }
    }

    LuaValue evalExpr(const ExprPtr& e, const std::shared_ptr<LuaEnv>& env) {
        switch (e->kind) {
            case Expr::Kind::Nil: return LuaValue::nullVal();
            case Expr::Kind::Bool: return LuaValue::boolean(e->bVal);
            case Expr::Kind::Number: return LuaValue::number(e->nVal);
            case Expr::Kind::String: return LuaValue::string(e->str);
            case Expr::Kind::Var: return env->get(e->str);
            case Expr::Kind::Func: {
                auto cl = std::make_shared<LuaClosure>();
                cl->params = e->params;
                cl->body = e->body;
                cl->env = env;
                return LuaValue::closure(cl);
            }
            case Expr::Kind::Table: {
                auto t = std::make_shared<LuaTable>();
                for (const auto& [k, vExpr] : e->tableFields) {
                    LuaValue v = evalExpr(vExpr, env);
                    if (k.empty()) t->array.push_back(std::move(v));
                    else t->map[k] = std::move(v);
                }
                return LuaValue::table(t);
            }
            case Expr::Kind::Unary: {
                LuaValue v = evalExpr(e->lhs, env);
                if (e->op == TokKind::Minus) {
                    if (v.type == LuaValue::Type::Vec3) return LuaValue::vec3(-v.v3Val);
                    return LuaValue::number(-v.nVal);
                }
                if (e->op == TokKind::Not) return LuaValue::boolean(!v.isTruthy());
                if (e->op == TokKind::Hash) {
                    if (v.type == LuaValue::Type::String) return LuaValue::number(static_cast<double>(v.sVal.size()));
                    if (v.type == LuaValue::Type::Table && v.tVal) return LuaValue::number(static_cast<double>(v.tVal->array.size()));
                    return LuaValue::number(0);
                }
                return LuaValue::nullVal();
            }
            case Expr::Kind::Binary: {
                if (e->op == TokKind::And) {
                    LuaValue l = evalExpr(e->lhs, env);
                    return l.isTruthy() ? evalExpr(e->rhs, env) : l;
                }
                if (e->op == TokKind::Or) {
                    LuaValue l = evalExpr(e->lhs, env);
                    return l.isTruthy() ? l : evalExpr(e->rhs, env);
                }
                LuaValue l = evalExpr(e->lhs, env);
                LuaValue r = evalExpr(e->rhs, env);
                return applyBinary(e->op, l, r);
            }
            case Expr::Kind::Field: {
                LuaValue obj = evalExpr(e->lhs, env);
                return getField(obj, e->str);
            }
            case Expr::Kind::Index: {
                LuaValue obj = evalExpr(e->lhs, env);
                LuaValue key = evalExpr(e->rhs, env);
                if (obj.type == LuaValue::Type::Table && obj.tVal) {
                    if (key.type == LuaValue::Type::Number) {
                        size_t idx = static_cast<size_t>(key.nVal);
                        if (idx >= 1 && idx <= obj.tVal->array.size()) return obj.tVal->array[idx - 1];
                        return LuaValue::nullVal();
                    }
                    auto it = obj.tVal->map.find(key.toString());
                    return it != obj.tVal->map.end() ? it->second : LuaValue::nullVal();
                }
                return LuaValue::nullVal();
            }
            case Expr::Kind::Call: {
                LuaValue fn = evalExpr(e->lhs, env);
                std::vector<LuaValue> args;
                args.reserve(e->args.size());
                for (const auto& a : e->args) args.push_back(evalExpr(a, env));
                return invokeFn(fn, args);
            }
            case Expr::Kind::MethodCall: {
                LuaValue obj = evalExpr(e->lhs, env);
                std::vector<LuaValue> args;
                args.reserve(e->args.size());
                for (const auto& a : e->args) args.push_back(evalExpr(a, env));
                return invokeMethod(obj, e->str, args);
            }
        }
        return LuaValue::nullVal();
    }

    LuaValue applyBinary(TokKind op, const LuaValue& l, const LuaValue& r) {
        if (l.type == LuaValue::Type::Vec3 && r.type == LuaValue::Type::Vec3) {
            if (op == TokKind::Plus) return LuaValue::vec3(l.v3Val + r.v3Val);
            if (op == TokKind::Minus) return LuaValue::vec3(l.v3Val - r.v3Val);
        }
        if (l.type == LuaValue::Type::Vec3 && r.type == LuaValue::Type::Number && op == TokKind::Star) {
            return LuaValue::vec3(l.v3Val * static_cast<float>(r.nVal));
        }
        if (op == TokKind::DotDot) {
            return LuaValue::string(l.toString() + r.toString());
        }
        switch (op) {
            case TokKind::Plus: return LuaValue::number(l.nVal + r.nVal);
            case TokKind::Minus: return LuaValue::number(l.nVal - r.nVal);
            case TokKind::Star: return LuaValue::number(l.nVal * r.nVal);
            case TokKind::Slash: return LuaValue::number(r.nVal != 0.0 ? l.nVal / r.nVal : 0.0);
            case TokKind::Percent: return LuaValue::number(r.nVal != 0.0 ? std::fmod(l.nVal, r.nVal) : 0.0);
            case TokKind::Caret: return LuaValue::number(std::pow(l.nVal, r.nVal));
            case TokKind::Eq: return LuaValue::boolean(valuesEqual(l, r));
            case TokKind::Neq: return LuaValue::boolean(!valuesEqual(l, r));
            case TokKind::Lt: return LuaValue::boolean(l.nVal < r.nVal);
            case TokKind::Le: return LuaValue::boolean(l.nVal <= r.nVal);
            case TokKind::Gt: return LuaValue::boolean(l.nVal > r.nVal);
            case TokKind::Ge: return LuaValue::boolean(l.nVal >= r.nVal);
            default: return LuaValue::nullVal();
        }
    }

    bool valuesEqual(const LuaValue& a, const LuaValue& b) {
        if (a.type != b.type) return false;
        switch (a.type) {
            case LuaValue::Type::Null: return true;
            case LuaValue::Type::Bool: return a.bVal == b.bVal;
            case LuaValue::Type::Number: return a.nVal == b.nVal;
            case LuaValue::Type::String: return a.sVal == b.sVal;
            case LuaValue::Type::Instance: return a.iVal == b.iVal;
            default: return false;
        }
    }

    LuaValue invokeFn(const LuaValue& fn, const std::vector<LuaValue>& args) {
        if (fn.type == LuaValue::Type::NativeFn && fn.fnVal) {
            resetSteps();
            return fn.fnVal(args);
        }
        if (fn.type == LuaValue::Type::Closure && fn.cVal) {
            return callClosure(fn.cVal, args);
        }
        throw std::runtime_error("Attempt to call a non-function value");
    }

    LuaValue getField(const LuaValue& obj, const std::string& field) {
        if (obj.type == LuaValue::Type::Table && obj.tVal) {
            auto it = obj.tVal->map.find(field);
            return it != obj.tVal->map.end() ? it->second : LuaValue::nullVal();
        }
        if (obj.type == LuaValue::Type::Vec3) {
            if (field == "X" || field == "x") return LuaValue::number(obj.v3Val.x);
            if (field == "Y" || field == "y") return LuaValue::number(obj.v3Val.y);
            if (field == "Z" || field == "z") return LuaValue::number(obj.v3Val.z);
            if (field == "Magnitude") return LuaValue::number(obj.v3Val.length());
            if (field == "Unit") return LuaValue::vec3(obj.v3Val.normalized());
            return LuaValue::nullVal();
        }
        if (obj.type == LuaValue::Type::Color3) {
            if (field == "R" || field == "r") return LuaValue::number(obj.colVal.r);
            if (field == "G" || field == "g") return LuaValue::number(obj.colVal.g);
            if (field == "B" || field == "b") return LuaValue::number(obj.colVal.b);
            return LuaValue::nullVal();
        }
        if (obj.type == LuaValue::Type::Instance && obj.iVal) {
            auto inst = obj.iVal;
            if (field == "Name") return LuaValue::string(inst->name());
            if (field == "ClassName") return LuaValue::string(inst->className());
            if (field == "Parent") return inst->parent() ? LuaValue::instance(inst->parent()) : LuaValue::nullVal();

            if (auto p = std::dynamic_pointer_cast<Part>(inst)) {
                if (field == "Position") return LuaValue::vec3(p->position);
                if (field == "Size") return LuaValue::vec3(p->size);
                if (field == "Rotation") return LuaValue::vec3(p->rotation);
                if (field == "Velocity") return LuaValue::vec3(p->velocity);
                if (field == "Color") return LuaValue::color3(p->color);
                if (field == "Transparency") return LuaValue::number(p->transparency);
                if (field == "Anchored") return LuaValue::boolean(p->anchored);
                if (field == "CanCollide") return LuaValue::boolean(p->canCollide);
                if (field == "IsKillBrick") return LuaValue::boolean(p->isKillBrick);
                if (field == "Touched") {
                    auto sig = std::make_shared<LuaSignalObj>();
                    sig->connectFn = [this, p](const std::shared_ptr<LuaClosure>& cl) {
                        p->touched.connect([this, cl](InstancePtr hit) {
                            try { callClosure(cl, {LuaValue::instance(hit)}); } catch (...) {}
                        });
                    };
                    return LuaValue::signal(sig);
                }
            }
            if (auto l = std::dynamic_pointer_cast<Lighting>(inst)) {
                if (field == "ClockTime") return LuaValue::number(l->clockTime);
                if (field == "Brightness") return LuaValue::number(l->brightness);
            }
            if (auto pl = std::dynamic_pointer_cast<Player>(inst)) {
                if (field == "UserId") return LuaValue::number(static_cast<double>(pl->userId));
                if (field == "DisplayName") return LuaValue::string(pl->displayName);
                if (field == "Health") return LuaValue::number(pl->health);
                if (field == "Position") return LuaValue::vec3(pl->position);
            }
            if (auto ps = std::dynamic_pointer_cast<PlayersService>(inst)) {
                if (field == "PlayerAdded") {
                    auto sig = std::make_shared<LuaSignalObj>();
                    sig->connectFn = [this, ps](const std::shared_ptr<LuaClosure>& cl) {
                        ps->playerAdded.connect([this, cl](std::shared_ptr<Player> player) {
                            try { callClosure(cl, {LuaValue::instance(player)}); } catch (...) {}
                        });
                    };
                    return LuaValue::signal(sig);
                }
            }
            if (auto rs = std::dynamic_pointer_cast<RunService>(inst)) {
                if (field == "Heartbeat") {
                    auto sig = std::make_shared<LuaSignalObj>();
                    sig->connectFn = [this, rs](const std::shared_ptr<LuaClosure>& cl) {
                        rs->heartbeat.connect([this, cl](float dt) {
                            try { callClosure(cl, {LuaValue::number(dt)}); } catch (...) {}
                        });
                    };
                    return LuaValue::signal(sig);
                }
            }
            if (auto child = inst->findFirstChild(field)) {
                return LuaValue::instance(child);
            }
        }
        return LuaValue::nullVal();
    }

    void setField(const LuaValue& obj, const std::string& field, LuaValue val) {
        if (obj.type == LuaValue::Type::Table && obj.tVal) {
            obj.tVal->map[field] = std::move(val);
            return;
        }
        if (obj.type == LuaValue::Type::Instance && obj.iVal) {
            auto inst = obj.iVal;
            if (field == "Name") { inst->setName(val.toString()); return; }
            if (field == "Parent") { inst->setParent(val.type == LuaValue::Type::Instance ? val.iVal : nullptr); return; }

            if (auto p = std::dynamic_pointer_cast<Part>(inst)) {
                if (field == "Position" && val.type == LuaValue::Type::Vec3) { p->position = val.v3Val; return; }
                if (field == "Size" && val.type == LuaValue::Type::Vec3) { p->size = val.v3Val; return; }
                if (field == "Rotation" && val.type == LuaValue::Type::Vec3) { p->rotation = val.v3Val; return; }
                if (field == "Velocity" && val.type == LuaValue::Type::Vec3) { p->velocity = val.v3Val; return; }
                if (field == "Color" && val.type == LuaValue::Type::Color3) { p->color = val.colVal; return; }
                if (field == "Transparency") { p->transparency = static_cast<float>(val.nVal); return; }
                if (field == "Anchored") { p->anchored = val.isTruthy(); return; }
                if (field == "CanCollide") { p->canCollide = val.isTruthy(); return; }
                if (field == "IsKillBrick") { p->isKillBrick = val.isTruthy(); return; }
            }
            if (auto l = std::dynamic_pointer_cast<Lighting>(inst)) {
                if (field == "ClockTime") { l->clockTime = static_cast<float>(val.nVal); return; }
                if (field == "Brightness") { l->brightness = static_cast<float>(val.nVal); return; }
            }
            if (auto pl = std::dynamic_pointer_cast<Player>(inst)) {
                if (field == "Health") { pl->health = static_cast<float>(val.nVal); return; }
                if (field == "Position" && val.type == LuaValue::Type::Vec3) { pl->position = val.v3Val; return; }
            }
        }
    }

    LuaValue invokeMethod(const LuaValue& obj, const std::string& method, const std::vector<LuaValue>& args) {
        if (obj.type == LuaValue::Type::Signal && obj.sigVal) {
            if (method == "Connect" && !args.empty() && args[0].type == LuaValue::Type::Closure) {
                obj.sigVal->connectFn(args[0].cVal);
                return LuaValue::nullVal();
            }
        }
        if (obj.type == LuaValue::Type::Vec3) {
            if (method == "Dot" && !args.empty() && args[0].type == LuaValue::Type::Vec3) {
                return LuaValue::number(obj.v3Val.dot(args[0].v3Val));
            }
            if (method == "Cross" && !args.empty() && args[0].type == LuaValue::Type::Vec3) {
                return LuaValue::vec3(obj.v3Val.cross(args[0].v3Val));
            }
        }
        if (obj.type == LuaValue::Type::Instance && obj.iVal) {
            auto inst = obj.iVal;
            if (method == "FindFirstChild" && !args.empty()) {
                bool rec = args.size() > 1 && args[1].isTruthy();
                auto found = inst->findFirstChild(args[0].toString(), rec);
                return found ? LuaValue::instance(found) : LuaValue::nullVal();
            }
            if (method == "GetChildren") {
                auto t = std::make_shared<LuaTable>();
                for (const auto& c : inst->children()) t->array.push_back(LuaValue::instance(c));
                return LuaValue::table(t);
            }
            if (method == "Clone") {
                return LuaValue::instance(inst->clone());
            }
            if (method == "Destroy") {
                inst->destroy();
                return LuaValue::nullVal();
            }
            if (method == "IsA" && !args.empty()) {
                return LuaValue::boolean(inst->isA(args[0].toString()));
            }
            if (auto dm = std::dynamic_pointer_cast<DataModel>(inst)) {
                if (method == "GetService" && !args.empty()) {
                    auto svc = dm->getService(args[0].toString());
                    return svc ? LuaValue::instance(svc) : LuaValue::nullVal();
                }
            }
            if (auto ps = std::dynamic_pointer_cast<PlayersService>(inst)) {
                if (method == "GetPlayers") {
                    auto t = std::make_shared<LuaTable>();
                    for (const auto& p : ps->getPlayers()) t->array.push_back(LuaValue::instance(p));
                    return LuaValue::table(t);
                }
            }
        }
        if (obj.type == LuaValue::Type::Table && obj.tVal) {
            auto it = obj.tVal->map.find(method);
            if (it != obj.tVal->map.end()) {
                std::vector<LuaValue> fullArgs;
                fullArgs.push_back(obj);
                fullArgs.insert(fullArgs.end(), args.begin(), args.end());
                return invokeFn(it->second, fullArgs);
            }
        }
        return LuaValue::nullVal();
    }
};

std::shared_ptr<LuaEnv> createStandardEnv(LuauVM* vm, const InstancePtr& scriptInst) {
    auto env = std::make_shared<LuaEnv>();
    auto dm = vm->dataModel();

    env->define("game", LuaValue::instance(dm));
    env->define("workspace", LuaValue::instance(dm->workspace));
    if (scriptInst) env->define("script", LuaValue::instance(scriptInst));

    env->define("print", LuaValue::nativeFn([vm](const std::vector<LuaValue>& args) {
        std::ostringstream oss;
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0) oss << "\t";
            oss << args[i].toString();
        }
        vm->emitLog(LogLevel::Info, oss.str());
        return LuaValue::nullVal();
    }));

    env->define("warn", LuaValue::nativeFn([vm](const std::vector<LuaValue>& args) {
        std::ostringstream oss;
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0) oss << "\t";
            oss << args[i].toString();
        }
        vm->emitLog(LogLevel::Warn, oss.str());
        return LuaValue::nullVal();
    }));

    env->define("tostring", LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        return LuaValue::string(args.empty() ? "nil" : args[0].toString());
    }));

    env->define("tonumber", LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        if (args.empty()) return LuaValue::nullVal();
        if (args[0].type == LuaValue::Type::Number) return args[0];
        try { return LuaValue::number(std::stod(args[0].toString())); } catch (...) { return LuaValue::nullVal(); }
    }));

    env->define("pairs", LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        return args.empty() ? LuaValue::nullVal() : args[0];
    }));
    env->define("ipairs", LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        return args.empty() ? LuaValue::nullVal() : args[0];
    }));

    auto waitFn = LuaValue::nativeFn([vm](const std::vector<LuaValue>& args) {
        double sec = args.empty() ? 0.016 : std::max(0.01, args[0].nVal);
        if (!vm->waitSeconds(sec)) throw StopSignal{};
        return LuaValue::number(sec);
    });
    env->define("wait", waitFn);

    auto taskTbl = std::make_shared<LuaTable>();
    taskTbl->map["wait"] = waitFn;
    env->define("task", LuaValue::table(taskTbl));

    // Vector3
    auto vec3Tbl = std::make_shared<LuaTable>();
    vec3Tbl->map["new"] = LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        float x = args.size() > 0 ? static_cast<float>(args[0].nVal) : 0.0f;
        float y = args.size() > 1 ? static_cast<float>(args[1].nVal) : 0.0f;
        float z = args.size() > 2 ? static_cast<float>(args[2].nVal) : 0.0f;
        return LuaValue::vec3({x, y, z});
    });
    env->define("Vector3", LuaValue::table(vec3Tbl));

    // Color3
    auto colTbl = std::make_shared<LuaTable>();
    colTbl->map["fromRGB"] = LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        int r = args.size() > 0 ? static_cast<int>(args[0].nVal) : 255;
        int g = args.size() > 1 ? static_cast<int>(args[1].nVal) : 255;
        int b = args.size() > 2 ? static_cast<int>(args[2].nVal) : 255;
        return LuaValue::color3(Color3::fromRGB(r, g, b));
    });
    colTbl->map["new"] = LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        float r = args.size() > 0 ? static_cast<float>(args[0].nVal) : 1.0f;
        float g = args.size() > 1 ? static_cast<float>(args[1].nVal) : 1.0f;
        float b = args.size() > 2 ? static_cast<float>(args[2].nVal) : 1.0f;
        return LuaValue::color3({r, g, b});
    });
    env->define("Color3", LuaValue::table(colTbl));

    // CFrame
    auto cfTbl = std::make_shared<LuaTable>();
    cfTbl->map["new"] = LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        float x = args.size() > 0 ? static_cast<float>(args[0].nVal) : 0.0f;
        float y = args.size() > 1 ? static_cast<float>(args[1].nVal) : 0.0f;
        float z = args.size() > 2 ? static_cast<float>(args[2].nVal) : 0.0f;
        return LuaValue::cframe(CFrame({x, y, z}));
    });
    env->define("CFrame", LuaValue::table(cfTbl));

    // Instance.new
    auto instTbl = std::make_shared<LuaTable>();
    instTbl->map["new"] = LuaValue::nativeFn([](const std::vector<LuaValue>& args) {
        if (args.empty()) return LuaValue::nullVal();
        auto obj = DataModel::createInstance(args[0].toString());
        if (args.size() > 1 && args[1].type == LuaValue::Type::Instance) {
            obj->setParent(args[1].iVal);
        }
        return LuaValue::instance(obj);
    });
    env->define("Instance", LuaValue::table(instTbl));

    // math library
    auto mathTbl = std::make_shared<LuaTable>();
    mathTbl->map["pi"] = LuaValue::number(3.14159265358979323846);
    mathTbl->map["sin"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.empty() ? 0 : std::sin(a[0].nVal)); });
    mathTbl->map["cos"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.empty() ? 0 : std::cos(a[0].nVal)); });
    mathTbl->map["abs"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.empty() ? 0 : std::fabs(a[0].nVal)); });
    mathTbl->map["sqrt"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.empty() ? 0 : std::sqrt(std::max(0.0, a[0].nVal))); });
    mathTbl->map["floor"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.empty() ? 0 : std::floor(a[0].nVal)); });
    mathTbl->map["ceil"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.empty() ? 0 : std::ceil(a[0].nVal)); });
    mathTbl->map["min"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.size() >= 2 ? std::min(a[0].nVal, a[1].nVal) : 0); });
    mathTbl->map["max"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.size() >= 2 ? std::max(a[0].nVal, a[1].nVal) : 0); });
    mathTbl->map["rad"] = LuaValue::nativeFn([](const auto& a) { return LuaValue::number(a.empty() ? 0 : a[0].nVal * 3.141592653589793 / 180.0); });
    mathTbl->map["random"] = LuaValue::nativeFn([](const auto& a) {
        if (a.size() >= 2) {
            int lo = static_cast<int>(a[0].nVal), hi = static_cast<int>(a[1].nVal);
            return LuaValue::number(lo + (std::rand() % std::max(1, hi - lo + 1)));
        }
        return LuaValue::number(static_cast<double>(std::rand()) / static_cast<double>(RAND_MAX));
    });
    env->define("math", LuaValue::table(mathTbl));

    // table library
    auto tableTbl = std::make_shared<LuaTable>();
    tableTbl->map["insert"] = LuaValue::nativeFn([](const auto& a) {
        if (a.size() >= 2 && a[0].type == LuaValue::Type::Table && a[0].tVal) {
            a[0].tVal->array.push_back(a[1]);
        }
        return LuaValue::nullVal();
    });
    env->define("table", LuaValue::table(tableTbl));

    return env;
}

} // namespace

LuauVM::LuauVM(std::shared_ptr<DataModel> dm) : dm_(std::move(dm)) {}

LuauVM::~LuauVM() {
    stopAll();
}

void LuauVM::setLogCallback(std::function<void(LogLevel, const std::string&)> cb) {
    std::lock_guard<std::mutex> lk(logMutex_);
    logCb_ = std::move(cb);
}

void LuauVM::emitLog(LogLevel level, const std::string& msg) {
    std::function<void(LogLevel, const std::string&)> cb;
    {
        std::lock_guard<std::mutex> lk(logMutex_);
        logs_.push_back({level, msg});
        if (logs_.size() > 500) logs_.erase(logs_.begin());
        cb = logCb_;
    }
    if (cb) cb(level, msg);
}

std::vector<LogEntry> LuauVM::getLogs() {
    std::lock_guard<std::mutex> lk(logMutex_);
    return logs_;
}

void LuauVM::clearLogs() {
    std::lock_guard<std::mutex> lk(logMutex_);
    logs_.clear();
}

bool LuauVM::executeSync(const std::string& source, const std::string& chunkName, InstancePtr scriptInst, std::string* errorOut) {
    try {
        Lexer lex(source);
        auto toks = lex.tokenize();
        Parser parser(std::move(toks));
        auto stmts = parser.parseProgram();
        auto env = createStandardEnv(this, scriptInst);
        Evaluator eval(this, env);
        eval.execBlock(stmts, env);
        return true;
    } catch (const StopSignal&) {
        return true;
    } catch (const std::exception& ex) {
        std::string err = "[" + chunkName + "] " + ex.what();
        emitLog(LogLevel::Error, err);
        if (errorOut) *errorOut = err;
        return false;
    }
}

void LuauVM::startAllScripts() {
    stopAll();
    stopping_.store(false);
    {
        std::lock_guard<std::mutex> lk(vmMutex_);
        simTime_ = 0.0;
    }

    auto collectScripts = [&](const InstancePtr& root) {
        for (const auto& desc : root->getDescendants()) {
            if (auto sc = std::dynamic_pointer_cast<Script>(desc)) {
                if (!sc->disabled && !sc->source.empty()) {
                    spawnScriptThread(sc);
                }
            }
        }
    };
    collectScripts(dm_->workspace);
    collectScripts(dm_->serverScriptService);
}

void LuauVM::spawnScriptThread(const std::shared_ptr<Script>& script) {
    scriptThreads_.emplace_back([this, script]() {
        std::unique_lock<std::mutex> lk(vmMutex_);
        try {
            Lexer lex(script->source);
            auto toks = lex.tokenize();
            Parser parser(std::move(toks));
            auto stmts = parser.parseProgram();
            auto env = createStandardEnv(this, script);
            Evaluator eval(this, env);
            lk.unlock();
            // Acquire lock around execution; waitSeconds releases/reacquires via its own lock
            eval.execBlock(stmts, env);
        } catch (const StopSignal&) {
        } catch (const std::exception& ex) {
            emitLog(LogLevel::Error, "[" + script->name() + "] " + ex.what());
        }
    });
}

bool LuauVM::waitSeconds(double seconds) {
    std::unique_lock<std::mutex> lk(vmMutex_);
    double target = simTime_ + seconds;
    cv_.wait(lk, [&]() { return stopping_.load() || simTime_ >= target; });
    return !stopping_.load();
}

void LuauVM::step(float dt) {
    {
        std::lock_guard<std::mutex> lk(vmMutex_);
        simTime_ += dt;
    }
    cv_.notify_all();
}

void LuauVM::stopAll() {
    stopping_.store(true);
    cv_.notify_all();
    for (auto& t : scriptThreads_) {
        if (t.joinable()) t.join();
    }
    scriptThreads_.clear();
    for (auto& c : signalConnections_) c.disconnect();
    signalConnections_.clear();
}

} // namespace rubix
