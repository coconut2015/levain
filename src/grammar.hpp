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
            NUMBER [[cookcc::token_name ("a number")]],
            SIZE [[cookcc::token_name ("a size")]],
            STRING [[cookcc::token_name ("a string")]],
            ASM [[cookcc::token_name ("'@asm'")]],
            ASM_LINE [[cookcc::token_name ("an instruction")]],
            FN [[cookcc::token_name ("'fn'")]],
            STRUCT [[cookcc::token_name ("'struct'")]],
            CONST [[cookcc::token_name ("'const'")]],
            FAIL [[cookcc::token_name ("'fail'")]],
            LET [[cookcc::token_name ("'let'")]],
            MUT [[cookcc::token_name ("'mut'")]],
            USE [[cookcc::token_name ("'use'")]],
            RETURN [[cookcc::token_name ("'return'")]],
            BREAK [[cookcc::token_name ("'break'")]],
            CONTINUE [[cookcc::token_name ("'continue'")]],
            IF [[cookcc::token_name ("'if'")]],
            ELSE [[cookcc::token_name ("'else'")]],
            FOR [[cookcc::token_name ("'for'")]],
            WHILE [[cookcc::token_name ("'while'")]],
            IN [[cookcc::token_name ("'in'")]],
            TRY [[cookcc::token_name ("'try'")]],
            CATCH [[cookcc::token_name ("'catch'")]],
            FINALLY [[cookcc::token_name ("'finally'")]],
            REQUIRES [[cookcc::token_name ("'requires'")]],
            ENSURES [[cookcc::token_name ("'ensures'")]],
            FAILS [[cookcc::token_name ("'fails'")]],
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
            NONE [[cookcc::token_name ("'none'")]],
            ARROW [[cookcc::token_name ("'->'")]],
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
            DOT_DOT [[cookcc::token_name ("'..'")]],
            ADD [[cookcc::token_name ("'+'")]],
            SUB [[cookcc::token_name ("'-'")]],
            MUL [[cookcc::token_name ("'*'")]],
            DIV [[cookcc::token_name ("'/'")]],
            MOD [[cookcc::token_name ("'%'")]]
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

        // blank lines, and lines with only a comment, belong to the end of the line before them
        [[cookcc::shortcut ("comment", R"("//"([^/\n][^\n]*)?)")]]
        [[cookcc::lex (R"((\n[ \t\r]*{comment}?)*\n[ \t\r]*)", token = NEWLINE)]]
        [[cookcc::lex (R"(\n([ \t\r]*\n)*[ \t\r]*)", token = NEWLINE, state = "ASSEMBLY")]]
        [[cookcc::lex (R"("@asm"/[^a-zA-Z0-9_])", token = ASM)]]
        [[cookcc::lex (R"("///"[^\n]*)", token = DOC)]]
        [[cookcc::lex ("fn", token = FN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("struct", token = STRUCT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("const", token = CONST, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("fail", token = FAIL, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("let", token = LET, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("mut", token = MUT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("use", token = USE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("return", token = RETURN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("break", token = BREAK, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("continue", token = CONTINUE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("if", token = IF, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("else", token = ELSE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("for", token = FOR, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("while", token = WHILE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("in", token = IN, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("try", token = TRY, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("catch", token = CATCH, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("finally", token = FINALLY, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("requires", token = REQUIRES, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("ensures", token = ENSURES, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("fails", token = FAILS, state = "INITIAL,NESTED")]]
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
        [[cookcc::lex ("none", token = NONE, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'->'", token = ARROW, state = "INITIAL,NESTED")]]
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
        [[cookcc::lex ("'..'", token = DOT_DOT, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'+'", token = ADD, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'-'", token = SUB, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'*'", token = MUL, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'/'", token = DIV, state = "INITIAL,NESTED")]]
        [[cookcc::lex ("'%'", token = MOD, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"([a-zA-Z_][a-zA-Z0-9_]*)", token = NAME, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"([0-9][0-9_]*(\.[0-9][0-9_]*)?)", token = NUMBER, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"(0x[0-9a-fA-F_]+)", token = NUMBER, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"([0-9]+(KB|MB|GB))", token = SIZE, state = "INITIAL,NESTED")]]
        [[cookcc::lex (R"(\"([^\"\\\n]|\\[^\n])*\")", token = STRING, state = "INITIAL,NESTED")]]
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
        [[cookcc::lex (R"([ \t\r]+|{comment})")]]
        [[cookcc::lex (R"([ \t\r\n]+|"//"[^\n]*)", state = "NESTED")]]
        void
        skip ()
        {
            take ();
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
        [[cookcc::lex (R"([{}:,.?@])", state = "NESTED")]]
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
            fail (lexeme, "'" + std::string (lexeme.text) + "' is not a number");
        }

        [[cookcc::lex (R"("++"|"--")", state = "INITIAL,NESTED")]]
        void
        badIncrement ()
        {
            Lexeme lexeme = take ();
            std::string sign (lexeme.text.substr (0, 1));
            fail (lexeme, "there is no '" + std::string (lexeme.text) + "'; write 'i " + sign +
                              "= 1' on its own line");
        }

        [[cookcc::lex (R"("&&"|"||"|"!")", state = "INITIAL,NESTED")]]
        void
        badLogic ()
        {
            Lexeme lexeme = take ();
            const char* word = lexeme.text == "&&" ? "and" : lexeme.text == "||" ? "or" : "not";
            fail (lexeme, "there is no '" + std::string (lexeme.text) + "'; write '" + word + "'");
        }

        [[cookcc::lex (R"(";")", state = "INITIAL,NESTED")]]
        void
        badSemicolon ()
        {
            fail (take (), "there is no ';'; a statement ends with its line");
        }

        [[cookcc::lex (R"(\")", state = "INITIAL,NESTED")]]
        void
        badString ()
        {
            fail (take (), "the string does not end on its line");
        }

        [[cookcc::lex (R"(.)", state = "INITIAL,NESTED")]]
        void
        badCharacter ()
        {
            Lexeme lexeme = take ();
            fail (lexeme, "unexpected character '" + std::string (lexeme.text) + "'");
        }

        [[cookcc::lex ("<<EOF>>", token = $, state = "INITIAL,NESTED,ASSEMBLY")]]
        void
        endOfFile ()
        {
            m_last = Lexeme{{}, m_line, m_column};
        }

        ////////////////////////////////////////////////////////////////////////
        // Declarations
        ////////////////////////////////////////////////////////////////////////

        [[cookcc::rule (file, "opt_newline declarations", args = 2)]]
        void
        file (Node* declarations)
        {
            m_tree.setRoot (declarations);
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

        [[cookcc::rule (declarations, "declarations declaration")]]
        [[cookcc::rule (fields, "fields field")]]
        [[cookcc::rule (prefix, "prefix annotation NEWLINE")]]
        [[cookcc::rule (marks, "marks annotation NEWLINE")]]
        [[cookcc::rule (inline_marks, "inline_marks annotation")]]
        [[cookcc::rule (parameters, "parameters ',' parameter", args = (1, 3))]]
        [[cookcc::rule (contracts, "contracts contract NEWLINE")]]
        [[cookcc::rule (type_names, "type_names ',' type_name", args = (1, 3))]]
        [[cookcc::rule (statements, "statements statement")]]
        [[cookcc::rule (invariants, "invariants invariant NEWLINE")]]
        [[cookcc::rule (catches, "catches catch")]]
        [[cookcc::rule (arguments, "arguments ',' argument", args = (1, 3))]]
        [[cookcc::rule (call_arguments, "call_arguments ',' call_argument", args = (1, 3))]]
        [[cookcc::rule (annotation_arguments, "annotation_arguments ',' annotation_argument",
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

        [[cookcc::rule (annotation, "'@' NAME", args = 2)]]
        Node*
        annotation (Lexeme name)
        {
            return node (NodeKind::Annotation, name);
        }

        [[cookcc::rule (annotation, "'@' NAME '(' annotation_arguments ')'", args = (2, 4))]]
        Node*
        annotation (Lexeme name, Node* arguments)
        {
            return adopt (node (NodeKind::Annotation, name), arguments);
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

        [[cookcc::rule (annotation_argument, "NAME ':' ADD", args = (1, 3))]]
        [[cookcc::rule (annotation_argument, "NAME ':' MUL", args = (1, 3))]]
        [[cookcc::rule (annotation_argument, "NAME ':' AND", args = (1, 3))]]
        [[cookcc::rule (annotation_argument, "NAME ':' OR", args = (1, 3))]]
        Node*
        operatorArgument (Lexeme name, Lexeme op)
        {
            return node (NodeKind::Argument, name, {node (NodeKind::Operator, op)});
        }

        [[cookcc::rule (declaration, "prefix STRUCT NAME NEWLINE '{' NEWLINE fields '}' NEWLINE",
                        args = (1, 3, 7))]]
        Node*
        structure (Node* prefix, Lexeme name, Node* fields)
        {
            return adopt (node (NodeKind::Struct, name, {prefix}), fields);
        }

        [[cookcc::rule (declaration, "prefix CONST NAME ':' type ASSIGN expr NEWLINE",
                        args = (1, 3, 5, 7))]]
        Node*
        constant (Node* prefix, Lexeme name, Node* type, Node* value)
        {
            return node (NodeKind::Const, name, {prefix, type, value});
        }

        [[cookcc::rule (fields, "")]]
        Node*
        noFields ()
        {
            return node (NodeKind::Block);
        }

        [[cookcc::rule (field, "prefix NAME ':' type NEWLINE", args = (1, 2, 4))]]
        Node*
        field (Node* prefix, Lexeme name, Node* type)
        {
            return node (NodeKind::Field, name, {prefix, type});
        }

        [[cookcc::rule (declaration, "prefix FN NAME '(' opt_parameters ')' result NEWLINE "
                                     "contracts block NEWLINE",
                        args = (1, 3, 5, 7, 9, 10))]]
        Node*
        function (Node* prefix, Lexeme name, Node* parameters, Node* result, Node* contracts,
                  Node* body)
        {
            return node (NodeKind::Function, name, {prefix, parameters, result, contracts, body});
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

        [[cookcc::rule (parameter, "inline_marks NAME ':' parameter_type", args = (1, 2, 4))]]
        Node*
        parameter (Node* annotations, Lexeme name, Node* type)
        {
            return node (NodeKind::Parameter, name, {annotations, type});
        }

        [[cookcc::rule (parameter_type, "MUT type", args = 2)]]
        Node*
        mutableType (Node* type)
        {
            return node (NodeKind::Mutable, {}, {type});
        }

        [[cookcc::rule (result, "")]]
        Node*
        noResult ()
        {
            return node (NodeKind::Result);
        }

        [[cookcc::rule (result, "ARROW type", args = 2)]]
        Node*
        result (Node* type)
        {
            return node (NodeKind::Result, {}, {type});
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

        [[cookcc::rule (contract, "ENSURES expr")]]
        Node*
        ensuresClause (Lexeme word, Node* condition)
        {
            return node (NodeKind::Ensures, at (word), {condition});
        }

        [[cookcc::rule (contract, "FAILS ONLY type_names", args = 3)]]
        Node*
        failsOnly (Node* errors)
        {
            return errors;
        }

        [[cookcc::rule (type_names, "type_name")]]
        Node*
        firstError (Node* error)
        {
            return node (NodeKind::FailsOnly, {}, {error});
        }

        // never fails, never faults, never allocates, never network
        [[cookcc::rule (contract, "NEVER NAME", args = 2)]]
        [[cookcc::rule (contract, "NEVER FAILS", args = 2)]]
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

        [[cookcc::rule (type_name, "NAME")]]
        Node*
        typeName (Lexeme name)
        {
            return node (NodeKind::TypeName, name);
        }

        [[cookcc::rule (type_name, "type_name '.' NAME", args = (1, 3))]]
        Node*
        typeName (Node* scope, Lexeme name)
        {
            return node (NodeKind::TypeName, name, {scope});
        }

        [[cookcc::rule (type, "'[' type ']'", args = 2)]]
        Node*
        sliceType (Node* element)
        {
            return node (NodeKind::SliceType, {}, {element});
        }

        [[cookcc::rule (type, "type '?'")]]
        Node*
        optionalType (Node* type)
        {
            return node (NodeKind::OptionalType, {}, {type});
        }

        [[cookcc::rule (opt_type, "")]]
        Node*
        noType ()
        {
            return nullptr;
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

        [[cookcc::rule (statement, "LET NAME opt_type ASSIGN value NEWLINE", args = (2, 3, 5))]]
        Node*
        let (Lexeme name, Node* type, Node* value)
        {
            return node (NodeKind::Let, name, {type, value});
        }

        [[cookcc::rule (statement, "LET MUT NAME opt_type ASSIGN value NEWLINE",
                        args = (3, 4, 6))]]
        Node*
        letMut (Lexeme name, Node* type, Node* value)
        {
            return node (NodeKind::Let, name, {node (NodeKind::Mutable), type, value});
        }

        [[cookcc::rule (statement, "USE NAME ASSIGN value NEWLINE", args = (2, 4))]]
        Node*
        use (Lexeme name, Node* value)
        {
            return node (NodeKind::Use, name, {value});
        }

        [[cookcc::rule (assign, "ASSIGN")]]
        [[cookcc::rule (assign, "ADD_ASSIGN")]]
        [[cookcc::rule (assign, "SUB_ASSIGN")]]
        [[cookcc::rule (assign, "MUL_ASSIGN")]]
        [[cookcc::rule (assign, "DIV_ASSIGN")]]
        [[cookcc::rule (assign, "MOD_ASSIGN")]]
        [[cookcc::rule (compare, "EQ")]]
        [[cookcc::rule (compare, "NE")]]
        [[cookcc::rule (compare, "LT")]]
        [[cookcc::rule (compare, "LE")]]
        [[cookcc::rule (compare, "GT")]]
        [[cookcc::rule (compare, "GE")]]
        [[cookcc::rule (compare, "IN")]]
        Lexeme
        sameLexeme (Lexeme op)
        {
            return op;
        }

        [[cookcc::rule (statement, "expr assign value NEWLINE")]]
        Node*
        assignment (Node* target, Lexeme op, Node* value)
        {
            NodeKind kind = target->kind;
            if (kind != NodeKind::Name && kind != NodeKind::Member && kind != NodeKind::Index)
            {
                fail (op, "only a variable, a field or an element can be assigned to");
            }
            return node (NodeKind::Assign, op, {target, value});
        }

        [[cookcc::rule (statement, "value NEWLINE")]]
        Node*
        callStatement (Node* value)
        {
            Node* call = value->kind == NodeKind::TryCall ? value->firstChild : value;
            if (call->kind != NodeKind::Call)
            {
                fail (call->lexeme, "this value is not used; a statement has to do something");
            }
            return node (NodeKind::CallStatement, {}, {value});
        }

        [[cookcc::rule (statement, "RETURN NEWLINE")]]
        Node*
        returnNothing (Lexeme word)
        {
            return node (NodeKind::Return, at (word));
        }

        [[cookcc::rule (statement, "RETURN value NEWLINE")]]
        Node*
        returnValue (Lexeme word, Node* value)
        {
            return node (NodeKind::Return, at (word), {value});
        }

        [[cookcc::rule (statement, "FAIL expr NEWLINE")]]
        Node*
        failWith (Lexeme word, Node* error)
        {
            return node (NodeKind::Fail, at (word), {error});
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

        [[cookcc::rule (if_statement, "IF expr NEWLINE block NEWLINE", args = (1, 2, 4))]]
        Node*
        ifOnly (Lexeme word, Node* condition, Node* body)
        {
            return node (NodeKind::If, at (word), {condition, body});
        }

        [[cookcc::rule (if_statement, "IF expr NEWLINE block NEWLINE ELSE NEWLINE block NEWLINE",
                        args = (1, 2, 4, 8))]]
        [[cookcc::rule (if_statement, "IF expr NEWLINE block NEWLINE ELSE if_statement",
                        args = (1, 2, 4, 7))]]
        Node*
        ifElse (Lexeme word, Node* condition, Node* body, Node* otherwise)
        {
            return node (NodeKind::If, at (word), {condition, body, otherwise});
        }

        [[cookcc::rule (statement, "marks FOR NAME IN expr NEWLINE invariants block NEWLINE",
                        args = (1, 3, 5, 7, 8))]]
        Node*
        forLoop (Node* annotations, Lexeme name, Node* values, Node* invariants, Node* body)
        {
            return node (NodeKind::For, name, {annotations, values, invariants, body});
        }

        [[cookcc::rule (statement, "marks WHILE expr NEWLINE invariants block NEWLINE",
                        args = (1, 3, 5, 6))]]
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

        [[cookcc::rule (statement, "TRY NEWLINE block NEWLINE catches opt_finally",
                        args = (1, 3, 5, 6))]]
        Node*
        tryStatement (Lexeme word, Node* body, Node* catches, Node* cleanup)
        {
            if (catches->firstChild == nullptr && cleanup == nullptr)
            {
                fail (word, "this 'try' block has no 'catch' or 'finally'");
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

        [[cookcc::rule (catch, "CATCH type_name NEWLINE block NEWLINE", args = (1, 2, 4))]]
        Node*
        catchError (Lexeme word, Node* error, Node* body)
        {
            return node (NodeKind::Catch, at (word), {error, body});
        }

        [[cookcc::rule (catch, "CATCH NAME ':' type_name NEWLINE block NEWLINE",
                        args = (2, 4, 6))]]
        Node*
        catchNamed (Lexeme name, Node* error, Node* body)
        {
            return node (NodeKind::Catch, name, {error, body});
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

        // "try f (x)" passes an error to the caller, so it is a whole value and not a part of one
        [[cookcc::rule (value, "TRY expr")]]
        Node*
        tryCall (Lexeme word, Node* call)
        {
            if (call->kind != NodeKind::Call)
            {
                fail (word, "only a call can follow 'try'");
            }
            return node (NodeKind::TryCall, at (word), {call});
        }

        [[cookcc::rule (expr, "NAME FAT_ARROW expr", args = (1, 3))]]
        Node*
        lambda (Lexeme parameter, Node* body)
        {
            return node (NodeKind::Lambda, parameter, {body});
        }

        [[cookcc::rule (quantifier, "FORALL NAME IN range ':' expr", args = (2, 4, 6))]]
        Node*
        forAll (Lexeme name, Node* values, Node* condition)
        {
            return node (NodeKind::ForAll, name, {values, condition});
        }

        [[cookcc::rule (quantifier, "EXISTS NAME IN range ':' expr", args = (2, 4, 6))]]
        Node*
        exists (Lexeme name, Node* values, Node* condition)
        {
            return node (NodeKind::Exists, name, {values, condition});
        }

        // the rules with one symbol, which only pass their value on
        [[cookcc::rule (opt_parameters, "parameters")]]
        [[cookcc::rule (parameter_type, "type")]]
        [[cookcc::rule (type, "type_name")]]
        [[cookcc::rule (opt_type, "':' type", args = 2)]]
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
        [[cookcc::rule (comparison, "range")]]
        [[cookcc::rule (comparison, "chain")]]
        [[cookcc::rule (range, "sum")]]
        [[cookcc::rule (sum, "product")]]
        [[cookcc::rule (product, "unary")]]
        [[cookcc::rule (unary, "postfix")]]
        [[cookcc::rule (primary, "'(' expr ')'", args = 2)]]
        [[cookcc::rule (postfix, "primary")]]
        Node*
        same (Node* node)
        {
            return node;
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
        Node*
        unary (Lexeme op, Node* operand)
        {
            return node (NodeKind::Unary, op, {operand});
        }

        [[cookcc::rule (chain, "range compare range")]]
        Node*
        comparison (Node* left, Lexeme op, Node* right)
        {
            return node (NodeKind::Compare, op, {left, right});
        }

        // min <= value <= max; the operators have to point the same way
        [[cookcc::rule (chain, "chain compare range")]]
        Node*
        longerComparison (Node* chain, Lexeme op, Node* right)
        {
            if (chain->kind == NodeKind::Compare)
            {
                Node* first = chain->firstChild;
                Node* second = chain->lastChild;
                Lexeme firstOp = chain->lexeme;
                first->next = nullptr;
                chain = node (NodeKind::CompareChain, firstOp,
                              {first, node (NodeKind::Operator, firstOp), second});
            }
            char direction = chain->lexeme.text[0];
            if ((direction != '<' && direction != '>') || op.text[0] != direction)
            {
                fail (op, "these comparisons cannot be chained; join them with 'and'");
            }
            add (chain, node (NodeKind::Operator, op));
            return add (chain, right);
        }

        [[cookcc::rule (range, "sum DOT_DOT sum", args = (1, 3))]]
        Node*
        range (Node* first, Node* end)
        {
            return node (NodeKind::Range, {}, {first, end});
        }

        [[cookcc::rule (postfix, "postfix '.' NAME", args = (1, 3))]]
        Node*
        member (Node* object, Lexeme name)
        {
            return node (NodeKind::Member, name, {object});
        }

        [[cookcc::rule (postfix, "postfix '(' ')'")]]
        Node*
        call (Node* function)
        {
            return node (NodeKind::Call, {}, {function});
        }

        [[cookcc::rule (postfix, "postfix '(' call_arguments ')'", args = (1, 3))]]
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
        [[cookcc::rule (call_arguments, "call_argument")]]
        [[cookcc::rule (annotation_arguments, "annotation_argument")]]
        Node*
        firstArgument (Node* argument)
        {
            return node (NodeKind::Block, {}, {argument});
        }

        [[cookcc::rule (argument, "NAME ':' expr", args = (1, 3))]]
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
        Node*
        name (Lexeme name)
        {
            return node (NodeKind::Name, name);
        }

        [[cookcc::rule (primary, "NUMBER")]]
        Node*
        number (Lexeme text)
        {
            return node (NodeKind::Number, text);
        }

        [[cookcc::rule (primary, "SIZE")]]
        Node*
        size (Lexeme text)
        {
            return node (NodeKind::Size, text);
        }

        [[cookcc::rule (primary, "STRING")]]
        Node*
        string (Lexeme text)
        {
            return node (NodeKind::String, text);
        }

        [[cookcc::rule (primary, "TRUE")]]
        Node*
        trueValue (Lexeme word)
        {
            return node (NodeKind::True, at (word));
        }

        [[cookcc::rule (primary, "FALSE")]]
        Node*
        falseValue (Lexeme word)
        {
            return node (NodeKind::False, at (word));
        }

        [[cookcc::rule (primary, "NONE")]]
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
            fail (m_last, message + getHint (token));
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
        fail (Lexeme lexeme, const std::string& message)
        {
            throw SyntaxError (lexeme.line, lexeme.column, message);
        }

        // reminds of the style rule that was probably broken
        std::string
        getHint (int token)
        {
            if (token == '{')
            {
                return "; a '{' goes on its own line";
            }
            if (token == yyTokenValue (Token::ASSIGN))
            {
                return "; an assignment is a statement and has no value";
            }
            if (token == yyTokenValue (Token::AMPERSAND))
            {
                return "; it only marks an argument that a call can change";
            }
            for (int expected : yyGetExpectedTokens ())
            {
                if (expected == yyTokenValue (Token::NEWLINE))
                {
                    return "; each statement goes on its own line";
                }
            }
            return "";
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
