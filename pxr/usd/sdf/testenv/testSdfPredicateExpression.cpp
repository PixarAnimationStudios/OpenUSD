//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/pxr.h"
#include "pxr/base/arch/regex.h"
#include "pxr/base/tf/errorMark.h"
#include "pxr/usd/sdf/predicateExpression.h"
#include "pxr/usd/sdf/predicateLibrary.h"
#include "pxr/usd/sdf/predicateProgram.h"

#include <memory>

PXR_NAMESPACE_USING_DIRECTIVE

static void
TestSimple()
{
    using FnArgs = std::vector<SdfPredicateExpression::FnArg>;
    
    {
        // Check simple GetText() cases.
        TF_AXIOM(SdfPredicateExpression(
                     "a and b or c").GetText() == "a and b or c");
        TF_AXIOM(SdfPredicateExpression(
                     "a or b and c").GetText() == "a or b and c");
        TF_AXIOM(SdfPredicateExpression(
                     "(a or b) and c").GetText() == "(a or b) and c");
        TF_AXIOM(SdfPredicateExpression(
                     "a and (b or c)").GetText() == "a and (b or c)");
        TF_AXIOM(SdfPredicateExpression(
                     "(a and b) or c").GetText() == "a and b or c");
        TF_AXIOM(SdfPredicateExpression(
                     "a or (b and c)").GetText() == "a or b and c");
    }

    {
        // An implied-and's left operand that ends with a name-only call is
        // grouped before a parenthesized right operand, since "a (b c)" is a
        // paren call.
        for (char const *text: { "(a) (b c)", "(not a) (b and c)",
                                 "(x a) (b or c)", "(not a a) (b c) or d",
                                 "f:1 (b c)", "g(1) (b c)", "(a and b) c" }) {
            SdfPredicateExpression expr(text);
            TF_AXIOM(expr && expr.GetText() == text);
            TF_AXIOM(SdfPredicateExpression(expr.GetText()) == expr);
        }
    }

    auto predLib = SdfPredicateLibrary<std::string const &>()
        .Define("allVowels", [](std::string const &str) {
            return str.find_first_not_of("aeiouAEIOU") == str.npos;
        })
        .Define("noVowels", [](std::string const &str) {
            return str.find_first_of("aeiouAEIOU") == str.npos;
        })
        .Define("startsWith",
                [](std::string const &str, std::string const &prefix) {
                    return TfStringStartsWith(str, prefix);
                }, {{"prefix"}}
            )
        .Define("endsWith",
                [](std::string const &str, std::string const &suffix) {
                    return TfStringEndsWith(str, suffix);
                }, {{"suffix"}}
            )
        .Define("contains",
                [](std::string const &str, std::string const &subString) {
                    return TfStringContains(str, subString);
                }, {{"subString"}}
            )
        .Define("arbArgs",
                [](std::string const &str, int number,
                   std::vector<SdfPredicateExpression::FnArg> const &arbArgs) {
                    printf("number = %d\n", number);
                    for (auto const &arg: arbArgs) {
                        printf("%s = %s\n", arg.argName.c_str(),
                               TfStringify(arg.value).c_str());
                    }
                    return true;
                }, {{"number"}})
        // A custom binder that caches a prebuilt regex.
        .DefineBinder("matches", [](FnArgs const &args) {
            // Accept a single argument, optionally named "pattern", must be a
            // string.
            typename SdfPredicateLibrary<
                std::string const &>::PredicateFunction ret;
            bool validArg = args.size() == 1 &&
                (args[0].argName.empty() || args[0].argName == "pattern") &&
                args[0].value.IsHolding<std::string>();
            if (!validArg) {
                return ret;
            }
            // Try to compile an ArchRegex for the pattern.
            ArchRegex regex(args[0].value.UncheckedGet<std::string>());
            if (!regex) {
                // Failed to compile regex.  XXX: issue error.
                return ret;
            }
            // std::function requires the target be copyable, but alas ArchRegex
            // is noncopyable.  So we wrap it in a shared_ptr to get around the
            // problem.
            auto sharedRegex = std::make_shared<ArchRegex>(std::move(regex));
            ret = [sharedRegex](std::string const &str) {
                return SdfPredicateFunctionResult(sharedRegex->Match(str));
            };
            return ret;
        })
        ;
    
    {
        // Ensure copyability.
        auto predLibCopy = predLib;
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("matches(\"foo.*bar\")"), predLib);
        TF_AXIOM(test("foobar"));
        TF_AXIOM(test("fooXbar"));
        TF_AXIOM(test("fooXYZbar"));
        TF_AXIOM(test("foo...bar"));
        TF_AXIOM(test("foo bar"));
        TF_AXIOM(!test("fobar"));
        TF_AXIOM(!test("foobaar"));
    }
    
    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("matches:foo.bar"), predLib);
        TF_AXIOM(test("foo_bar"));
        TF_AXIOM(test("fooXbar"));
        TF_AXIOM(!test("fooXYZbar"));
        TF_AXIOM(test("foo.bar"));
        TF_AXIOM(test("foo bar"));
        TF_AXIOM(!test("fobar"));
        TF_AXIOM(!test("foobaar"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("arbArgs:2,extra,arguments"),
            predLib);
        TF_AXIOM(test("fooBar"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression(
                "arbArgs(2, extra=123, named=\"foobar\", arguments=456)"),
            predLib);
        TF_AXIOM(test("fooBar"));
    }
    
    // Link some expressions with predLib to produce programs, and run some
    // simple tests.
    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("allVowels or startsWith:foo"), predLib);
        
        TF_AXIOM(test("eieio"));
        TF_AXIOM(!test("abcdefg"));
        TF_AXIOM(test("fooabcdefg"));
        TF_AXIOM(test("aieeee"));
        TF_AXIOM(test("oooooo"));
        TF_AXIOM(!test("oops"));
        TF_AXIOM(test("foops"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("not allVowels"), predLib);
        
        TF_AXIOM(!test("eieio"));
        TF_AXIOM(test("abcdefg"));
        TF_AXIOM(test("fooabcdefg"));
        TF_AXIOM(!test("aieeee"));
        TF_AXIOM(!test("oooooo"));
        TF_AXIOM(test("oops"));
        TF_AXIOM(test("foops"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("not not allVowels"), predLib);
        
        TF_AXIOM(test("eieio"));
        TF_AXIOM(!test("abcdefg"));
        TF_AXIOM(!test("fooabcdefg"));
        TF_AXIOM(test("aieeee"));
        TF_AXIOM(test("oooooo"));
        TF_AXIOM(!test("oops"));
        TF_AXIOM(!test("foops"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("not not not allVowels"), predLib);
        
        TF_AXIOM(!test("eieio"));
        TF_AXIOM(test("abcdefg"));
        TF_AXIOM(test("fooabcdefg"));
        TF_AXIOM(!test("aieeee"));
        TF_AXIOM(!test("oooooo"));
        TF_AXIOM(test("oops"));
        TF_AXIOM(test("foops"));
    }
    
    // Link some expressions with predLib to produce programs, and run some
    // simple tests.
    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("allVowels or startsWith:foo"), predLib);
        
        TF_AXIOM(test("eieio"));
        TF_AXIOM(!test("abcdefg"));
        TF_AXIOM(test("fooabcdefg"));
        TF_AXIOM(test("aieeee"));
        TF_AXIOM(test("oooooo"));
        TF_AXIOM(!test("oops"));
        TF_AXIOM(test("foops"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression(
                "noVowels and startsWith(prefix=\"XXX\")"), predLib);
        
        TF_AXIOM(!test("eieio"));
        TF_AXIOM(!test("abcdefg"));
        TF_AXIOM(test("XXXbcdfg"));
        TF_AXIOM(!test("fooabcdefg"));
        TF_AXIOM(test("XXX fbc dfg"));
        TF_AXIOM(test("XXX hll wld"));
        TF_AXIOM(!test("XXX oooooo"));
    }

    {
        SdfPredicateExpression expr(
            "(allVowels or startsWith:VVV) and "
            "(endsWith:EEE or endsWith:\"END\")");

        auto test = SdfLinkPredicateExpression(expr, predLib);

        TF_AXIOM(test("EEE"));
        TF_AXIOM(test("VVVEEE"));
        TF_AXIOM(test("VVVEND"));
        TF_AXIOM(!test("END"));
        TF_AXIOM(test("VVV!!!EEE"));
        TF_AXIOM(test("VVV!!!END"));
        TF_AXIOM(!test("VVV!!!END "));
        TF_AXIOM(test("VVV abcdefg EEE"));
        TF_AXIOM(!test("abcdefgEEE"));
        TF_AXIOM(!test("VVabcdefgEND"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("contains:\\n"), predLib);

        TF_AXIOM(test(" new\n line\n text"));
        TF_AXIOM(!test("no newline text"));
        TF_AXIOM(!test("double-escaped \\n aren't newlines"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("contains(\"\\n\")"), predLib);

        TF_AXIOM(test(" new\n line\n text"));
        TF_AXIOM(!test("no newline text"));
        TF_AXIOM(!test("double-escaped \\n aren't newlines"));
    }

    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("contains:'\"'"), predLib);
        
        TF_AXIOM(test("contains \"quotes\""));
        TF_AXIOM(!test("no ''quotes'' here"));
        TF_AXIOM(test("just one quote:\""));
    }
    
    {
        auto test = SdfLinkPredicateExpression(
            SdfPredicateExpression("contains(\"\\\"\")"), predLib);
        
        TF_AXIOM(test("contains \"quotes\""));
        TF_AXIOM(!test("no ''quotes'' here"));
        TF_AXIOM(test("just one quote:\""));
    }

}

static void
TestParseErrors() {

    auto testErr = [](char const *exprStr) {
        SdfPredicateExpression e(exprStr);
        if (e) {
            TF_FATAL_ERROR("Expected error in '%s'", exprStr);
        }
        printf("Expected parse error in '%s': %s\n",
               exprStr, e.GetParseError().c_str());
    };

    for (auto testStr: {
            "and",
            "and and",
            "x and",
            "",
            "or",
            "or or",
            "or b",
            "not",
            "not not",
            "a not",
            "(",
            ")",
            "((foo)",
            "bar)",
            "(baz))",
            "badCallArgs(pos1, kw=foo,pos2)",
            "badCallArgs(",
        }) {
        testErr(testStr);
    }
}

static void
TestLinkErrors() {

    struct None {};
    
    // These "do nothing" because this test is only about linking expressions
    // with libraries.
    auto testLib = SdfPredicateLibrary<None>()
        .Define("noArgs", [](None) { return true; })
        .Define("onePosArg", [](None, int) { return true; })
        .Define("twoPosArgs", [](None, int, int) { return true; })
        .Define("oneKwArg", [](None, int) { return true; }, {{"kw1"}})
        .Define("twoKwArgs", [](None, int, int) { return true; },
                {{"kw1"}, {"kw2"}})
        .Define("onePosOneKw", [](None, int, int) { return true; },
                {{"kw1"}})
        .Define("twoKwOneDefault", [](None, int, int) { return true; },
                {{"kw1"}, {"kw2", 123}})
        ;

    auto testErr = [&testLib](char const *exprStr) {
        SdfPredicateExpression e(exprStr);
        TF_AXIOM(e);

        // Check that linking produces an invalid program and emits errors.
        TfErrorMark m;
        auto prog = SdfLinkPredicateExpression(e, testLib);
        TF_AXIOM(!prog);
        TF_AXIOM(!m.IsClean());
        printf("Expected link errors in '%s':\n", exprStr);
        for (TfError const &err: m) {
            printf("  - %s\n", err.GetCommentary().c_str());
        }
    };

    for (auto testStr: {
            "noArgs:1",
            "noArgs:1,2,3",
            "noArgs(1,2,3)",
            "onePosArg",
            "onePosArg:a,b",
            "onePosArg(1,2,3)",
            "twoPosArgs",
            "twoPosArgs:1",
            "twoPosArgs(1,2,3)",
            "oneKwArg",
            "oneKwArg:hello",
            "oneKwArg:1,2",
            "oneKwArg(wrongName=1)",
            "oneKwArg(1, kw1=1)",
            "oneKwArg(kw1=hello)",
            "twoKwArgs",
            "twoKwArgs:hello",
            "twoKwArgs:1,2,3",
            "twoKwArgs(wrongName1=1,wrongName2=2)",
            "twoKwArgs(1, kw1=1)",
            "onePosOneKw",
            "onePosOneKw:1",
            "onePosOneKw:1,2,3",
            "onePosOneKw(1)",
            "onePosOneKw(1,2,3)",
            "onePosOneKw(kw1=1, kw2=2)",
            "twoKwOneDefault",
            "twoKwOneDefault:1,2,3",
            "twoKwOneDefault(1,2,3)",
            "twoKwOneDefault(kw2=2)",
            "twoKwOneDefault(kw1=hello)",
            "twoKwOneDefault(hello)",
        }) {
        testErr(testStr);
    }

}

static void
TestParseErrorMessages()
{
    auto expectError = [](std::string const &exprTxt,
                          std::string const &expectedMsg) {
        SdfPredicateExpression expr(exprTxt);
        if (expr) {
            TF_FATAL_ERROR("Expected '%s' to produce the empty expression",
                           exprTxt.c_str());
        }
        std::string const &err = expr.GetParseError();
        if (err.empty()) {
            TF_FATAL_ERROR("Expected parsing '%s' to yield a parse error",
                           exprTxt.c_str());
        }
        if (err.find(expectedMsg) == std::string::npos) {
            TF_FATAL_ERROR("Parsing '%s' produced error:\n  %s\n"
                           "Expected it to contain:\n  %s",
                           exprTxt.c_str(), err.c_str(),
                           expectedMsg.c_str());
        }
    };

    fprintf(stderr, "=== Expected error messages =======\n");

    // Trailing garbage after valid expression.
    expectError("a )",      "expected end of predicate expression");

    // Operator without following operand.
    expectError("a and",    "expected predicate expression after operator");
    expectError("a or",     "expected predicate expression after operator");

    // Empty/unclosed group.
    expectError("()",       "expected predicate expression after '('");
    expectError("(foo",     "expected ')' to close predicate expression group");

    // Unclosed function call.
    expectError("foo(1",    "expected ')' to close function call");

    // Trailing comma in keyword args.
    expectError("foo(kw=1,)", "expected keyword argument after ','");

    // Invalid escape in quoted string.
    expectError("foo('\\z')", "expected escape character after '\\'");

    // Dot in float literal commits to requiring digits.
    expectError("foo:1.x",  "expected digits");

    fprintf(stderr, "=== End expected error messages ===\n");
}

int
main(int argc, char **argv)
{
    TestSimple();
    TestParseErrors();
    TestParseErrorMessages();
    TestLinkErrors();

    printf(">>> Test SUCCEEDED\n");
    return 0;
}

