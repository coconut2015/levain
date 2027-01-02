/*
 * Copyright (c) 2026, Heng Yuan
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#pragma once

#include "levain_parser.hpp"
#include "node.hpp"
#include "syntax_error.hpp"
#include "syntax_tree.hpp"

#include <initializer_list>
#include <string>

namespace levain
{
    /**
     * The lexer and the parser of Levain.
     *
     * A new line ends a statement, except inside parentheses and brackets, where the lexer is in
     * the state NESTED and skips it. That makes "one statement per line" a rule of the grammar.
     */
    // the compressed parser table of CookCC 1.0 does not work with cookcc-cpp yet, so this uses ecs
    class [[cookcc::option (base = LevainParser, output = "levain_parser.hpp", start = file,
                            parser_table = "ecs")]]
    Grammar : public LevainParser<Grammar>
    {
    public:
        enum class [[cookcc::tokens]]
        Token
        {
            NEWLINE [[cookcc::token_name ("a new line")]],
            DOC [[cookcc::token_name ("a doc comment")]],
            NAME [[cookcc::token_name ("a name")]],
            TYPE [[cookcc::token_name ("a type")]],
            BASIC [[cookcc::token_name ("a type")]],
            CONSTANT [[cookcc::token_name ("a constant")]],
            NUMBER [[cookcc::token_name ("a number")]],
            SIZE [[cookcc::token_name ("a size")]],
            DURATION [[cookcc::token_name ("a time")]],
            STRING [[cookcc::token_name ("a string")]],
            CHARACTER [[cookcc::token_name ("a character")]],
            ASM [[cookcc::token_name ("'@asm'")]],
            ASM_LINE [[cookcc::token_name ("an instruction")]],
            IMPORT [[cookcc::token_name ("'import'")]],
            AS [[cookcc::token_name ("'as'")]],
            FULL_NAME [[cookcc::token_name ("a full name such as bank:transfer/Limits")]],
            CLASS [[cookcc::token_name ("'class'")]],
            INTERFACE [[cookcc::token_name ("'interface'")]],
            PUBLIC [[cookcc::token_name ("'public'")]],
            STATIC [[cookcc::token_name ("'static'")]],
            VIRTUAL [[cookcc::token_name ("'virtual'")]],
            OVERRIDE [[cookcc::token_name ("'override'")]],
            TEMPLATE [[cookcc::token_name ("'template'")]],
            VOID [[cookcc::token_name ("'void'")]],
            THIS [[cookcc::token_name ("'this'")]],
            CONST [[cookcc::token_name ("'const'")]],
            THROW [[cookcc::token_name ("'throw'")]],
            ENUM [[cookcc::token_name ("'enum'")]],
            SWITCH [[cookcc::token_name ("'switch'")]],
            CASE [[cookcc::token_name ("'case'")]],
            DEFAULT [[cookcc::token_name ("'default'")]],
            RETURN [[cookcc::token_name ("'return'")]],
            BREAK [[cookcc::token_name ("'break'")]],
            CONTINUE [[cookcc::token_name ("'continue'")]],
            IF [[cookcc::token_name ("'if'")]],
            ELSE [[cookcc::token_name ("'else'")]],
            FOR [[cookcc::token_name ("'for'")]],
            WHILE [[cookcc::token_name ("'while'")]],
            IN [[cookcc::token_name ("'in'")]],
            TRY [[cookcc::token_name ("'try'")]],
            TRANSACTION [[cookcc::token_name ("'transaction'")]],
            COMPLETE [[cookcc::token_name ("'complete'")]],
            TASKS [[cookcc::token_name ("'tasks'")]],
            WAIT [[cookcc::token_name ("'wait'")]],
            LOCK [[cookcc::token_name ("'synchronized'")]],
            START [[cookcc::token_name ("'start'")]],
            CATCH [[cookcc::token_name ("'catch'")]],
            FINALLY [[cookcc::token_name ("'finally'")]],
            REQUIRES [[cookcc::token_name ("'requires'")]],
            ENSURES [[cookcc::token_name ("'ensures'")]],
            THROWS [[cookcc::token_name ("'throws'")]],
            ONLY [[cookcc::token_name ("'only'")]],
            NEVER [[cookcc::token_name ("'never'")]],
            INVARIANT [[cookcc::token_name ("'invariant'")]],
            FORALL [[cookcc::token_name ("'forall'")]],
            EXISTS [[cookcc::token_name ("'exists'")]],
            AND [[cookcc::token_name ("'and'")]],
            OR [[cookcc::token_name ("'or'")]],
            NOT [[cookcc::token_name ("'not'")]],
            AMPERSAND [[cookcc::token_name ("'&'")]],
            TRUE [[cookcc::token_name ("'true'")]],
            FALSE [[cookcc::token_name ("'false'")]],
            NULL_VALUE [[cookcc::token_name ("'null'")]],
            FAT_ARROW [[cookcc::token_name ("'=>'")]],
            EQ [[cookcc::token_name ("'=='")]],
            NE [[cookcc::token_name ("'!='")]],
            LE [[cookcc::token_name ("'<='")]],
            GE [[cookcc::token_name ("'>='")]],
            LT [[cookcc::token_name ("'<'")]],
            GT [[cookcc::token_name ("'>'")]],
            ADD_ASSIGN [[cookcc::token_name ("'+='")]],
            SUB_ASSIGN [[cookcc::token_name ("'-='")]],
            MUL_ASSIGN [[cookcc::token_name ("'*='")]],
            DIV_ASSIGN [[cookcc::token_name ("'/='")]],
            MOD_ASSIGN [[cookcc::token_name ("'%='")]],
            ASSIGN [[cookcc::token_name ("'='")]],
            INCREMENT [[cookcc::token_name ("'++'")]],
            DECREMENT [[cookcc::token_name ("'--'")]],
            ADD [[cookcc::token_name ("'+'")]],
            SUB [[cookcc::token_name ("'-'")]],
            MUL [[cookcc::token_name ("'*'")]],
            DIV [[cookcc::token_name ("'/'")]],
            MOD [[cookcc::token_name ("'%'")]],
            BIT_OR [[cookcc::token_name ("'|'")]],
            BIT_XOR [[cookcc::token_name ("'^'")]],
            BIT_NOT [[cookcc::token_name ("'~'")]],
            SHIFT_LEFT [[cookcc::token_name ("'<<'")]],
            SHIFT_RIGHT [[cookcc::token_name ("'>>'")]],
            AND_ASSIGN [[cookcc::token_name ("'&='")]],
            OR_ASSIGN [[cookcc::token_name ("'|='")]],
            XOR_ASSIGN [[cookcc::token_name ("'^='")]],
            LEFT_ASSIGN [[cookcc::token_name ("'<<='")]],
            RIGHT_ASSIGN [[cookcc::token_name ("'>>='")]]
        };

        explicit Grammar (SyntaxTree& tree)
            : m_tree (tree)
            , m_source (tree.getSource ())
        {
            setInput (m_source);
        }

        ////////////////////////////////////////////////////////////////////////
        // Lexer
        ////////////////////////////////////////////////////////////////////////

        // before the names, since they look like some
        [[cookcc::lex (R"("let"|"mut"|"fn"|"struct"|"auto"|"none"|"new"|"->")",
                       state = "INITIAL,NESTED")]]
        void
        badWord ()
        {
            Lexeme lexeme = take ();
            std::string_view word = lexeme.text;
            fail (lexeme, "wrong-word",
                  "there is no '" + std::string (word) + "'; " +
                      (word == "none"                       ? "write 'null'"
                       : word == "struct"                   ? "write 'class'"
                       : word == "new"                      ? "write 'Account (...)'"
                       : word == "fn" || word == "->"
                           ? "the type of the result stands in front, as in 'const int64 size ()'"
                           : "a variable has its type in front, as in 'const int64 count = 1'"));
        }

        // a full name is only in an import, since a: b/c is a name with a division elsewhere
        [[cookcc::lex ("import", token = IMPORT, state = "INITIAL,NESTED")]]
        Lexeme
        beginImport ()
        {
            yyPushLexerState (IN_IMPORT);
            return take ();
        }

        [[cookcc::lex (R"((\n[ \t\r]*{comment}?)*\n[ \t\r]*)", token = NEWLINE,
                       state = "IN_IMPORT")]]
        Lexeme
        endImport ()
        {
            yyPopLexerState ();
            return take ();
        }

        [[cookcc::lex ("as", token = AS, state = "IN_IMPORT")]]
        [[cookcc::lex (R"([a-z][a-zA-Z0-9]*":"([a-z][a-zA-Z0-9]*"/")*[A-Z][a-zA-Z0-9]*)",
                       token = FULL_NAME, state = "IN_IMPORT")]]
        [[cookcc::lex (R"([A-Z]([a-zA-Z0-9]*[a-z][a-zA-Z0-9]*)?)", token = TYPE,
                       state = "IN_IMPORT")]]
        Lexeme
        partOfImport ()
        {
            return take ();
        }

        [[cookcc::lex ("as", state = "INITIAL,NESTED")]]
        void
        badAs ()
        {
            fail (take (), "wrong-syntax", "'as' is a word of the language, and only for an import");
        }

        [[cookcc::lex ("discard", state = "INITIAL,NESTED")]]
        void
        laterWord ()
        {
            Lexeme lexeme = take ();
            fail (lexeme, "not-supported", "'" + std::string (lexeme.text) + "' is not supported yet");
        }

        // blank lines, and lines with only a comment, belong to the end of the line before them
        [[cookcc::shortcut ("comment", R"("//"([^/\n][^\n]*)?)")]]
        [[cookcc::lex (R"((\n[ \t\r]*{comment}?)*\n[ \t\r]*)", token = NEWLINE)]]
        [[cookcc::lex (R"(\n([ \t\r]*\n)*[ \t\r]*)", token = NEWLINE, state = "ASSEMBLY")]]
        [[cookcc::lex (R"("@asm"/[^a-zA-Z0-9_])", token = ASM)]]
        [[cookcc::lex (R"("///"[^\n]*)", token = DOC)]]
        [[cookcc::lex ("class", token = CLASS, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("interface", token = INTERFACE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("public", token = PUBLIC, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("static", token = STATIC, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("virtual", token = VIRTUAL, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("override", token = OVERRIDE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("template", token = TEMPLATE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("void", token = VOID, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("this", token = THIS, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("const", token = CONST, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("throw", token = THROW, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("enum", token = ENUM, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("switch", token = SWITCH, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("case", token = CASE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("default", token = DEFAULT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("return", token = RETURN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("break", token = BREAK, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("continue", token = CONTINUE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("if", token = IF, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("else", token = ELSE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("for", token = FOR, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("while", token = WHILE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("in", token = IN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("try", token = TRY, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("transaction", token = TRANSACTION, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("complete", token = COMPLETE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("synchronized", token = LOCK, state = "INITIAL,NESTED")]]
        // these two are names everywhere else: 'tasks' without a block after it, and 'start' without a call
        [[cookcc::lex (R"("tasks"/[ \t\r]*{comment}?(\n[ \t\r]*{comment}?)*\n[ \t\r]*"{")", token = TASKS)]]
        [[cookcc::lex (R"("tasks"/[ \t]+"within"[ \t(])", token = TASKS)]]
        [[cookcc::lex (R"("wait"/[ \t\r]*{comment}?(\n[ \t\r]*{comment}?)*\n[ \t\r]*"{")", token = WAIT)]]
        [[cookcc::lex (R"("start"/[ ]+("and"|"or")[^a-zA-Z0-9])", token = NAME)]]
        [[cookcc::lex (R"("start"/[ ]+[a-zA-Z])", token = START)]]
        [[cookcc::lex ("catch", token = CATCH, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("finally", token = FINALLY, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("requires", token = REQUIRES, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("ensures", token = ENSURES, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("throws", token = THROWS, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("only", token = ONLY, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("never", token = NEVER, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("invariant", token = INVARIANT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("forall", token = FORALL, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("exists", token = EXISTS, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("and", token = AND, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("or", token = OR, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("not", token = NOT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("true", token = TRUE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("false", token = FALSE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("null", token = NULL_VALUE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'=>'", token = FAT_ARROW, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'=='", token = EQ, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'!='", token = NE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'<='", token = LE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'>='", token = GE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'<'", token = LT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'>'", token = GT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'+='", token = ADD_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'-='", token = SUB_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'*='", token = MUL_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'/='", token = DIV_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'%='", token = MOD_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'='", token = ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'&'", token = AMPERSAND, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'++'", token = INCREMENT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'--'", token = DECREMENT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'+'", token = ADD, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'-'", token = SUB, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'*'", token = MUL, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'/'", token = DIV, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'%'", token = MOD, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'|'", token = BIT_OR, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'^'", token = BIT_XOR, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'~'", token = BIT_NOT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'<<'", token = SHIFT_LEFT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'>>'", token = SHIFT_RIGHT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'&='", token = AND_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'|='", token = OR_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'^='", token = XOR_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'<<='", token = LEFT_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'>>='", token = RIGHT_ASSIGN, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"("bool"|"char"|"int8"|"int16"|"int32"|"int64"|"uint8"|"uint16"|"uint32"|"uint64"|)"
                       R"("float16"|"bfloat16"|"float32"|"float64")", token = BASIC, state = "INITIAL,NESTED")]]
        // the letters of a name tell what it is, so that a type can stand in front of a name
        [[cookcc::lex (R"([a-z][a-zA-Z0-9]*)", token = NAME, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"([A-Z]([a-zA-Z0-9]*[a-z][a-zA-Z0-9]*)?)", token = TYPE,
                       state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"([A-Z][A-Z0-9_]+)", token = CONSTANT, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"([0-9][0-9_]*(\.[0-9][0-9_]*)?)", token = NUMBER, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"(0x[0-9a-fA-F_]+)", token = NUMBER, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"([0-9]+(KB|MB|GB))", token = SIZE, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"([0-9]+(ms|s))", token = DURATION, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"(\"([^\"\\\n]|\\[^\n])*\")", token = STRING, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"(\'([^\'\\\n]|\\[^\n])*\')", token = CHARACTER, state = "INITIAL,NESTED")]]
        Lexeme
        lexeme ()
        {
            return take ();
        }

        // a line of assembly is kept as it is; one that starts with '}' ends the block
        [[cookcc::lex (R"([^ \t\r\n}][^\n]*)", token = ASM_LINE, state = "ASSEMBLY")]]
        Lexeme
        assemblyLine ()
        {
            Lexeme line = take ();
            line.text = line.text.substr (0, line.text.find_last_not_of (" \t\r") + 1);
            return line;
        }

        [[cookcc::lex (R"("}")", state = "ASSEMBLY")]]
        int
        endAssembly ()
        {
            yyPopLexerState ();
            return take ().text[0];
        }

        [[cookcc::lex (R"([ \t\r]+)", state = "ASSEMBLY")]]
        [[cookcc::lex (R"([ \t\r]+|{comment})", state = "INITIAL,IN_IMPORT")]]
        [[cookcc::lex (R"([ \t\r\n]+|"//"[^\n]*)", state = "NESTED")]]
        void
        skip ()
        {
            take ();
        }

        // after the comments, which can be as long
        [[cookcc::lex (R"([^ \t\r\n]+)", state = "IN_IMPORT")]]
        void
        badImport ()
        {
            fail (take (), "wrong-syntax", "write an import as 'import bank:transfer/Limits', and 'as OldLimits' "
                           "after it for another name");
        }

        [[cookcc::lex (R"([(\[])", state = "INITIAL,NESTED")]]
        int
        open ()
        {
            yyPushLexerState (NESTED);
            return take ().text[0];
        }

        [[cookcc::lex (R"([)\]])", state = "NESTED")]]
        int
        close ()
        {
            yyPopLexerState ();
            return take ().text[0];
        }

        // the block after @asm has a state of its own, since assembly is not Levain
        [[cookcc::lex (R"("{")")]]
        int
        openBlock ()
        {
            if (m_beforeAssembly)
            {
                m_beforeAssembly = false;
                yyPushLexerState (ASSEMBLY);
            }
            return take ().text[0];
        }

        [[cookcc::lex (R"([}:,.?@)\]])")]]
        [[cookcc::lex (R"([{}:,.?@;])", state = "NESTED")]]
        int
        symbol ()
        {
            return take ().text[0];
        }

        [[cookcc::lex (R"([0-9][0-9a-zA-Z_]*)", state = "INITIAL,NESTED")]]
        void
        badNumber ()
        {
            Lexeme lexeme = take ();
            fail (lexeme, "wrong-syntax", "'" + std::string (lexeme.text) + "' is not a number");
        }

        [[cookcc::lex (R"("..")", state = "INITIAL,NESTED")]]
        void
        badRange ()
        {
            fail (take (), "wrong-word", "there is no '..'; count with '(int64 i = 0; i < count; ++i)'");
        }

        [[cookcc::lex (R"([a-zA-Z_][a-zA-Z0-9_]*)", state = "INITIAL,NESTED")]]
        void
        badName ()
        {
            Lexeme lexeme = take ();
            fail (lexeme, "wrong-name", "'" + std::string (lexeme.text) + "' is not a name in Levain; write " +
                              "'maxBalance' for variables and functions, 'MaxBalance' for " +
                              "classes and 'MAX_BALANCE' for constants");
        }

        [[cookcc::lex (R"("&&"|"||"|"!")", state = "INITIAL,NESTED")]]
        void
        badLogic ()
        {
            Lexeme lexeme = take ();
            const char* word = lexeme.text == "&&" ? "and" : lexeme.text == "||" ? "or" : "not";
            fail (lexeme, "wrong-word", "there is no '" + std::string (lexeme.text) + "'; write '" + word + "'");
        }

        [[cookcc::lex (R"(";")")]]
        void
        badSemicolon ()
        {
            fail (take (), "wrong-word", "there is no ';'; a statement ends with its line");
        }

        [[cookcc::lex (R"(\")", state = "INITIAL,NESTED")]]
        void
        badString ()
        {
            fail (take (), "wrong-syntax", "the string does not end on its line");
        }

        [[cookcc::lex (R"(.)", state = "INITIAL,NESTED")]]
        void
        badCharacter ()
        {
            Lexeme lexeme = take ();
            if (lexeme.text == "'")
            {
                fail (lexeme, "wrong-syntax", "this character does not end on its line");
            }
            fail (lexeme, "wrong-syntax", "unexpected character '" + std::string (lexeme.text) + "'");
        }

        [[cookcc::lex ("<<EOF>>", token = $, state = "INITIAL,NESTED,ASSEMBLY,IN_IMPORT")]]
        void
        endOfFile ()
        {
            m_last = Lexeme{{}, m_line, m_column};
        }

        ////////////////////////////////////////////////////////////////////////
        // Declarations
        ////////////////////////////////////////////////////////////////////////

        [[cookcc::rule (file, "opt_newline imports declarations", args = (2, 3))]]
        void
        file (Node* imports, Node* declarations)
        {
            m_tree.setRoot (adopt (imports, declarations));
        }

        [[cookcc::rule (imports, "")]]
        Node*
        noImports ()
        {
            return node (NodeKind::File);
        }

        [[cookcc::rule (imports, "imports IMPORT FULL_NAME NEWLINE", args = (1, 3))]]
        Node*
        import (Node* imports, Lexeme name)
        {
            return add (imports, node (NodeKind::Import, name));
        }

        [[cookcc::rule (imports, "imports IMPORT FULL_NAME AS TYPE NEWLINE", args = (1, 3, 5))]]
        Node*
        import (Node* imports, Lexeme name, Lexeme other)
        {
            Node* result = node (NodeKind::Import, name);
            return add (imports, add (result, node (NodeKind::Name, other)));
        }

        [[cookcc::rule (opt_newline, "")]]
        [[cookcc::rule (opt_newline, "NEWLINE")]]
        void
        nothing ()
        {
        }

        [[cookcc::rule (declarations, "")]]
        Node*
        noDeclarations ()
        {
            return node (NodeKind::File);
        }

        // what can stand before a declaration: doc comments and annotations, each on its own line
        [[cookcc::rule (prefix, "")]]
        [[cookcc::rule (marks, "")]]
        [[cookcc::rule (inline_marks, "")]]
        Node*
        noAnnotations ()
        {
            return node (NodeKind::Annotations);
        }

        [[cookcc::rule (declarations, "declarations declaration")]] [[cookcc::rule (
            members, "members member")]] [[cookcc::
                                               rule (interface_members, "interface_members "
                                                                        "interface_"
                                                                        "member")]] [[cookcc::rule (
            enum_values,
            "enum_values enum_value")]] [[cookcc::
                                              rule (prefix, "prefix annotation "
                                                            "NEWLINE")]] [[cookcc::rule (
            marks,
            "marks annotation NEWLINE")]] [[cookcc::
                                                rule (inline_marks, "inline_marks "
                                                                    "annotation")]] [[cookcc::rule (
            parameters, "parameters ',' parameter",
            args = (1, 3))]] [[cookcc::
                                   rule (contracts, "contracts contract NEWLINE")]] [[cookcc::rule (
            type_names, "type_names ',' type_name",
            args =
                (1,
                 3))]] [[cookcc::
                             rule (
                                 statements,
                                 "statements statement")]] [[cookcc::
                                                                 rule (invariants, "invariants "
                                                                                   "invariant "
                                                                                   "NEWLIN"
                                                                                   "E")]] [[cookcc::rule (
            catches,
            "catches catch")]] [[cookcc::
                                     rule (arguments, "arguments ',' argument", args = (1, 3))]] [[cookcc::rule (
            lambda_parameters, "lambda_parameters ',' lambda_parameter",
            args = (1,
                    3))]] [[cookcc::
                                rule (
                                    all_locked, "all_locked ',' locked",
                                    args =
                                        (1,
                                         3))]] [[cookcc::
                                                     rule (
                                                         call_arguments,
                                                         "call_arguments ',' call_argument",
                                                         args =
                                                             (1,
                                                              3))]] [[cookcc::
                                                                          rule (
                                                                              annotation_arguments,
                                                                              "annotation_"
                                                                              "arguments ',' "
                                                                              "annotation_argument",
                                                                              args = (1, 3))]]
        Node*
        append (Node* list, Node* item)
        {
            return add (list, item);
        }

        [[cookcc::rule (prefix, "prefix DOC NEWLINE")]]
        Node*
        doc (Node* prefix, Lexeme text)
        {
            return add (prefix, node (NodeKind::Doc, text));
        }

        // the types that the class or function below it leaves open
        [[cookcc::rule (prefix, "prefix TEMPLATE LT template_parameters GT NEWLINE", args = (1, 2, 4))]]
        [[cookcc::rule (prefix, "prefix TEMPLATE LT open_parameters SHIFT_RIGHT NEWLINE", args = (1, 2, 4))]]
        Node*
        templateLine (Node* prefix, Lexeme word, Node* parameters)
        {
            requireNoTemplate (prefix, "one 'template' is enough");
            parameters->lexeme = word;
            return add (prefix, parameters);
        }

        [[cookcc::rule (template_parameters, "template_parameter")]]
        Node*
        firstTemplateParameter (Node* parameter)
        {
            return node (NodeKind::Template, {}, {parameter});
        }

        // a type that has to have an interface
        [[cookcc::rule (template_parameter, "TYPE ':' type_name", args = (1, 3))]]
        Node*
        limitedTemplateParameter (Lexeme name, Node* interface)
        {
            Node* parameter = node (NodeKind::TypeName, name);
            parameter->declaredType = interface;
            return parameter;
        }

        // the last one ends with the first half of the '>>', as in template <K : Comparable<K>>
        [[cookcc::rule (open_parameters, "TYPE ':' TYPE LT type_arguments", args = (1, 3, 5))]]
        Node*
        firstOpenParameter (Lexeme name, Lexeme interface, Node* types)
        {
            return firstTemplateParameter (
                limitedTemplateParameter (name, templateType (interface, types)));
        }

        [[cookcc::rule (open_parameters, "template_parameters ',' TYPE ':' TYPE LT type_arguments",
                        args = (1, 3, 5, 7))]]
        Node*
        openParameter (Node* before, Lexeme name, Lexeme interface, Node* types)
        {
            return add (before, limitedTemplateParameter (name, templateType (interface, types)));
        }

        // a value that is known when compiling
        [[cookcc::rule (template_parameter, "CONST type CONSTANT", args = (2, 3))]]
        Node*
        constantTemplateParameter (Node* type, Lexeme name)
        {
            return node (NodeKind::Parameter, name, {type});
        }

        [[cookcc::rule (template_parameter, "BASIC CONSTANT", args = 1)]]
        Node*
        changingTemplateParameter (Lexeme type)
        {
            fail (type, "missing-const", "nothing can change this, so write 'const' before its type");
        }

        [[cookcc::rule (template_parameter, "CONSTANT")]]
        Node*
        constantTemplateParameter (Lexeme name)
        {
            fail (name, "wrong-name", "'" + std::string (name.text) +
                            "' is a name for a constant; a type is a letter such as 'T' or a word "
                            "such as 'Key', and two of them are 'First' and 'Second'");
        }

        [[cookcc::rule (template_parameters, "template_parameters ',' template_parameter",
                        args = (1, 3))]]
        Node*
        templateParameter (Node* parameters, Node* parameter)
        {
            return add (parameters, parameter);
        }

        [[cookcc::rule (annotation, "'@' NAME", args = 2)]]
        [[cookcc::rule (annotation, "'@' TYPE", args = 2)]]
        [[cookcc::rule (annotation, "'@' DEFAULT", args = 2)]]
        Node*
        annotation (Lexeme name)
        {
            return node (NodeKind::Annotation, name);
        }

        [[cookcc::rule (annotation, "'@' NAME '(' annotation_arguments ')'", args = (2, 4))]]
        [[cookcc::rule (annotation, "'@' TYPE '(' annotation_arguments ')'", args = (2, 4))]]
        [[cookcc::rule (annotation, "'@' DEFAULT '(' annotation_arguments ')'", args = (2, 4))]]
        Node*
        annotation (Lexeme name, Node* arguments)
        {
            return adopt (node (NodeKind::Annotation, name), arguments);
        }

        // the interface of a class
        [[cookcc::rule (annotation_argument, "type_name")]]
        Node*
        typeArgument (Node* name)
        {
            return name;
        }

        [[cookcc::rule (annotation_argument, "ADD")]]
        [[cookcc::rule (annotation_argument, "MUL")]]
        [[cookcc::rule (annotation_argument, "AND")]]
        [[cookcc::rule (annotation_argument, "OR")]]
        Node*
        operatorArgument (Lexeme op)
        {
            return node (NodeKind::Operator, op);
        }

        // 'throws' is no name, since contracts have it too
        [[cookcc::rule (annotation_argument, "THROWS ':' type_name", args = (1, 3))]]
        Node*
        typeArgument (Lexeme name, Node* type)
        {
            return node (NodeKind::Argument, name, {type});
        }

        [[cookcc::rule (annotation_argument, "NAME ':' ADD", args = (1, 3))]]
        [[cookcc::rule (annotation_argument, "NAME ':' MUL", args = (1, 3))]]
        [[cookcc::rule (annotation_argument, "NAME ':' AND", args = (1, 3))]]
        [[cookcc::rule (annotation_argument, "NAME ':' OR", args = (1, 3))]]
        Node*
        operatorArgument (Lexeme name, Lexeme op)
        {
            return node (NodeKind::Argument, name, {node (NodeKind::Operator, op)});
        }

        // 'public', 'static', 'virtual' and 'override'; what they cannot stand before is checked with the declaration
        [[cookcc::rule (modifiers, "")]]
        Node*
        noModifiers ()
        {
            return node (NodeKind::Block);
        }

        [[cookcc::rule (modifiers, "modifiers PUBLIC")]]
        Node*
        publicModifier (Node* modifiers, Lexeme word)
        {
            if (modifiers->isPublic || modifiers->isStatic || modifiers->isVirtual)
            {
                fail (word, "wrong-syntax", "'public' goes first, and only once");
            }
            modifiers->isPublic = true;
            return modifiers;
        }

        [[cookcc::rule (modifiers, "modifiers STATIC")]]
        Node*
        staticModifier (Node* modifiers, Lexeme word)
        {
            if (modifiers->isStatic)
            {
                fail (word, "wrong-syntax", "one 'static' is enough");
            }
            if (modifiers->isVirtual)
            {
                fail (word, "wrong-syntax", NO_OBJECT);
            }
            modifiers->isStatic = true;
            return modifiers;
        }

        [[cookcc::rule (modifiers, "modifiers VIRTUAL")]]
        Node*
        virtualModifier (Node* modifiers, Lexeme word)
        {
            if (modifiers->isStatic)
            {
                fail (word, "wrong-syntax", NO_OBJECT);
            }
            if (modifiers->isVirtual)
            {
                fail (word, "wrong-syntax", "one 'virtual' or 'override' is enough, since what is replaced can be "
                            "replaced again");
            }
            modifiers->isVirtual = true;
            return modifiers;
        }

        [[cookcc::rule (modifiers, "modifiers OVERRIDE")]]
        Node*
        overrideModifier (Node* modifiers, Lexeme word)
        {
            virtualModifier (modifiers, word);
            modifiers->isOverride = true;
            return modifiers;
        }

        [[cookcc::rule (base_class, "")]]
        Node*
        noBaseClass ()
        {
            return nullptr;
        }

        [[cookcc::rule (base_class, "':' type_name", args = 2)]]
        Node*
        baseClass (Node* name)
        {
            return name;
        }

        // the base class and interfaces, or only interfaces
        [[cookcc::rule (base_class, "':' type_name ',' type_names", args = (2, 4))]]
        Node*
        baseClasses (Node* first, Node* others)
        {
            first->next = others->firstChild; // classDeclaration () takes them apart
            return first;
        }

        [[cookcc::rule (declaration, "prefix modifiers CLASS TYPE base_class NEWLINE "
                                     "'{' NEWLINE members '}' NEWLINE",
                        args = (1, 2, 4, 5, 9))]]
        Node*
        classDeclaration (Node* prefix, Node* modifiers, Lexeme name, Node* base, Node* members)
        {
            if (modifiers->isStatic)
            {
                fail (name, "wrong-syntax", "a class cannot be 'static'");
            }
            requireNoVirtual (name, modifiers);
            collectInvariants (members);
            for (Node* member = members->firstChild; member != nullptr; member = member->next)
            {
                if (member->isConstructor && member->lexeme.text != name.text)
                {
                    fail (member->lexeme, "wrong-name",
                          "a constructor has the name of its class, '" + std::string (name.text) +
                              "', and any other function has a type in front of its name");
                }
                if (member->kind == NodeKind::Function && !member->isStatic)
                {
                    addThis (member, name);
                }
            }
            if (base != nullptr && base->next != nullptr)
            {
                Node* first = std::exchange (base->next, nullptr);
                Lexeme word = at (first->lexeme);
                word.text = "implements";
                Node* others = node (NodeKind::Annotation, word);
                others->isVirtual = true;
                while (first != nullptr)
                {
                    Node* next = std::exchange (first->next, nullptr);
                    add (others, first);
                    first = next;
                }
                add (prefix, others);
            }
            Node* result = adopt (node (NodeKind::Class, name, {prefix}), members);
            result->declaredType = base;
            result->isPublic = modifiers->isPublic;
            return result;
        }

        /**
         * Puts the invariants of a class into the contract of a function that nobody can call,
         * since its name is a word of the language.
         */
        void
        collectInvariants (Node* members)
        {
            Node* invariants = node (NodeKind::Contracts);
            Node* comments = node (NodeKind::Annotations); // of all of them
            Node* previous = nullptr;
            for (Node* member = members->firstChild; member != nullptr;)
            {
                Node* next = member->next;
                if (member->kind != NodeKind::Invariant)
                {
                    previous = member;
                    member = next;
                    continue;
                }
                (previous == nullptr ? members->firstChild : previous->next) = next;
                members->lastChild = next == nullptr ? previous : members->lastChild;
                member->next = nullptr;
                adopt (comments, std::exchange (member->firstChild->next, nullptr));
                member->lastChild = member->firstChild;
                add (invariants, member);
                member = next;
            }
            if (invariants->firstChild == nullptr)
            {
                return;
            }
            Lexeme name = at (invariants->firstChild->lexeme);
            name.text = INVARIANT_NAME;
            Node* function = node (NodeKind::Function, name,
                                   {comments, node (NodeKind::Parameters), node (NodeKind::Result),
                                    invariants, node (NodeKind::Block)});
            function->isConst = true;
            add (members, function);
        }

        [[cookcc::rule (other_interfaces, "")]]
        Node*
        noOtherInterfaces ()
        {
            return nullptr;
        }

        [[cookcc::rule (other_interfaces, "':' type_names", args = 2)]]
        Node*
        otherInterfaces (Node* names)
        {
            return names;
        }

        // a class without fields, whose functions have no body
        [[cookcc::rule (declaration, "prefix modifiers INTERFACE TYPE other_interfaces NEWLINE "
                                     "'{' NEWLINE interface_members '}' NEWLINE",
                        args = (1, 2, 4, 5, 9))]]
        Node*
        interfaceDeclaration (Node* prefix, Node* modifiers, Lexeme name, Node* others,
                              Node* members)
        {
            for (const Node* mark = prefix->firstChild; mark != nullptr; mark = mark->next)
            {
                if (mark->kind == NodeKind::Annotation && mark->lexeme.text != "shared" &&
                    mark->lexeme.text != "immutable")
                {
                    fail (mark->lexeme, "wrong-syntax",
                          mark->lexeme.text == "implements"
                              ? "an interface has the functions of others with a ':', "
                                "as in 'interface Clickable : Releasable'"
                              : "an interface has no annotations but '@shared' and '@immutable'");
                }
            }
            if (others != nullptr)
            {
                Lexeme word = at (others->firstChild->lexeme);
                word.text = "implements";
                add (prefix, adopt (node (NodeKind::Annotation, word), others));
            }
            Node* result = classDeclaration (prefix, modifiers, name, nullptr, members);
            result->isAbstract = true;
            for (Node* member = members->firstChild; member != nullptr; member = member->next)
            {
                member->isPublic = result->isPublic;
            }
            return result;
        }

        [[cookcc::rule (interface_members, "")]]
        Node*
        noInterfaceMembers ()
        {
            return node (NodeKind::Block);
        }

        [[cookcc::rule (interface_member, "prefix modifiers VOID signature NEWLINE contracts",
                        args = (1, 2, 4, 6))]]
        Node*
        interfaceProcedure (Node* prefix, Node* modifiers, Node* signature, Node* contracts)
        {
            return makePromise (prefix, modifiers, node (NodeKind::Result), signature, contracts);
        }

        [[cookcc::rule (interface_member, "prefix modifiers type signature NEWLINE contracts",
                        args = (1, 2, 3, 4, 6))]]
        [[cookcc::rule (interface_member, "prefix modifiers reference signature NEWLINE contracts",
                        args = (1, 2, 3, 4, 6))]]
        Node*
        interfaceFunction (Node* prefix, Node* modifiers, Node* type, Node* signature,
                           Node* contracts)
        {
            return makePromise (prefix, modifiers, node (NodeKind::Result, {}, {type}), signature,
                                contracts);
        }

        [[cookcc::rule (interface_member,
                        "prefix modifiers CONST type signature NEWLINE contracts",
                        args = (1, 2, 4, 5, 7))]]
        [[cookcc::rule (interface_member,
                        "prefix modifiers CONST reference signature NEWLINE contracts",
                        args = (1, 2, 4, 5, 7))]]
        Node*
        constInterfaceFunction (Node* prefix, Node* modifiers, Node* type, Node* signature,
                                Node* contracts)
        {
            Node* result = node (NodeKind::Result, {}, {type});
            result->isConst = true;
            return makePromise (prefix, modifiers, result, signature, contracts);
        }

        [[cookcc::rule (interface_member, "interface_member block NEWLINE", args = 1)]]
        Node*
        functionWithBody (Node* function)
        {
            fail (function->lexeme, "wrong-syntax", "a function of an interface has no body, since each class "
                                    "that has the interface writes its own");
        }

        [[cookcc::rule (interface_member, "prefix modifiers type NAME NEWLINE", args = 4)]]
        [[cookcc::rule (interface_member, "prefix modifiers reference NAME NEWLINE", args = 4)]]
        [[cookcc::rule (interface_member, "prefix modifiers CONST type NAME NEWLINE", args = 5)]]
        [[cookcc::rule (interface_member, "prefix modifiers CONST reference NAME NEWLINE",
                        args = 5)]]
        Node*
        fieldOfInterface (Lexeme name)
        {
            fail (name, "wrong-syntax", "an interface has only functions, and no fields");
        }

        [[cookcc::rule (declaration, "prefix modifiers ENUM TYPE number_type NEWLINE "
                                     "'{' NEWLINE enum_values '}' NEWLINE",
                        args = (1, 2, 4, 5, 9))]]
        Node*
        enumDeclaration (Node* prefix, Node* modifiers, Lexeme name, Node* type, Node* values)
        {
            if (modifiers->isStatic)
            {
                fail (name, "wrong-syntax", "an enum cannot be 'static'");
            }
            requireNoTemplate (prefix, "only a class or a function can have a 'template'");
            requireNoVirtual (name, modifiers);
            Node* result = node (NodeKind::Enum, name, {prefix, values});
            result->declaredType = type;
            result->isPublic = modifiers->isPublic;
            return result;
        }

        [[cookcc::rule (number_type, "")]]
        Node*
        noNumberType ()
        {
            return nullptr;
        }

        [[cookcc::rule (number_type, "':' BASIC", args = 2)]]
        Node*
        numberType (Lexeme name)
        {
            return node (NodeKind::TypeName, name);
        }

        [[cookcc::rule (enum_values, "")]]
        Node*
        noEnumValues ()
        {
            return node (NodeKind::Block);
        }

        [[cookcc::rule (enum_value, "prefix CONSTANT NEWLINE", args = (1, 2))]]
        Node*
        enumValue (Node* prefix, Lexeme name)
        {
            return node (NodeKind::EnumValue, name, {prefix});
        }

        [[cookcc::rule (enum_value, "prefix CONSTANT ASSIGN expr NEWLINE", args = (1, 2, 4))]]
        Node*
        enumValue (Node* prefix, Lexeme name, Node* number)
        {
            return node (NodeKind::EnumValue, name, {prefix, number});
        }

        [[cookcc::rule (members, "")]]
        Node*
        noMembers ()
        {
            return node (NodeKind::Block);
        }

        // what holds for each object of the class, but not while one of its functions changes it
        [[cookcc::rule (member, "prefix modifiers INVARIANT expr NEWLINE", args = (1, 2, 3, 4))]]
        Node*
        classInvariant (Node* prefix, Node* modifiers, Lexeme word, Node* condition)
        {
            for (const Node* mark = prefix->firstChild; mark != nullptr; mark = mark->next)
            {
                if (mark->kind != NodeKind::Doc)
                {
                    fail (mark->lexeme, "wrong-syntax", "an invariant has no annotations");
                }
            }
            if (modifiers->isPublic || modifiers->isStatic || modifiers->isVirtual)
            {
                fail (word, "wrong-syntax", "nothing goes in front of 'invariant'");
            }
            return node (NodeKind::Invariant, at (word), {condition, prefix});
        }

        [[cookcc::rule (member, "prefix modifiers type NAME NEWLINE", args = (1, 2, 3, 4))]]
        [[cookcc::rule (member, "prefix modifiers reference NAME NEWLINE", args = (1, 2, 3, 4))]]
        Node*
        field (Node* prefix, Node* modifiers, Node* type, Lexeme name)
        {
            if (modifiers->isStatic)
            {
                fail (name, "wrong-syntax", "a 'static' field has to be 'const' for now, with a name such as "
                            "'MAX_BALANCE'");
            }
            requireNoVirtual (name, modifiers);
            requireNoTemplate (prefix, "only a class or a function can have a 'template'");
            Node* result = node (NodeKind::Field, name, {prefix, type});
            result->isPublic = modifiers->isPublic;
            return result;
        }

        [[cookcc::rule (member, "prefix modifiers CONST reference NAME NEWLINE",
                        args = (1, 2, 4, 5))]]
        [[cookcc::rule (member, "prefix modifiers CONST type NAME NEWLINE",
                        args = (1, 2, 4, 5))]]
        Node*
        constField (Node* prefix, Node* modifiers, Node* type, Lexeme name)
        {
            Node* result = field (prefix, modifiers, type, name);
            result->isConst = true;
            return result;
        }

        [[cookcc::rule (member, "prefix modifiers CONST type CONSTANT ASSIGN expr NEWLINE",
                        args = (1, 2, 4, 5, 7))]]
        Node*
        constant (Node* prefix, Node* modifiers, Node* type, Lexeme name, Node* value)
        {
            if (!modifiers->isStatic)
            {
                fail (name, "wrong-syntax", "a constant belongs to its class, so write 'static const'");
            }
            requireNoTemplate (prefix, "only a class or a function can have a 'template'");
            Node* result = node (NodeKind::Const, name, {prefix, type, value});
            result->isPublic = modifiers->isPublic;
            return result;
        }

        [[cookcc::rule (member, "prefix modifiers VOID signature NEWLINE contracts block NEWLINE",
                        args = (1, 2, 4, 6, 7))]]
        Node*
        procedure (Node* prefix, Node* modifiers, Node* signature, Node* contracts, Node* body)
        {
            return makeFunction (prefix, modifiers, node (NodeKind::Result), signature, contracts,
                                 body);
        }

        [[cookcc::rule (member, "prefix modifiers type signature NEWLINE contracts block NEWLINE",
                        args = (1, 2, 3, 4, 6, 7))]]
        [[cookcc::rule (member, "prefix modifiers reference signature NEWLINE contracts block NEWLINE",
                        args = (1, 2, 3, 4, 6, 7))]]
        Node*
        function (Node* prefix, Node* modifiers, Node* type, Node* signature, Node* contracts,
                  Node* body)
        {
            return makeFunction (prefix, modifiers, node (NodeKind::Result, {}, {type}), signature,
                                 contracts, body);
        }

        [[cookcc::rule (member, "prefix modifiers CONST type signature NEWLINE "
                                "contracts block NEWLINE",
                        args = (1, 2, 4, 5, 7, 8))]]
        [[cookcc::rule (member, "prefix modifiers CONST reference signature NEWLINE "
                                "contracts block NEWLINE",
                        args = (1, 2, 4, 5, 7, 8))]]
        Node*
        constFunction (Node* prefix, Node* modifiers, Node* type, Node* signature,
                       Node* contracts, Node* body)
        {
            Node* result = node (NodeKind::Result, {}, {type});
            result->isConst = true;
            return makeFunction (prefix, modifiers, result, signature, contracts, body);
        }

        // it has the name of its class
        [[cookcc::rule (member, "prefix modifiers TYPE '(' opt_parameters ')' base_call NEWLINE "
                                "contracts block NEWLINE",
                        args = (1, 2, 3, 5, 7, 9, 10))]]
        Node*
        constructor (Node* prefix, Node* modifiers, Lexeme name, Node* parameters, Node* base,
                     Node* contracts, Node* body)
        {
            if (modifiers->isStatic || modifiers->isVirtual)
            {
                fail (name, "wrong-syntax", "only 'public' can stand before a constructor");
            }
            requireNoTemplate (prefix, "a constructor has no 'template' of its own");
            Node* function = node (NodeKind::Function, name,
                                   {prefix, parameters, node (NodeKind::Result), contracts, body});
            function->isPublic = modifiers->isPublic;
            function->isStatic = true;
            function->isConstructor = true;
            function->declaredType = base;
            return function;
        }

        [[cookcc::rule (base_call, "")]]
        Node*
        noBaseCall ()
        {
            return nullptr;
        }

        [[cookcc::rule (base_call, "':' type_name '(' ')'", args = 2)]]
        Node*
        baseCall (Node* name)
        {
            return node (NodeKind::Call, {}, {name});
        }

        [[cookcc::rule (base_call, "':' type_name '(' call_arguments ')'", args = (2, 4))]]
        Node*
        baseCall (Node* name, Node* arguments)
        {
            return adopt (node (NodeKind::Call, {}, {name}), arguments);
        }

        // a function that other classes have to write
        [[cookcc::rule (member, "prefix modifiers VOID abstract_signature NEWLINE contracts",
                        args = (1, 2, 4, 6))]]
        Node*
        abstractProcedure (Node* prefix, Node* modifiers, Node* signature, Node* contracts)
        {
            return makeFunction (prefix, modifiers, node (NodeKind::Result), signature, contracts,
                                 node (NodeKind::Block));
        }

        [[cookcc::rule (member, "prefix modifiers type abstract_signature NEWLINE contracts",
                        args = (1, 2, 3, 4, 6))]]
        [[cookcc::rule (member, "prefix modifiers reference abstract_signature NEWLINE contracts",
                        args = (1, 2, 3, 4, 6))]]
        Node*
        abstractFunction (Node* prefix, Node* modifiers, Node* type, Node* signature,
                          Node* contracts)
        {
            return makeFunction (prefix, modifiers, node (NodeKind::Result, {}, {type}), signature,
                                 contracts, node (NodeKind::Block));
        }

        [[cookcc::rule (member, "prefix modifiers CONST type abstract_signature NEWLINE contracts",
                        args = (1, 2, 4, 5, 7))]]
        [[cookcc::rule (member, "prefix modifiers CONST reference abstract_signature NEWLINE "
                                "contracts",
                        args = (1, 2, 4, 5, 7))]]
        Node*
        constAbstractFunction (Node* prefix, Node* modifiers, Node* type, Node* signature,
                               Node* contracts)
        {
            Node* result = node (NodeKind::Result, {}, {type});
            result->isConst = true;
            return makeFunction (prefix, modifiers, result, signature, contracts,
                                 node (NodeKind::Block));
        }

        [[cookcc::rule (abstract_signature, "signature ASSIGN NUMBER", args = (1, 3))]]
        Node*
        abstractSignature (Node* signature, Lexeme number)
        {
            if (number.text != "0")
            {
                fail (number, "wrong-syntax", "only '= 0' can be here, for a function that other classes write");
            }
            signature->isAbstract = true;
            return signature;
        }

        [[cookcc::rule (signature, "NAME '(' opt_parameters ')'", args = (1, 3))]]
        Node*
        signature (Lexeme name, Node* parameters)
        {
            return node (NodeKind::Function, name, {parameters});
        }

        [[cookcc::rule (signature, "NAME '(' opt_parameters ')' CONST", args = (1, 3))]]
        Node*
        constSignature (Lexeme name, Node* parameters)
        {
            Node* result = signature (name, parameters);
            result->isConst = true;
            return result;
        }

        [[cookcc::rule (opt_parameters, "")]]
        Node*
        noParameters ()
        {
            return node (NodeKind::Parameters);
        }

        [[cookcc::rule (parameters, "parameter")]]
        Node*
        firstParameter (Node* parameter)
        {
            return node (NodeKind::Parameters, {}, {parameter});
        }

        [[cookcc::rule (parameter, "inline_marks type NAME")]]
        Node*
        parameter (Node* annotations, Node* type, Lexeme name)
        {
            return node (NodeKind::Parameter, name, {annotations, type});
        }

        [[cookcc::rule (parameter, "inline_marks CONST type NAME", args = (1, 3, 4))]]
        [[cookcc::rule (lambda_parameter, "marks CONST type NAME", args = (1, 3, 4))]]
        Node*
        constParameter (Node* annotations, Node* type, Lexeme name)
        {
            Node* result = parameter (annotations, type, name);
            result->isConst = true;
            return result;
        }

        // a function: 'const bool (const T, const T) less' has two parameters and a result
        [[cookcc::rule (parameter, "inline_marks type '(' function_parameters ')' NAME",
                        args = (1, 2, 4, 6))]]
        Node*
        functionParameter (Node* annotations, Node* result, Node* parameters, Lexeme name)
        {
            Node* type = node (NodeKind::FunctionType, {},
                               {node (NodeKind::Result, {}, {result}), parameters});
            return node (NodeKind::Parameter, name, {annotations, type});
        }

        [[cookcc::rule (parameter, "inline_marks CONST type '(' function_parameters ')' NAME",
                        args = (1, 3, 5, 7))]]
        Node*
        constFunctionParameter (Node* annotations, Node* result, Node* parameters, Lexeme name)
        {
            Node* parameter = functionParameter (annotations, result, parameters, name);
            parameter->lastChild->firstChild->isConst = true;
            return parameter;
        }

        [[cookcc::rule (function_parameters, "")]]
        Node*
        noFunctionParameters ()
        {
            return node (NodeKind::Parameters);
        }

        [[cookcc::rule (function_parameters, "function_types")]]
        Node*
        functionParameters (Node* types)
        {
            return types;
        }

        [[cookcc::rule (function_types, "CONST type", args = 2)]]
        Node*
        firstFunctionType (Node* type)
        {
            return node (NodeKind::Parameters, {}, {type});
        }

        [[cookcc::rule (function_types, "function_types ',' CONST type", args = (1, 4))]]
        Node*
        nextFunctionType (Node* types, Node* type)
        {
            return add (types, type);
        }

        ////////////////////////////////////////////////////////////////////////
        // Contracts
        ////////////////////////////////////////////////////////////////////////

        [[cookcc::rule (contracts, "")]]
        Node*
        noContracts ()
        {
            return node (NodeKind::Contracts);
        }

        [[cookcc::rule (contract, "REQUIRES expr")]]
        Node*
        requiresClause (Lexeme word, Node* condition)
        {
            return node (NodeKind::Requires, at (word), {condition});
        }

        // the kind of the error comes after the condition in the tree
        [[cookcc::rule (contract, "REQUIRES '(' NAME type_name ')' expr", args = (1, 3, 4, 6))]]
        Node*
        requiresClause (Lexeme word, Lexeme name, Node* error, Node* condition)
        {
            return node (NodeKind::Requires, at (word),
                         {condition, node (NodeKind::Argument, name, {error})});
        }

        [[cookcc::rule (contract, "ENSURES expr")]]
        Node*
        ensuresClause (Lexeme word, Node* condition)
        {
            return node (NodeKind::Ensures, at (word), {condition});
        }

        // the exceptions come after the condition in the tree, and none stand for all
        [[cookcc::rule (contract, "ENSURES '(' THROWS ')' expr", args = (1, 5))]]
        Node*
        ensuresIfThrown (Lexeme word, Node* condition)
        {
            return node (NodeKind::EnsuresThrown, at (word), {condition});
        }

        [[cookcc::rule (contract, "ENSURES '(' THROWS type_names ')' expr", args = (1, 4, 6))]]
        Node*
        ensuresIfThrown (Lexeme word, Node* exceptions, Node* condition)
        {
            return node (NodeKind::EnsuresThrown, at (word), {condition, exceptions});
        }

        [[cookcc::rule (contract, "THROWS ONLY type_names", args = 3)]]
        Node*
        throwsOnly (Node* exceptions)
        {
            return exceptions;
        }

        [[cookcc::rule (type_names, "type_name")]]
        Node*
        firstException (Node* exception)
        {
            return node (NodeKind::ThrowsOnly, {}, {exception});
        }

        // 'changes' is a name everywhere else
        [[cookcc::rule (contract, "NAME ONLY changed_places", args = (1, 3))]]
        Node*
        changesOnly (Lexeme word, Node* places)
        {
            if (word.text != "changes")
            {
                fail (word, "wrong-word",
                      "there is no '" + std::string (word.text) + " only'; the limits are 'throws only' and 'changes only'");
            }
            places->lexeme = at (word);
            return places;
        }

        [[cookcc::rule (changed_places, "changed_place")]]
        Node*
        firstChanged (Node* place)
        {
            return node (NodeKind::ChangesOnly, {}, {place});
        }

        [[cookcc::rule (changed_places, "changed_places ',' changed_place", args = (1, 3))]]
        Node*
        nextChanged (Node* places, Node* place)
        {
            return add (places, place);
        }

        // a singleton has the name of its class
        [[cookcc::rule (changed_place, "type_name")]]
        Node*
        changedSingleton (Node* type)
        {
            return type;
        }

        [[cookcc::rule (changed_place, "THIS")]]
        [[cookcc::rule (changed_place, "NAME")]]
        Node*
        changedParameter (Lexeme name)
        {
            return node (NodeKind::Name, name);
        }

        [[cookcc::rule (changed_place, "THIS '.' NAME", args = (1, 3))]]
        [[cookcc::rule (changed_place, "NAME '.' NAME", args = (1, 3))]]
        Node*
        changedField (Lexeme object, Lexeme name)
        {
            return node (NodeKind::Member, name, {node (NodeKind::Name, object)});
        }

        // never throws, never errors, never allocates, never network
        [[cookcc::rule (contract, "NEVER NAME", args = 2)]]
        [[cookcc::rule (contract, "NEVER THROWS", args = 2)]]
        Node*
        never (Lexeme limit)
        {
            return node (NodeKind::Never, limit);
        }

        // never modifies shared
        [[cookcc::rule (contract, "NEVER NAME NAME", args = (2, 3))]]
        Node*
        never (Lexeme limit, Lexeme object)
        {
            return node (NodeKind::Never, limit, {node (NodeKind::Name, object)});
        }

        [[cookcc::rule (invariants, "")]]
        Node*
        noInvariants ()
        {
            return node (NodeKind::Invariants);
        }

        [[cookcc::rule (invariant, "INVARIANT expr")]]
        Node*
        invariant (Lexeme word, Node* condition)
        {
            return node (NodeKind::Invariant, at (word), {condition});
        }

        ////////////////////////////////////////////////////////////////////////
        // Types
        ////////////////////////////////////////////////////////////////////////

        [[cookcc::rule (type_name, "TYPE")]]
        [[cookcc::rule (template_parameter, "TYPE")]]
        [[cookcc::rule (type_name, "BASIC")]]
        [[cookcc::rule (type_argument, "VOID")]]
        Node*
        typeName (Lexeme name)
        {
            return node (NodeKind::TypeName, name);
        }

        // a template with its types, such as Queue<int64>
        [[cookcc::rule (type_name, "TYPE LT type_arguments GT", args = (1, 3))]]
        [[cookcc::rule (type_name, "TYPE LT open_arguments SHIFT_RIGHT", args = (1, 3))]]
        Node*
        templateType (Lexeme name, Node* types)
        {
            types->lexeme = name;
            return types;
        }

        // the value of a constant
        [[cookcc::rule (type_argument, "SUB NUMBER")]]
        Node*
        negativeArgument (Lexeme op, Lexeme number)
        {
            return node (NodeKind::Unary, op, {node (NodeKind::Number, number)});
        }

        [[cookcc::rule (type_argument, "type_name '.' CONSTANT", args = (1, 3))]]
        Node*
        constantArgument (Node* type, Lexeme name)
        {
            return node (NodeKind::Member, name, {type});
        }

        [[cookcc::rule (type_arguments, "type_argument")]]
        Node*
        firstTypeArgument (Node* type)
        {
            return node (NodeKind::TypeName, {}, {type});
        }

        [[cookcc::rule (type_arguments, "type_arguments ',' type_argument", args = (1, 3))]]
        Node*
        typeArgument (Node* types, Node* type)
        {
            return add (types, type);
        }

        // the last one ends with the first half of the '>>', as in Queue<Queue<int64>>
        [[cookcc::rule (open_arguments, "TYPE LT type_arguments", args = (1, 3))]]
        Node*
        firstOpenArgument (Lexeme name, Node* types)
        {
            return firstTypeArgument (templateType (name, types));
        }

        [[cookcc::rule (open_arguments, "type_arguments ',' TYPE LT type_arguments",
                        args = (1, 3, 5))]]
        Node*
        openArgument (Node* before, Lexeme name, Node* types)
        {
            return add (before, templateType (name, types));
        }

        [[cookcc::rule (type, "type '[' ']'", args = 1)]]
        Node*
        sliceType (Node* element)
        {
            return arrayType ({}, element, nullptr);
        }

        // an array with a cap; 'max' is only a word of the language here
        [[cookcc::rule (type, "type '[' NAME ']'", args = (1, 3))]]
        Node*
        cappedType (Node* element, Lexeme max)
        {
            if (max.text != "max")
            {
                fail (max, "wrong-syntax", "the type of an array is 'T[]', 'T[max]' or 'T[SIZE]'");
            }
            return arrayType (max, element, nullptr);
        }

        // the length is a part of the type
        [[cookcc::rule (type, "type '[' NUMBER ']'", args = (1, 3))]]
        Node*
        fixedType (Node* element, Lexeme length)
        {
            return fixedType (element, node (NodeKind::Number, length));
        }

        [[cookcc::rule (type, "type '[' CONSTANT ']'", args = (1, 3))]]
        Node*
        fixedTypeOfConstant (Node* element, Lexeme length)
        {
            return fixedType (element, node (NodeKind::Name, length));
        }

        [[cookcc::rule (type, "type '[' type_name '.' CONSTANT ']'", args = (1, 3, 5))]]
        Node*
        fixedTypeOfClass (Node* element, Node* type, Lexeme length)
        {
            return fixedType (element, node (NodeKind::Member, length, {type}));
        }

        Node*
        fixedType (Node* element, Node* length)
        {
            return arrayType ({}, element, length);
        }

        // As in C++, the first brackets are those of the outer array: 'int64[2][3]' has 2 elements,
        // and each is an 'int64[3]'. So new brackets go around the innermost elements.
        Node*
        arrayType (const Lexeme& max, Node* type, Node* length)
        {
            Node* inner = nullptr;
            Node* element = type;
            while (element->kind == NodeKind::SliceType)
            {
                inner = element;
                element = element->firstChild;
            }
            Node* rest = inner == nullptr ? nullptr : element->next; // the length of the outer one
            element->next = nullptr;
            Node* array = length == nullptr ? node (NodeKind::SliceType, max, {element})
                                            : node (NodeKind::SliceType, max, {element, length});
            if (inner == nullptr)
            {
                return array;
            }
            array->next = rest;
            inner->firstChild = array;
            inner->lastChild = rest == nullptr ? array : rest;
            return type;
        }

        // a part of an object that somebody else has
        [[cookcc::rule (reference, "type AMPERSAND", args = 1)]]
        Node*
        referenceType (Node* type)
        {
            return node (NodeKind::ReferenceType, {}, {type});
        }

        [[cookcc::rule (type, "type '?'")]]
        Node*
        optionalType (Node* type)
        {
            return node (NodeKind::OptionalType, {}, {type});
        }

        ////////////////////////////////////////////////////////////////////////
        // Statements
        ////////////////////////////////////////////////////////////////////////

        [[cookcc::rule (statements, "")]]
        Node*
        noStatements ()
        {
            return node (NodeKind::Block);
        }

        [[cookcc::rule (statement, "type NAME ASSIGN value NEWLINE", args = (1, 2, 4))]]
        Node*
        variable (Node* type, Lexeme name, Node* value)
        {
            return node (NodeKind::Let, name, {type, value});
        }

        [[cookcc::rule (statement, "CONST type NAME ASSIGN value NEWLINE", args = (2, 3, 5))]]
        Node*
        constVariable (Node* type, Lexeme name, Node* value)
        {
            Node* result = variable (type, name, value);
            result->isConst = true;
            return result;
        }

        [[cookcc::rule (statement, "type NAME ASSIGN START value NEWLINE", args = (1, 2, 4, 5))]]
        Node*
        task (Node* type, Lexeme name, Lexeme word, Node* call)
        {
            return variable (type, name, start (word, call));
        }

        [[cookcc::rule (statement, "CONST type NAME ASSIGN START value NEWLINE",
                        args = (2, 3, 5, 6))]]
        Node*
        constTask (Node* type, Lexeme name, Lexeme word, Node* call)
        {
            return constVariable (type, name, start (word, call));
        }

        [[cookcc::rule (statement, "START value NEWLINE")]]
        Node*
        unnamedTask (Lexeme word, Node* call)
        {
            return node (NodeKind::CallStatement, {}, {start (word, call)});
        }

        // a 'transaction' gives it a value
        [[cookcc::rule (statement, "type NAME NEWLINE", args = (1, 2))]]
        Node*
        laterVariable (Node* type, Lexeme name)
        {
            return node (NodeKind::Let, name, {type, node (NodeKind::Unset, name)});
        }

        [[cookcc::rule (statement, "CONST type NAME NEWLINE", args = (2, 3))]]
        Node*
        laterConstVariable (Node* type, Lexeme name)
        {
            Node* result = laterVariable (type, name);
            result->isConst = true;
            return result;
        }

        [[cookcc::rule (assign, "ASSIGN")]]
        [[cookcc::rule (assign, "ADD_ASSIGN")]]
        [[cookcc::rule (assign, "SUB_ASSIGN")]]
        [[cookcc::rule (assign, "MUL_ASSIGN")]]
        [[cookcc::rule (assign, "DIV_ASSIGN")]]
        [[cookcc::rule (assign, "MOD_ASSIGN")]]
        [[cookcc::rule (assign, "AND_ASSIGN")]]
        [[cookcc::rule (assign, "OR_ASSIGN")]]
        [[cookcc::rule (assign, "XOR_ASSIGN")]]
        [[cookcc::rule (assign, "LEFT_ASSIGN")]]
        [[cookcc::rule (assign, "RIGHT_ASSIGN")]]
        [[cookcc::rule (bit_operator, "AMPERSAND")]]
        [[cookcc::rule (bit_operator, "BIT_OR")]]
        [[cookcc::rule (bit_operator, "BIT_XOR")]]
        [[cookcc::rule (bit_operator, "SHIFT_LEFT")]]
        [[cookcc::rule (bit_operator, "SHIFT_RIGHT")]]
        [[cookcc::rule (compare, "EQ")]]
        [[cookcc::rule (compare, "NE")]]
        [[cookcc::rule (compare, "LT")]]
        [[cookcc::rule (compare, "LE")]]
        [[cookcc::rule (compare, "GT")]]
        [[cookcc::rule (compare, "GE")]]
        Lexeme
        sameLexeme (Lexeme op)
        {
            return op;
        }

        [[cookcc::rule (statement, "expr assign value NEWLINE")]]
        [[cookcc::rule (step, "expr assign expr")]]
        Node*
        assignment (Node* target, Lexeme op, Node* value)
        {
            NodeKind kind = target->kind;
            // the checker of types knows whether a function hands out a part that can change
            if (kind != NodeKind::Name && kind != NodeKind::Member && kind != NodeKind::Index &&
                kind != NodeKind::Call)
            {
                fail (op, "wrong-syntax", "only a variable, a field or an element can be assigned to");
            }
            return node (NodeKind::Assign, op, {target, value});
        }

        // '++i' and 'i++' are the same, since they have no value
        [[cookcc::rule (statement, "INCREMENT postfix NEWLINE")]]
        [[cookcc::rule (statement, "DECREMENT postfix NEWLINE")]]
        [[cookcc::rule (step, "INCREMENT postfix")]]
        [[cookcc::rule (step, "DECREMENT postfix")]]
        Node*
        increment (Lexeme op, Node* target)
        {
            Lexeme one = at (op);
            one.text = "1";
            return assignment (target, op, node (NodeKind::Number, one));
        }

        [[cookcc::rule (statement, "postfix INCREMENT NEWLINE")]]
        [[cookcc::rule (statement, "postfix DECREMENT NEWLINE")]]
        [[cookcc::rule (step, "postfix INCREMENT")]]
        [[cookcc::rule (step, "postfix DECREMENT")]]
        Node*
        increment (Node* target, Lexeme op)
        {
            return increment (op, target);
        }

        [[cookcc::rule (statement, "value NEWLINE")]]
        Node*
        callStatement (Node* value)
        {
            if (value->kind != NodeKind::Call)
            {
                fail (value->lexeme, "wrong-syntax", "this value is not used; a statement has to do something");
            }
            return node (NodeKind::CallStatement, {}, {value});
        }

        [[cookcc::rule (statement, "RETURN NEWLINE")]]
        Node*
        returnNothing (Lexeme word)
        {
            return node (NodeKind::Return, at (word));
        }

        [[cookcc::rule (statement, "RETURN AMPERSAND postfix NEWLINE", args = (1, 3))]]
        Node*
        returnPart (Lexeme word, Node* value)
        {
            return returnValue (word, changedArgument (value));
        }

        [[cookcc::rule (statement, "RETURN value NEWLINE")]]
        Node*
        returnValue (Lexeme word, Node* value)
        {
            return node (NodeKind::Return, at (word), {value});
        }

        [[cookcc::rule (statement, "THROW expr NEWLINE")]]
        Node*
        throwException (Lexeme word, Node* exception)
        {
            return node (NodeKind::Throw, at (word), {exception});
        }

        [[cookcc::rule (statement, "SWITCH '(' expr ')' NEWLINE '{' NEWLINE cases '}' NEWLINE",
                        args = (1, 3, 8))]]
        Node*
        switchStatement (Lexeme word, Node* value, Node* cases)
        {
            Node* last = cases->lastChild;
            if (last == nullptr)
            {
                fail (word, "wrong-syntax", "this 'switch' has no 'case'");
            }
            if (last->lastChild->firstChild == nullptr)
            {
                fail (last->lexeme, "wrong-syntax", "the last 'case' needs a statement, such as 'break'");
            }
            return adopt (node (NodeKind::Switch, at (word), {value}), cases);
        }

        [[cookcc::rule (cases, "")]]
        Node*
        noCases ()
        {
            return node (NodeKind::Block);
        }

        // 'case' lines without a statement between them belong together
        [[cookcc::rule (cases, "cases case_label statements")]]
        Node*
        addCase (Node* cases, Node* label, Node* body)
        {
            Node* last = cases->lastChild;
            if (last != nullptr && last->lastChild->firstChild == nullptr)
            {
                Node* labels = last->firstChild;
                add (labels, label);
                labels->next = body;
                last->lastChild = body;
                return cases;
            }
            Node* labels = node (NodeKind::Block, label->lexeme, {label});
            return add (cases, node (NodeKind::Case, label->lexeme, {labels, body}));
        }

        [[cookcc::rule (case_label, "CASE expr ':' NEWLINE", args = 2)]]
        Node*
        caseLabel (Node* value)
        {
            return value;
        }

        [[cookcc::rule (case_label, "DEFAULT ':' NEWLINE", args = 1)]]
        Node*
        defaultLabel (Lexeme word)
        {
            return node (NodeKind::Default, word);
        }

        [[cookcc::rule (statement, "BREAK NEWLINE")]]
        Node*
        breakLoop (Lexeme word)
        {
            return node (NodeKind::Break, at (word));
        }

        [[cookcc::rule (statement, "CONTINUE NEWLINE")]]
        Node*
        continueLoop (Lexeme word)
        {
            return node (NodeKind::Continue, at (word));
        }

        [[cookcc::rule (if_statement, "IF '(' expr ')' NEWLINE block NEWLINE", args = (1, 3, 6))]]
        Node*
        ifOnly (Lexeme word, Node* condition, Node* body)
        {
            return node (NodeKind::If, at (word), {condition, body});
        }

        [[cookcc::rule (if_statement, "IF '(' expr ')' NEWLINE block NEWLINE "
                                      "ELSE NEWLINE block NEWLINE",
                        args = (1, 3, 6, 10))]]
        [[cookcc::rule (if_statement, "IF '(' expr ')' NEWLINE block NEWLINE ELSE if_statement",
                        args = (1, 3, 6, 9))]]
        Node*
        ifElse (Lexeme word, Node* condition, Node* body, Node* otherwise)
        {
            return node (NodeKind::If, at (word), {condition, body, otherwise});
        }

        [[cookcc::rule (statement, "marks FOR '(' CONST type NAME IN expr ')' NEWLINE "
                                   "invariants block NEWLINE",
                        args = (1, 5, 6, 8, 11, 12))]]
        Node*
        forLoop (Node* annotations, Node* type, Lexeme name, Node* values, Node* invariants,
                 Node* body)
        {
            Node* loop = node (NodeKind::For, name, {annotations, values, invariants, body});
            loop->declaredType = type;
            return loop;
        }

        // a loop that can change the elements
        [[cookcc::rule (statement, "marks FOR '(' reference NAME IN expr ')' NEWLINE "
                                   "invariants block NEWLINE",
                        args = (1, 4, 5, 7, 10, 11))]]
        Node*
        changingLoop (Node* annotations, Node* type, Lexeme name, Node* values, Node* invariants,
                      Node* body)
        {
            return forLoop (annotations, type, name, values, invariants, body);
        }

        // the header of a loop that counts, as in C++
        [[cookcc::rule (count, "type NAME ASSIGN expr ';' expr ';' step",
                        args = (1, 2, 4, 6, 8))]]
        Node*
        count (Node* type, Lexeme name, Node* start, Node* condition, Node* step)
        {
            const Node* target = step->firstChild;
            if (target->kind != NodeKind::Name || target->lexeme.text != name.text)
            {
                fail (step->lexeme, "wrong-syntax", "the step of this loop has to change '" +
                                        std::string (name.text) + "'");
            }
            return node (NodeKind::Count, name, {variable (type, name, start), condition, step});
        }

        [[cookcc::rule (statement, "marks FOR '(' count ')' NEWLINE invariants block NEWLINE",
                        args = (1, 4, 7, 8))]]
        Node*
        countLoop (Node* annotations, Node* header, Node* invariants, Node* body)
        {
            Node* loop = adopt (node (NodeKind::Count, header->lexeme, {annotations}), header);
            return add (add (loop, invariants), body);
        }

        [[cookcc::rule (statement, "marks WHILE '(' expr ')' NEWLINE invariants block NEWLINE",
                        args = (1, 4, 7, 8))]]
        Node*
        whileLoop (Node* annotations, Node* condition, Node* invariants, Node* body)
        {
            return node (NodeKind::While, {}, {annotations, condition, invariants, body});
        }

        [[cookcc::rule (statement, "marks block NEWLINE")]]
        Node*
        blockStatement (Node* annotations, Node* body)
        {
            Node* block = node (NodeKind::Block, {}, {annotations});
            return adopt (block, body);
        }

        [[cookcc::rule (statement, "marks assembly '(' arguments ')' NEWLINE "
                                   "'{' NEWLINE instructions '}' NEWLINE",
                        args = (1, 4, 9))]]
        Node*
        assemblyBlock (Node* annotations, Node* operands, Node* instructions)
        {
            Node* list = adopt (node (NodeKind::Operands), operands);
            return adopt (node (NodeKind::Assembly, {}, {annotations, list}), instructions);
        }

        // runs before the lexer reaches the '{', which the '(' and the new line come before
        [[cookcc::rule (assembly, "ASM")]]
        void
        beginAssembly ()
        {
            m_beforeAssembly = true;
        }

        [[cookcc::rule (instructions, "")]]
        Node*
        noInstructions ()
        {
            return node (NodeKind::Block);
        }

        [[cookcc::rule (instructions, "instructions ASM_LINE NEWLINE")]]
        Node*
        instruction (Node* list, Lexeme line)
        {
            return add (list, node (NodeKind::Instruction, line));
        }

        [[cookcc::rule (statement, "TRANSACTION '(' NAME ')' NEWLINE block NEWLINE COMPLETE "
                                   "NEWLINE block NEWLINE",
                        args = (1, 3, 6, 10))]]
        Node*
        transaction (Lexeme word, Lexeme name, Node* body, Node* complete)
        {
            return node (NodeKind::Transaction, at (word),
                         {node (NodeKind::Name, name), body, complete});
        }

        [[cookcc::rule (statement, "TASKS NEWLINE block NEWLINE", args = (1, 3))]]
        Node*
        tasks (Lexeme word, Node* body)
        {
            return node (NodeKind::Tasks, at (word), {body});
        }

        // waits for whatever comes first
        [[cookcc::rule (statement, "WAIT NEWLINE '{' NEWLINE wait_cases '}' NEWLINE",
                        args = (1, 5))]]
        Node*
        waitStatement (Lexeme word, Node* cases)
        {
            if (cases->firstChild == nullptr)
            {
                fail (word, "wrong-syntax", "this 'wait' has no 'case'");
            }
            return adopt (node (NodeKind::Wait, at (word)), cases);
        }

        [[cookcc::rule (wait_cases, "")]]
        Node*
        noWaitCases ()
        {
            return node (NodeKind::Block);
        }

        [[cookcc::rule (wait_cases, "wait_cases wait_case")]]
        Node*
        addWaitCase (Node* cases, Node* part)
        {
            if (part->lastChild->firstChild == nullptr)
            {
                fail (part->lexeme, "wrong-syntax", "this 'case' needs a statement, since a 'case' of 'wait' does "
                                    "not go on with the next one");
            }
            return add (cases, part);
        }

        [[cookcc::rule (wait_case, "CASE CONST type NAME IN expr ':' NEWLINE statements",
                        args = (3, 4, 6, 9))]]
        Node*
        messageCase (Node* type, Lexeme name, Node* queue, Node* body)
        {
            Node* part = node (NodeKind::Case, name, {queue, body});
            part->declaredType = type;
            return part;
        }

        // only here, 'within' is not a name
        [[cookcc::rule (wait_case, "CASE NAME expr ':' NEWLINE statements", args = (2, 3, 6))]]
        Node*
        limitCase (Lexeme word, Node* limit, Node* body)
        {
            if (word.text != "within")
            {
                fail (word, "wrong-syntax", "a 'case' of 'wait' is 'case const Job job in jobs:' or "
                            "'case within Duration.seconds (5):'");
            }
            return node (NodeKind::Case, at (word), {limit, body});
        }

        // the name is 'within', since 'tasks' is only such a word in front of that
        [[cookcc::rule (statement, "TASKS NAME expr NEWLINE block NEWLINE", args = (1, 3, 5))]]
        Node*
        tasksWithin (Lexeme word, Node* limit, Node* body)
        {
            return node (NodeKind::Tasks, at (word), {body, limit});
        }

        // only here, 'when' is not a name
        [[cookcc::rule (opt_when, "NAME expr NEWLINE")]]
        Node*
        when (Lexeme word, Node* condition)
        {
            if (word.text != "when")
            {
                fail (word, "wrong-syntax", "this is '" + std::string (word.text) +
                                "', and only 'when' or '{' can come after a 'synchronized (...)'");
            }
            return node (NodeKind::When, at (word), {condition});
        }

        [[cookcc::rule (opt_when, "")]]
        Node*
        noWhen ()
        {
            return nullptr;
        }

        [[cookcc::rule (locked, "CONST type NAME IN expr", args = (2, 3, 5))]]
        Node*
        readLocked (Node* type, Lexeme name, Node* shared)
        {
            Node* locked = changeLocked (type, name, shared);
            locked->isConst = true;
            return locked;
        }

        [[cookcc::rule (locked, "type NAME IN expr", args = (1, 2, 4))]]
        Node*
        changeLocked (Node* type, Lexeme name, Node* shared)
        {
            return node (NodeKind::Locked, name, {type, node (NodeKind::Name, name), shared});
        }

        [[cookcc::rule (all_locked, "locked")]]
        Node*
        firstLocked (Node* locked)
        {
            return node (NodeKind::Lock, {}, {locked});
        }

        [[cookcc::rule (statement, "LOCK '(' all_locked ')' NEWLINE opt_when block NEWLINE",
                        args = (1, 3, 6, 7))]]
        Node*
        lock (Lexeme word, Node* locks, Node* when, Node* body)
        {
            Node* statement = node (NodeKind::Lock, at (word), {locks, body});
            if (when != nullptr)
            {
                add (statement, when);
            }
            return statement;
        }

        [[cookcc::rule (statement, "TRY NEWLINE block NEWLINE catches opt_finally",
                        args = (1, 3, 5, 6))]]
        Node*
        tryStatement (Lexeme word, Node* body, Node* catches, Node* cleanup)
        {
            if (catches->firstChild == nullptr && cleanup == nullptr)
            {
                fail (word, "wrong-syntax", "this 'try' block has no 'catch' or 'finally'");
            }
            Node* statement = adopt (node (NodeKind::Try, at (word), {body}), catches);
            return add (statement, cleanup);
        }

        [[cookcc::rule (catches, "")]]
        Node*
        noCatches ()
        {
            return node (NodeKind::Catch);
        }

        [[cookcc::rule (catch, "CATCH '(' CONST type_name ')' NEWLINE block NEWLINE",
                        args = (1, 4, 7))]]
        Node*
        catchException (Lexeme word, Node* exception, Node* body)
        {
            return node (NodeKind::Catch, at (word), {exception, body});
        }

        [[cookcc::rule (catch, "CATCH '(' CONST type_name NAME ')' NEWLINE block NEWLINE",
                        args = (4, 5, 8))]]
        Node*
        catchNamed (Node* exception, Lexeme name, Node* body)
        {
            return node (NodeKind::Catch, name, {exception, body});
        }

        [[cookcc::rule (opt_finally, "")]]
        Node*
        noFinally ()
        {
            return nullptr;
        }

        [[cookcc::rule (opt_finally, "FINALLY NEWLINE block NEWLINE", args = (1, 3))]]
        Node*
        finallyBlock (Lexeme word, Node* body)
        {
            return node (NodeKind::Finally, at (word), {body});
        }

        ////////////////////////////////////////////////////////////////////////
        // Expressions, from the loosest to the tightest
        ////////////////////////////////////////////////////////////////////////

        // only for the message, since other languages have it
        [[cookcc::rule (value, "TRY expr")]]
        Node*
        tryCall (Lexeme word, Node*)
        {
            fail (word, "wrong-word", "a call has no 'try' in front of it, also if it can throw; 'try' starts a "
                        "block with a 'catch' or 'finally'");
            return nullptr;
        }

        [[cookcc::rule (expr, "'(' lambda_parameters ')' FAT_ARROW expr", args = (2, 4, 5))]]
        Node*
        lambda (Node* parameters, Lexeme arrow, Node* body)
        {
            parameters->kind = NodeKind::Parameters;
            return node (NodeKind::Lambda, arrow, {parameters, body});
        }

        [[cookcc::rule (expr, "'(' ')' FAT_ARROW expr", args = (3, 4))]]
        Node*
        lambda (Lexeme arrow, Node* body)
        {
            return node (NodeKind::Lambda, arrow, {node (NodeKind::Parameters), body});
        }

        [[cookcc::rule (quantifier, "FORALL '(' CONST type NAME IN expr ')' expr",
                        args = (4, 5, 7, 9))]]
        Node*
        forAll (Node* type, Lexeme name, Node* values, Node* condition)
        {
            Node* result = node (NodeKind::ForAll, name, {values, condition});
            result->declaredType = type;
            return result;
        }

        [[cookcc::rule (quantifier, "EXISTS '(' CONST type NAME IN expr ')' expr",
                        args = (4, 5, 7, 9))]]
        Node*
        exists (Node* type, Lexeme name, Node* values, Node* condition)
        {
            Node* result = forAll (type, name, values, condition);
            result->kind = NodeKind::Exists;
            return result;
        }

        [[cookcc::rule (quantifier, "FORALL '(' count ')' expr", args = (3, 5))]]
        Node*
        forAll (Node* header, Node* condition)
        {
            Node* start = header->firstChild;
            Node* end = start->next;
            Node* step = header->lastChild;
            std::string name (header->lexeme.text);
            if (end->kind != NodeKind::Compare || end->lexeme.text[0] != '<' ||
                end->firstChild->kind != NodeKind::Name || end->firstChild->lexeme.text != name ||
                step->lexeme.text != "++")
            {
                fail (header->lexeme, "wrong-syntax", "this counts up by one, as in '(int64 " + name + " = 0; " +
                                          name + " < count; ++" + name + ")'");
            }
            Node* type = start->firstChild;
            Node* first = start->lastChild;
            type->next = nullptr;
            // the operator tells whether the end is one of the values
            Node* values = node (NodeKind::Range, end->lexeme, {first, end->lastChild});
            return forAll (type, header->lexeme, values, condition);
        }

        [[cookcc::rule (quantifier, "EXISTS '(' count ')' expr", args = (3, 5))]]
        Node*
        exists (Node* header, Node* condition)
        {
            Node* result = forAll (header, condition);
            result->kind = NodeKind::Exists;
            return result;
        }

        // the rules with one symbol, which only pass their value on
        [[cookcc::rule (opt_parameters, "parameters")]]
        [[cookcc::rule (type, "type_name")]]
        [[cookcc::rule (type_argument, "type")]]
        [[cookcc::rule (block, "'{' NEWLINE statements '}'", args = 3)]]
        [[cookcc::rule (statement, "if_statement")]]
        [[cookcc::rule (value, "expr")]]
        [[cookcc::rule (argument, "expr")]]
        [[cookcc::rule (call_argument, "argument")]]
        [[cookcc::rule (annotation_argument, "argument")]]
        [[cookcc::rule (expr, "disjunction")]]
        [[cookcc::rule (expr, "quantifier")]]
        [[cookcc::rule (disjunction, "conjunction")]]
        [[cookcc::rule (conjunction, "negation")]]
        [[cookcc::rule (negation, "comparison")]]
        [[cookcc::rule (comparison, "bits")]]
        [[cookcc::rule (comparison, "chain")]]
        [[cookcc::rule (bits, "sum")]]
        [[cookcc::rule (sum, "product")]]
        [[cookcc::rule (product, "unary")]]
        [[cookcc::rule (unary, "postfix")]]
        [[cookcc::rule (postfix, "primary")]]
        Node*
        same (Node* node)
        {
            return node;
        }

        [[cookcc::rule (primary, "'(' expr ')'", args = 2)]]
        Node*
        inParentheses (Node* node)
        {
            node->isInParentheses = true;
            return node;
        }

        [[cookcc::rule (expr, "disjunction '?' disjunction ':' disjunction", args = (1, 3, 5))]]
        Node*
        conditional (Node* condition, Node* first, Node* second)
        {
            for (const Node* part : {condition, first, second})
            {
                if (hasConditional (part))
                {
                    fail (part->lexeme, "wrong-syntax", "there is no '?:' inside of another one; use 'if'");
                }
            }
            return node (NodeKind::Conditional, {}, {condition, first, second});
        }

        // the order of these operators is not what people expect, so they always need parentheses
        [[cookcc::rule (bits, "bits bit_operator sum")]]
        Node*
        bitOperation (Node* left, Lexeme op, Node* right)
        {
            bool isShift = op.text[0] == '<' || op.text[0] == '>';
            bool isSame = isBitOperation (left) && left->lexeme.text == op.text && !isShift;
            for (const Node* side : {left, right})
            {
                if (side->kind == NodeKind::Binary && !side->isInParentheses &&
                    !(side == left && isSame))
                {
                    fail (op, "wrong-syntax", "'" + std::string (side->lexeme.text) + "' next to '" +
                                  std::string (op.text) + "' needs parentheses");
                }
            }
            return binary (left, op, right);
        }

        [[cookcc::rule (disjunction, "disjunction OR conjunction")]]
        [[cookcc::rule (conjunction, "conjunction AND negation")]]
        [[cookcc::rule (sum, "sum ADD product")]]
        [[cookcc::rule (sum, "sum SUB product")]]
        [[cookcc::rule (product, "product MUL unary")]]
        [[cookcc::rule (product, "product DIV unary")]]
        [[cookcc::rule (product, "product MOD unary")]]
        Node*
        binary (Node* left, Lexeme op, Node* right)
        {
            return node (NodeKind::Binary, op, {left, right});
        }

        [[cookcc::rule (expr, "NOT quantifier")]]
        [[cookcc::rule (negation, "NOT negation")]]
        [[cookcc::rule (unary, "SUB unary")]]
        [[cookcc::rule (unary, "BIT_NOT unary")]]
        Node*
        unary (Lexeme op, Node* operand)
        {
            return node (NodeKind::Unary, op, {operand});
        }

        [[cookcc::rule (chain, "bits compare bits")]]
        Node*
        comparison (Node* left, Lexeme op, Node* right)
        {
            for (const Node* side : {left, right})
            {
                if (isBitOperation (side) && !side->isInParentheses)
                {
                    fail (side->lexeme, "wrong-syntax", "'" + std::string (side->lexeme.text) + "' next to '" +
                                            std::string (op.text) + "' needs parentheses");
                }
            }
            return node (NodeKind::Compare, op, {left, right});
        }

        [[cookcc::rule (chain, "chain compare bits")]]
        Node*
        longerComparison (Node*, Lexeme op, Node*)
        {
            fail (op, "wrong-syntax", "one comparison compares two values; write 'a < b and b < c'");
        }

        // the name of a class, or of a type such as int64, is only a part of a call or a constant
        [[cookcc::rule (primary, "type_name '.' NAME", args = (1, 3))]]
        [[cookcc::rule (primary, "type_name '.' CONSTANT", args = (1, 3))]]
        [[cookcc::rule (postfix, "postfix '.' NAME", args = (1, 3))]]
        Node*
        member (Node* object, Lexeme name)
        {
            return node (NodeKind::Member, name, {object});
        }

        [[cookcc::rule (postfix, "postfix '(' ')'")]]
        [[cookcc::rule (primary, "type_name '(' ')'")]]
        Node*
        call (Node* function)
        {
            return node (NodeKind::Call, {}, {function});
        }

        [[cookcc::rule (postfix, "postfix '(' call_arguments ')'", args = (1, 3))]]
        [[cookcc::rule (primary, "type_name '(' call_arguments ')'", args = (1, 3))]]
        Node*
        call (Node* function, Node* arguments)
        {
            return adopt (node (NodeKind::Call, {}, {function}), arguments);
        }

        [[cookcc::rule (postfix, "postfix '[' expr ']'", args = (1, 3))]]
        Node*
        index (Node* object, Node* position)
        {
            return node (NodeKind::Index, {}, {object, position});
        }

        [[cookcc::rule (arguments, "argument")]]
        [[cookcc::rule (lambda_parameters, "lambda_parameter")]]
        [[cookcc::rule (call_arguments, "call_argument")]]
        [[cookcc::rule (annotation_arguments, "annotation_argument")]]
        Node*
        firstArgument (Node* argument)
        {
            return node (NodeKind::Block, {}, {argument});
        }

        [[cookcc::rule (argument, "NAME ':' expr", args = (1, 3))]]
        [[cookcc::rule (argument, "NAME ':' type_name", args = (1, 3))]]
        Node*
        namedArgument (Lexeme name, Node* value)
        {
            return node (NodeKind::Argument, name, {value});
        }

        // only a call can change an argument, so arrays and annotations have no '&'
        [[cookcc::rule (call_argument, "AMPERSAND postfix", args = 2)]]
        Node*
        changedArgument (Node* value)
        {
            value->isMarked = true;
            return value;
        }

        [[cookcc::rule (call_argument, "NAME ':' AMPERSAND postfix", args = (1, 4))]]
        Node*
        changedArgument (Lexeme name, Node* value)
        {
            return namedArgument (name, changedArgument (value));
        }

        [[cookcc::rule (primary, "'[' ']'")]]
        Node*
        emptyArray ()
        {
            return node (NodeKind::Array);
        }

        [[cookcc::rule (primary, "'[' arguments ']'", args = 2)]]
        Node*
        array (Node* elements)
        {
            return adopt (node (NodeKind::Array), elements);
        }

        [[cookcc::rule (primary, "NAME")]]
        [[cookcc::rule (primary, "TASKS")]]
        [[cookcc::rule (primary, "WAIT")]]
        [[cookcc::rule (primary, "CONSTANT")]]
        [[cookcc::rule (type_argument, "CONSTANT")]]
        [[cookcc::rule (primary, "THIS")]]
        Node*
        name (Lexeme name)
        {
            return node (NodeKind::Name, name);
        }

        [[cookcc::rule (primary, "NUMBER")]]
        [[cookcc::rule (type_argument, "NUMBER")]]
        Node*
        number (Lexeme text)
        {
            return node (NodeKind::Number, text);
        }

        [[cookcc::rule (primary, "DURATION")]]
        Node*
        duration (Lexeme text)
        {
            return node (NodeKind::Duration, text);
        }

        [[cookcc::rule (primary, "SIZE")]]
        Node*
        size (Lexeme text)
        {
            return node (NodeKind::Size, text);
        }

        [[cookcc::rule (primary, "CHARACTER")]]
        [[cookcc::rule (type_argument, "CHARACTER")]]
        Node*
        character (Lexeme text)
        {
            if (!getCharacter (text.text).has_value ())
            {
                std::string_view inside = text.text.substr (1, text.text.size () - 2);
                fail (text, "wrong-syntax", inside.substr (0, 3) == "\\u{"
                                ? "there is no character with this number"
                            : inside.substr (0, 1) == "\\"
                                ? "a character after a '\\' is n, t, \\, ' or \", or u{...} with its number"
                            : inside.size () == 1 && (inside[0] < 0x20 || inside[0] == 0x7f) && inside[0] >= 0 ? "write '\\t', or '\\u{...}' with the number of this character"
                                                  : "this is not one character; a text is written with \"");
            }
            return node (NodeKind::Character, text);
        }

        [[cookcc::rule (primary, "STRING")]]
        Node*
        string (Lexeme text)
        {
            return node (NodeKind::String, text);
        }

        [[cookcc::rule (primary, "TRUE")]]
        [[cookcc::rule (type_argument, "TRUE")]]
        Node*
        trueValue (Lexeme word)
        {
            return node (NodeKind::True, at (word));
        }

        [[cookcc::rule (primary, "FALSE")]]
        [[cookcc::rule (type_argument, "FALSE")]]
        Node*
        falseValue (Lexeme word)
        {
            return node (NodeKind::False, at (word));
        }

        [[cookcc::rule (primary, "NULL_VALUE")]]
        Node*
        noneValue (Lexeme word)
        {
            return node (NodeKind::None, at (word));
        }

        ////////////////////////////////////////////////////////////////////////
        // Errors
        ////////////////////////////////////////////////////////////////////////

        bool
        yyParseError (int token)
        {
            std::string message = "unexpected ";
            if (m_last.text.empty ())
            {
                message += "end of the file";
            }
            else if (m_last.text[0] == '\n')
            {
                message += "end of the line";
            }
            else
            {
                message += "'" + std::string (m_last.text) + "'";
            }

            // what could stand there instead, which the generated parser words
            std::string details = yyGetErrorMessage (token);
            std::size_t expecting = details.find (", expecting ");
            if (expecting != std::string::npos)
            {
                message += details.substr (expecting);
            }
            fail (m_last, "wrong-syntax", message + getHint (token));
        }

    private:
        SyntaxTree& m_tree;
        std::string_view m_source;
        std::size_t m_offset = 0;
        int m_line = 1;
        int m_column = 1;
        bool m_beforeAssembly = false;
        Lexeme m_last;

        [[noreturn]] void
        fail (Lexeme lexeme, const char* name, const std::string& message)
        {
            throw SyntaxError (lexeme.line, lexeme.column, name, message);
        }

        static bool
        hasConditional (const Node* node)
        {
            if (node->kind == NodeKind::Conditional)
            {
                return true;
            }
            for (const Node* child = node->firstChild; child != nullptr; child = child->next)
            {
                if (hasConditional (child))
                {
                    return true;
                }
            }
            return false;
        }

        static bool
        isBitOperation (const Node* node)
        {
            return node->kind == NodeKind::Binary && levain::isBitOperator (node->lexeme.text);
        }

        // reminds of the style rule that was probably broken
        std::string
        getHint (int token)
        {
            if (token == '{')
            {
                return "; a '{' goes on its own line";
            }
            auto expectedTokens = yyGetExpectedTokens ();
            int onlyToken = expectedTokens.size () == 1 ? expectedTokens[0] : 0;
            if (token == yyTokenValue (Token::ASSIGN))
            {
                if (onlyToken == yyTokenValue (Token::IN))
                {
                    return "; what a loop counts with changes, so it is not 'const'";
                }
                return "; an assignment is a statement and has no value";
            }
            if (token == yyTokenValue (Token::AMPERSAND))
            {
                return "; it stands in front of what a call can change, and after the type of a "
                       "result, a field or the element of a loop";
            }
            if (token == yyTokenValue (Token::INCREMENT) ||
                token == yyTokenValue (Token::DECREMENT))
            {
                return "; '" + std::string (m_last.text) + "' is a statement and has no value";
            }
            if (token == yyTokenValue (Token::IN))
            {
                return "; write 'values.contains (value)' for a test, and "
                       "'for (const int64 value in values)' for a loop";
            }
            if (onlyToken == '(' && token != yyTokenValue (Token::NEWLINE))
            {
                return "; what is tested or gone through is in parentheses";
            }
            for (int expected : expectedTokens)
            {
                if (expected == yyTokenValue (Token::CLASS) &&
                    token != yyTokenValue (Token::IMPORT))
                {
                    return "; only a class or an enum can be here, and functions are in a class";
                }
                if (expected == yyTokenValue (Token::NAME) &&
                    (token == yyTokenValue (Token::TYPE) ||
                     token == yyTokenValue (Token::CONSTANT)))
                {
                    return "; variables, fields and functions start with a small letter";
                }
                if (expected == yyTokenValue (Token::TYPE) &&
                    token == yyTokenValue (Token::NAME))
                {
                    return "; classes start with a capital, and it is 'int64' and not 'i64'";
                }
                if (expected == yyTokenValue (Token::NEWLINE))
                {
                    return "; each statement goes on its own line";
                }
            }
            return "";
        }

        Node*
        makeFunction (Node* prefix, Node* modifiers, Node* result, Node* signature,
                      Node* contracts, Node* body)
        {
            if (modifiers->isStatic && signature->isConst)
            {
                fail (signature->lexeme, "unneeded-const", "a 'static' function has no object, so it has no 'const' "
                                         "after the ')'");
            }
            if (signature->isAbstract && !modifiers->isVirtual)
            {
                fail (signature->lexeme, "wrong-syntax", "'= 0' is for a function that other classes write, so it "
                                         "has to be 'virtual'");
            }
            Node* function = node (NodeKind::Function, signature->lexeme,
                                   {prefix, signature->firstChild, result, contracts, body});
            function->isPublic = modifiers->isPublic;
            function->isStatic = modifiers->isStatic;
            function->isConst = signature->isConst;
            function->isVirtual = modifiers->isVirtual;
            function->isOverride = modifiers->isOverride;
            function->isAbstract = signature->isAbstract;
            return function;
        }

        /** A function of an interface, which each class with this interface has to have. */
        Node*
        makePromise (Node* prefix, Node* modifiers, Node* result, Node* signature,
                     Node* contracts)
        {
            if (modifiers->isPublic || modifiers->isStatic || modifiers->isVirtual)
            {
                fail (signature->lexeme, "wrong-syntax", "a function of an interface belongs to an object, and all "
                                         "of them are as public as the interface, so nothing "
                                         "stands before its result");
            }
            for (const Node* mark = prefix->firstChild; mark != nullptr; mark = mark->next)
            {
                if (mark->kind == NodeKind::Annotation)
                {
                    fail (mark->lexeme, "wrong-syntax", mark->lexeme.text == "noAlloc"
                                            ? "in an interface, write 'never allocates' below the "
                                              "function in place of '@noAlloc'"
                                            : "a function of an interface has no annotations");
                }
            }
            Node* function = makeFunction (prefix, modifiers, result, signature, contracts,
                                           node (NodeKind::Block));
            function->isVirtual = true;
            function->isAbstract = true;
            return function;
        }

        void
        requireNoTemplate (const Node* prefix, const std::string& message)
        {
            for (const Node* child = prefix->firstChild; child != nullptr; child = child->next)
            {
                if (child->kind == NodeKind::Template)
                {
                    fail (child->lexeme, "wrong-syntax", message);
                }
            }
        }

        static constexpr const char* NO_OBJECT =
            "a 'static' function has no object, so no other class can replace it";

        void
        requireNoVirtual (Lexeme name, const Node* modifiers)
        {
            if (modifiers->isVirtual)
            {
                fail (name, "wrong-syntax", "only a function can be 'virtual' or 'override'");
            }
        }

        // the object of a function is its first parameter
        void
        addThis (Node* function, Lexeme className)
        {
            Lexeme name = at (function->lexeme);
            name.text = "this";
            Node* parameters = function->firstChild->next;
            Node* object = node (NodeKind::Parameter, name,
                                 {node (NodeKind::Annotations), typeName (className)});
            object->isConst = function->isConst;
            object->next = parameters->firstChild;
            parameters->firstChild = object;
            if (parameters->lastChild == nullptr)
            {
                parameters->lastChild = object;
            }
        }

        // the current token as a part of the source, which outlives the buffer of the lexer
        Lexeme
        take ()
        {
            m_last = Lexeme{m_source.substr (m_offset, yyText ().size ()), m_line, m_column};
            m_offset += m_last.text.size ();
            for (char c : m_last.text)
            {
                ++m_column;
                if (c == '\n')
                {
                    ++m_line;
                    m_column = 1;
                }
            }
            return m_last;
        }

        // the position of a word, without its text
        Node*
        start (Lexeme word, Node* call)
        {
            if (call->kind != NodeKind::Call)
            {
                fail (word, "wrong-syntax", "'start' stands in front of a call, as in 'start Main.sum (values)'");
            }
            return node (NodeKind::Start, word, {call});
        }

        static Lexeme
        at (Lexeme lexeme)
        {
            return Lexeme{{}, lexeme.line, lexeme.column};
        }

        // a node without a position gets that of its first child
        Node*
        node (NodeKind kind, Lexeme lexeme = {}, std::initializer_list<Node*> children = {})
        {
            for (Node* child : children)
            {
                if (lexeme.line == 0 && child != nullptr)
                {
                    lexeme.line = child->lexeme.line;
                    lexeme.column = child->lexeme.column;
                }
            }
            Node* parent = m_tree.create (kind, lexeme);
            for (Node* child : children)
            {
                add (parent, child);
            }
            return parent;
        }

        // adds a child, unless there is none
        Node*
        add (Node* parent, Node* child)
        {
            if (child == nullptr)
            {
                return parent;
            }
            if (parent->firstChild == nullptr)
            {
                parent->firstChild = child;
            }
            else
            {
                parent->lastChild->next = child;
            }
            parent->lastChild = child;
            return parent;
        }

        // moves the children of a list, which is not used afterwards
        Node*
        adopt (Node* parent, Node* list)
        {
            if (list->firstChild == nullptr)
            {
                return parent;
            }
            add (parent, list->firstChild);
            parent->lastChild = list->lastChild;
            if (parent->lexeme.line == 0)
            {
                parent->lexeme.line = list->firstChild->lexeme.line;
                parent->lexeme.column = list->firstChild->lexeme.column;
            }
            return parent;
        }
    };

}
