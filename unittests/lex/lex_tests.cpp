// Runs the copied parser's own checks. This file is not a copy: cpp_codetools' version runs more suites.
#include "test_util.h"

TEST(Lex, LexerBase) { runLexerBaseTests(); }
TEST(Lex, Json5Lexer) { runJson5LexerTests(); }
TEST(Lex, Json5Parser) { runJson5ParserTests(); }
